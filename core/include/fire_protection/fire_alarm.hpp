#include "fire_protection/c_api.h"
#ifndef FIRE_PROTECTION_FIRE_ALARM_HPP
#define FIRE_PROTECTION_FIRE_ALARM_HPP

#include <string>
#include <vector>

namespace fire_protection {
namespace fire_alarm {

// A notification appliance (horn/strobe/speaker) on a NAC circuit.
struct NotificationAppliance {
    std::string id;
    double current_draw_amperes{0.0};       // Appliance alarm current draw [A]
    double distance_from_source_feet{0.0};  // Distance from the panel along the circuit [ft]
    // UL-listed minimum operating voltage for THIS appliance [V]. NFPA 72 10.15
    // requires appliances operate within their listed range; the floor varies
    // (commonly 16 V or 20.4 V for a 24 V system). Per-appliance, not one global floor.
    double listed_min_voltage_volts{20.4};
};

// A Class B (two-wire) notification appliance circuit.
struct NacCircuit {
    std::string id;
    double nominal_voltage_volts{24.0};           // Nominal DC supply voltage [V]
    double wire_gauge_awg{14.0};                  // Conductor size (12/14/16/18)
    double wire_resistance_per_1000ft_ohms{3.07}; // DC resistance @ 75C (NEC Ch.9 Table 8)
    std::vector<NotificationAppliance> appliances;
};

struct NacCircuitResult {
    std::string circuit_id;
    double total_current_amperes{0.0};       // Sum of appliance draws [A]
    double total_voltage_drop_volts{0.0};    // Total drop to the end of line [V]
    double end_of_line_voltage_volts{0.0};   // Voltage available at the last appliance [V]
    bool is_compliant{false};
    std::string warning_message;
};

// Secondary (battery) power supply sizing input per NFPA 72 Chapter 10.
struct BatteryCalculationInput {
    double standby_current_amperes{0.0};  // Total standby (quiescent) current [A]
    double standby_hours{24.0};           // Standby duration (NFPA 72 10.6.7.2.1: 24 h)
    double alarm_current_amperes{0.0};    // Total alarm current [A]
    double alarm_minutes{5.0};            // Alarm duration (10.6.7.2.2: 5 min premises,
                                          // 15 min voice/specific occupancies)
    double safety_margin_factor{1.20};    // Required capacity margin (10.6.10: >= 1.20)
    double ambient_temp_c{25.0};          // Lowest expected ambient temperature [C]
};

struct BatteryCalculationResult {
    double standby_amp_hours{0.0};               // Standby energy [Ah]
    double alarm_amp_hours{0.0};                 // Alarm energy [Ah]
    double total_required_amp_hours{0.0};        // standby + alarm [Ah]
    double temperature_derating_factor{1.0};     // Applied cold-temperature factor (>= 1)
    double recommended_battery_capacity_ah{0.0}; // Required nameplate capacity [Ah]
};

class FP_API FireAlarmEngine {
public:
    FireAlarmEngine() = default;

    // Default NFPA 72 minimum notification-appliance voltage for a 24 V system.
    static constexpr double kDefaultMinApplianceVoltage = 20.4;

    // Copper conductor DC resistance per 1000 ft at 75 C (NEC Chapter 9 Table 8).
    // Throws std::invalid_argument for an unsupported gauge (never returns a
    // silent, wrong-looking default).
    static double get_wire_resistance_ohms_per_1000ft(int awg_size);

    // Class B NAC point-by-point voltage-drop analysis.
    // Appliances are sorted by ascending distance internally (order-independent).
    // Compliance requires the end-of-line voltage to be at or above the greatest
    // of min_allowed_voltage_volts and every appliance's listed_min_voltage_volts.
    static NacCircuitResult calculate_nac_voltage_drop(
        const NacCircuit& circuit,
        double min_allowed_voltage_volts = kDefaultMinApplianceVoltage);

    // Secondary power supply battery capacity per NFPA 72 Chapter 10, including a
    // cold-temperature capacity derating factor (IEEE 485 practice).
    static BatteryCalculationResult calculate_battery_capacity(
        const BatteryCalculationInput& input);

    // Capacity derating multiplier for a lead-acid battery at 'ambient_temp_c'.
    // >= 1.0; credit is capped at 1.0 above 25 C to prevent undersizing.
    static double calculate_temperature_derating_factor(double ambient_temp_c);
};

} // namespace fire_alarm
} // namespace fire_protection

#endif // FIRE_PROTECTION_FIRE_ALARM_HPP
