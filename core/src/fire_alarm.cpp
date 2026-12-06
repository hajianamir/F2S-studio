#include "fire_protection/fire_alarm.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>
#include <stdexcept>

namespace fire_protection {
namespace fire_alarm {

double FireAlarmEngine::get_wire_resistance_ohms_per_1000ft(int awg_size) {
    // Copper, uncoated, 75 C - NFPA 70 NEC Chapter 9 Table 8.
    switch (awg_size) {
        case 8:  return 0.764;  //  8 AWG
        case 10: return 1.21;   // 10 AWG
        case 12: return 1.93;   // 12 AWG
        case 14: return 3.07;   // 14 AWG
        case 16: return 4.99;   // 16 AWG
        case 18: return 7.95;   // 18 AWG
        default:
            // Never return a plausible-looking default for an unsupported gauge:
            // silently using a 14 AWG value would corrupt the voltage-drop result.
            throw std::invalid_argument(
                "Unsupported wire gauge AWG " + std::to_string(awg_size) +
                " (supported: 8, 10, 12, 14, 16, 18).");
    }
}

double FireAlarmEngine::calculate_temperature_derating_factor(double ambient_temp_c) {
    // Lead-acid capacity derating (IEEE 485 practice): capacity loss is
    // approximately 1.0 % per degree C below the 25 C reference.
    // Above 25 C the credit is capped at 1.0 to prevent battery undersizing.
    if (ambient_temp_c >= 25.0) {
        return 1.0;
    }
    return 1.0 + 0.010 * (25.0 - ambient_temp_c);
}

NacCircuitResult FireAlarmEngine::calculate_nac_voltage_drop(
    const NacCircuit& circuit,
    double min_allowed_voltage_volts) {
    NacCircuitResult result;
    result.circuit_id = circuit.id;

    if (circuit.appliances.empty()) {
        result.total_current_amperes = 0.0;
        result.total_voltage_drop_volts = 0.0;
        result.end_of_line_voltage_volts = circuit.nominal_voltage_volts;
        result.is_compliant = true;
        return result;
    }

    // Sort a local copy by ascending distance. The point-by-point method assumes
    // appliances are ordered along the run; an out-of-order input otherwise yields
    // a wrong (conservative-overstated) drop.
    std::vector<NotificationAppliance> ordered(circuit.appliances);
    std::sort(ordered.begin(), ordered.end(),
              [](const NotificationAppliance& a, const NotificationAppliance& b) {
                  return a.distance_from_source_feet < b.distance_from_source_feet;
              });

    // Total current draw.
    for (const auto& app : ordered) {
        result.total_current_amperes += app.current_draw_amperes;
    }

    // Point-by-point drop along the 2-wire run (2x distance for go + return).
    const double r_per_ft = circuit.wire_resistance_per_1000ft_ohms / 1000.0;
    double current_remaining = result.total_current_amperes;
    double prev_distance = 0.0;
    double accumulated_drop = 0.0;

    for (const auto& app : ordered) {
        const double segment_distance = app.distance_from_source_feet - prev_distance;
        if (segment_distance > 0.0) {
            const double segment_resistance = 2.0 * segment_distance * r_per_ft;
            accumulated_drop += current_remaining * segment_resistance;
        }
        current_remaining -= app.current_draw_amperes;
        prev_distance = app.distance_from_source_feet;
    }

    result.total_voltage_drop_volts = accumulated_drop;
    result.end_of_line_voltage_volts = circuit.nominal_voltage_volts - accumulated_drop;

    // Compliance floor = the greatest of the caller's floor and every appliance's
    // UL-listed minimum operating voltage.
    double effective_min = min_allowed_voltage_volts;
    for (const auto& app : ordered) {
        effective_min = std::max(effective_min, app.listed_min_voltage_volts);
    }

    if (result.end_of_line_voltage_volts < effective_min) {
        result.is_compliant = false;
        std::ostringstream ss;
        ss << "End-of-line voltage (" << result.end_of_line_voltage_volts
           << " V) is below the required minimum (" << effective_min << " V).";
        result.warning_message = ss.str();
    } else {
        result.is_compliant = true;
    }

    return result;
}

BatteryCalculationResult FireAlarmEngine::calculate_battery_capacity(
    const BatteryCalculationInput& input) {
    BatteryCalculationResult result;

    // NFPA 72 10.6.7.2.1 (standby) + 10.6.7.2.2 (alarm).
    result.standby_amp_hours = input.standby_current_amperes * input.standby_hours;
    result.alarm_amp_hours   = input.alarm_current_amperes * (input.alarm_minutes / 60.0);

    const double raw_total = result.standby_amp_hours + result.alarm_amp_hours;
    result.total_required_amp_hours = raw_total;

    // Capacity margin: NFPA 72 10.6.10 requires at least a 1.20 factor. Enforce the
    // code floor but honour any larger designer-supplied margin.
    const double margin = std::max(input.safety_margin_factor, 1.20);

    // Cold-temperature capacity derating (IEEE 485): at 0 C the factor is 1.25, so
    // the required NAMEPLATE capacity is 25 % larger than the Ah at 25 C.
    const double derate = calculate_temperature_derating_factor(input.ambient_temp_c);
    result.temperature_derating_factor = derate;
    result.recommended_battery_capacity_ah = raw_total * margin * derate;

    return result;
}

} // namespace fire_alarm
} // namespace fire_protection
