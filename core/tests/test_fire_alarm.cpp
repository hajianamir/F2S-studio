#include "fire_protection/fire_alarm.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace fire_protection::fire_alarm;

namespace {

// Exact-value assertion helper (tight tolerance).
void expect_near(double actual, double expected, const std::string& label,
                 double tol = 0.01) {
    if (std::abs(actual - expected) > tol) {
        std::cerr << "[FAIL] " << label << ": expected " << expected
                  << ", got " << actual << "\n";
        std::exit(1);
    }
    std::cout << "[PASS] " << label << " = " << actual << "\n";
}

void expect_true(bool cond, const std::string& label) {
    if (!cond) { std::cerr << "[FAIL] " << label << "\n"; std::exit(1); }
    std::cout << "[PASS] " << label << "\n";
}

// Exact NEC Chapter 9 Table 8 (uncoated copper @ 75 C) regression values.
void test_wire_resistance_table() {
    expect_near(FireAlarmEngine::get_wire_resistance_ohms_per_1000ft(8),  0.764, "8 AWG ohm/kft");
    expect_near(FireAlarmEngine::get_wire_resistance_ohms_per_1000ft(10), 1.21,  "10 AWG ohm/kft");
    expect_near(FireAlarmEngine::get_wire_resistance_ohms_per_1000ft(12), 1.93,  "12 AWG ohm/kft");
    expect_near(FireAlarmEngine::get_wire_resistance_ohms_per_1000ft(14), 3.07,  "14 AWG ohm/kft");
    expect_near(FireAlarmEngine::get_wire_resistance_ohms_per_1000ft(16), 4.99,  "16 AWG ohm/kft");
    expect_near(FireAlarmEngine::get_wire_resistance_ohms_per_1000ft(18), 7.95,  "18 AWG ohm/kft");

    // Unknown gauge must throw, never silently return a 14 AWG value.
    bool threw = false;
    try { FireAlarmEngine::get_wire_resistance_ohms_per_1000ft(22); }
    catch (const std::invalid_argument&) { threw = true; }
    expect_true(threw, "unsupported AWG throws std::invalid_argument");
}

// Exact regression: Bench04 - 10 x 0.12 A appliances every 25 ft on 14 AWG.
void test_nac_bench04() {
    NacCircuit c;
    c.id = "BENCH04";
    c.nominal_voltage_volts = 24.0;
    c.wire_gauge_awg = 14;
    c.wire_resistance_per_1000ft_ohms = 3.07;
    for (int i = 1; i <= 10; ++i) {
        c.appliances.push_back({"S" + std::to_string(i), 0.12, i * 25.0});
    }
    const auto r = FireAlarmEngine::calculate_nac_voltage_drop(c);
    expect_near(r.total_current_amperes, 1.20, "Bench04 total current");
    expect_near(r.total_voltage_drop_volts, 1.0131, "Bench04 total drop", 0.001);
    expect_near(r.end_of_line_voltage_volts, 22.987, "Bench04 EOL voltage", 0.001);
    expect_true(r.is_compliant, "Bench04 compliant");
}

// Order independence: shuffled appliance list yields the identical result.
void test_nac_order_independent() {
    NacCircuit c;
    c.nominal_voltage_volts = 24.0;
    c.wire_resistance_per_1000ft_ohms = 3.07;
    const double dists[] = {250, 25, 100, 75, 200, 50, 225, 125, 175, 150};
    for (double d : dists) c.appliances.push_back({"S", 0.12, d});

    const auto shuffled = FireAlarmEngine::calculate_nac_voltage_drop(c);

    std::vector<NotificationAppliance> sorted_in;
    for (int i = 1; i <= 10; ++i) sorted_in.push_back({"S", 0.12, i * 25.0});
    NacCircuit c2; c2.nominal_voltage_volts = 24.0; c2.wire_resistance_per_1000ft_ohms = 3.07;
    c2.appliances = sorted_in;
    const auto sorted = FireAlarmEngine::calculate_nac_voltage_drop(c2);

    expect_near(shuffled.end_of_line_voltage_volts, sorted.end_of_line_voltage_volts,
                "out-of-order == sorted EOL", 1e-6);
}

// Per-appliance UL-listed voltage floor is enforced (NFPA 72 10.15).
void test_nac_per_appliance_floor() {
    NacCircuit c;
    c.nominal_voltage_volts = 24.0;
    c.wire_resistance_per_1000ft_ohms = 3.07;
    // Loads chosen so the end-of-line voltage (21.421 V) sits between the caller's
    // 20.4 V floor and the distant appliance's 22 V UL-listed floor.
    c.appliances.push_back({"Near", 0.6, 200.0, 20.4});
    c.appliances.push_back({"Far",  0.6, 500.0, 22.0});

    const auto r = FireAlarmEngine::calculate_nac_voltage_drop(c, 20.4);
    expect_near(r.end_of_line_voltage_volts, 21.421, "per-appliance case EOL", 0.001);
    // Passes the caller's 20.4 V floor but must FAIL on the 22 V appliance floor.
    expect_true(!r.is_compliant, "per-appliance 22 V floor enforced (EOL 21.421 < 22)");
    expect_true(r.warning_message.find("22 V") != std::string::npos,
                "warning reports the 22 V appliance floor");
}

// Non-compliant circuit is correctly flagged.
void test_nac_non_compliant() {
    NacCircuit c;
    c.nominal_voltage_volts = 24.0;
    c.wire_resistance_per_1000ft_ohms = 7.95;   // 18 AWG
    c.appliances.push_back({"A1", 1.50, 500.0});
    c.appliances.push_back({"A2", 1.50, 1000.0});
    const auto r = FireAlarmEngine::calculate_nac_voltage_drop(c);
    expect_true(!r.is_compliant, "overloaded NAC flagged non-compliant");
    expect_true(!r.warning_message.empty(), "non-compliance warning present");
}

// Empty circuit short-circuits to nominal.
void test_nac_empty() {
    NacCircuit c;
    c.nominal_voltage_volts = 24.0;
    const auto r = FireAlarmEngine::calculate_nac_voltage_drop(c);
    expect_near(r.end_of_line_voltage_volts, 24.0, "empty NAC EOL = nominal", 0.0);
}

// Battery: 25 C (no derating), margin floor 1.20 per NFPA 72 10.6.10.
void test_battery_25c() {
    BatteryCalculationInput in;
    in.standby_current_amperes = 0.200;
    in.standby_hours = 24.0;
    in.alarm_current_amperes = 1.000;
    in.alarm_minutes = 5.0;
    in.safety_margin_factor = 1.20;
    in.ambient_temp_c = 25.0;

    const auto r = FireAlarmEngine::calculate_battery_capacity(in);
    expect_near(r.standby_amp_hours, 4.800, "standby Ah", 0.001);
    expect_near(r.alarm_amp_hours, 0.0833, "alarm Ah", 0.001);
    expect_near(r.total_required_amp_hours, 4.8833, "total Ah", 0.001);
    expect_near(r.temperature_derating_factor, 1.0, "25 C derate factor = 1.0", 1e-9);
    // raw * 1.20 = 5.86 Ah (the code floor, not the old fabricated 1.25).
    expect_near(r.recommended_battery_capacity_ah, 5.860, "25 C recommended Ah", 0.001);
}

// Battery: cold ambient applies an IEEE 485 derating factor.
void test_battery_cold_derating() {
    BatteryCalculationInput in;
    in.standby_current_amperes = 0.200;
    in.standby_hours = 24.0;
    in.alarm_current_amperes = 1.000;
    in.alarm_minutes = 5.0;
    in.safety_margin_factor = 1.20;
    in.ambient_temp_c = 0.0;

    const auto r = FireAlarmEngine::calculate_battery_capacity(in);
    expect_near(r.temperature_derating_factor, 1.25, "0 C derate factor = 1.25", 0.001);
    // 4.8833 * 1.20 * 1.25 = 7.325 Ah
    expect_near(r.recommended_battery_capacity_ah, 7.325, "0 C recommended Ah", 0.001);
}

// Battery: 15-minute voice alarm duration (NFPA 72 10.6.7.2.2).
void test_battery_voice_15min() {
    BatteryCalculationInput in;
    in.standby_current_amperes = 0.200;
    in.standby_hours = 24.0;
    in.alarm_current_amperes = 1.000;
    in.alarm_minutes = 15.0;         // voice emergency voice/alarm
    in.safety_margin_factor = 1.20;
    in.ambient_temp_c = 25.0;

    const auto r = FireAlarmEngine::calculate_battery_capacity(in);
    expect_near(r.alarm_amp_hours, 0.250, "voice alarm Ah (15 min)", 0.001);
    // (4.8 + 0.25) * 1.20 = 6.06 Ah
    expect_near(r.recommended_battery_capacity_ah, 6.060, "voice recommended Ah", 0.001);
}

} // namespace

int main() {
    std::cout << "--- Fire Alarm Engine Tests (NFPA 72 / NEC Ch.9) ---\n";
    test_wire_resistance_table();
    test_nac_bench04();
    test_nac_order_independent();
    test_nac_per_appliance_floor();
    test_nac_non_compliant();
    test_nac_empty();
    test_battery_25c();
    test_battery_cold_derating();
    test_battery_voice_15min();
    std::cout << "All fire alarm tests passed.\n";
    return 0;
}