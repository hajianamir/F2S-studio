#ifndef FIRE_PROTECTION_C_API_H
#define FIRE_PROTECTION_C_API_H

// ===========================================================================
// F2S fire-protection computational core - public C ABI.
//
// CONTRACT VERSION: 2
//
// Changes are versioned because the .NET backend binds to these symbols by
// name. A consumer must check fp_abi_version() before relying on any symbol or
// JSON field introduced after the version it was compiled against.
//
//   v1  initial ABI (fp_* symbols, JSON-over-char* pipeline).
//   v2  * fp_abi_version() / fp_abi_version_string() added.
//       * fp_solve_hydraulic_network_json now parses its input with a real
//         JSON library (nlohmann/json) instead of the hand-rolled fpjson
//         parser; malformed input yields "success":false + "error_message".
//       * JSON numbers are emitted with 17 significant digits (round-trip
//         exact) instead of the previous 6; string fields are escaped.
//       * "nodes"/"pipes" order is preserved in the *_results arrays, and
//         every result carries its input index.
//       * A pump operating point is available via
//         fp_calculate_pump_operating_point_json.
//
// PHP: all returned const char* are heap-allocated by the core and MUST be
// released with fp_free_string(). Passing NULL to any input is an error, never
// a crash.
// ===========================================================================

#ifdef __cplusplus
extern "C" {
#endif

// ABI version of this header/implementation pair. Consumers compare this against
// the value they were compiled against and refuse to run on a mismatch.
#define FP_ABI_VERSION 2

#ifdef _WIN32
  #ifdef FIRE_PROTECTION_EXPORTS
    #define FP_API __declspec(dllexport)
  #else
    #define FP_API __declspec(dllimport)
  #endif
#else
  #define FP_API __attribute__((visibility("default")))
#endif

// ---- Contract introspection ----
// Returns FP_ABI_VERSION of the loaded library (not of the header).
FP_API int fp_abi_version(void);
// Returns a static, human-readable version string ("major.minor.patch+abiN").
// The returned pointer is owned by the library: do NOT free it.
FP_API const char* fp_abi_version_string(void);

// ---- Unit conversion C API ----
FP_API double fp_gpm_to_lpm(double gpm);
FP_API double fp_lpm_to_gpm(double lpm);
FP_API double fp_psi_to_bar(double psi);
FP_API double fp_bar_to_psi(double bar);

// ---- Hydraulic computation C API ----
FP_API double fp_calculate_hazen_williams_loss(double flow_gpm, double length_ft,
                                               double c_factor, double diameter_inch);
FP_API double fp_calculate_sprinkler_flow(double k_factor, double pressure_psi);

// ---- JSON-based pipeline execution for backend interop ----
//
// Each function PARSES the supplied 'input_json', runs the corresponding engine
// calculation on the parsed data, and returns the ACTUAL result serialized to a
// JSON string (allocated by the C++ core; free with fp_free_string).
//
//   fp_solve_hydraulic_network_json  input:
//     {"abi_version":2,                                  (optional, checked)
//      "nodes":[{"id":"SRC","elevation_ft":0,"k_factor":0,"min_pressure_psi":0,
//                "fixed_demand_gpm":0,"is_source":true}, ...],
//      "pipes":[{"id":"P1","start":"SRC","end":"N1","diameter_inch":2.067,
//                "length_ft":50,"c_factor":120,"roughness_mm":0.046,
//                "fitting_length_ft":0}, ...],
//      "formula":"hazen_williams" | "darcy_weisbach",      (optional)
//      "solver":"tree" | "grid"}                            (optional, default tree)
//
//   fp_calculate_nac_voltage_drop_json  input:
//     {"circuit_id":"NAC1","nominal_voltage":24,"wire_resistance_per_1000ft":3.07,
//      "min_allowed_voltage":20.4,                          (optional)
//      "appliances":[{"id":"A1","current_a":0.12,"distance_ft":100,
//                     "listed_min_voltage":20.4}, ...]}
//
//   fp_calculate_battery_capacity_json  input:
//     {"standby_current_a":0.2,"standby_hours":24,"alarm_current_a":1.0,
//      "alarm_minutes":5,"safety_margin":1.20,"ambient_temp_c":25}
//
//   fp_calculate_pump_operating_point_json  input:
//     {"rated_flow_gpm":1500,"rated_pressure_psi":100,
//      "shutoff_pressure_ratio":1.20,          (or give the anchors directly)
//      "pressure_ratio_at_150_percent":0.72,
//      "suction_pressure_psi":0,               (optional, default 0)
//      "nodes":[...], "pipes":[...]}           (same schema as above)
//
// On a parse error or malformed input the result JSON carries
// "success":false and an "error_message"; the function never returns NULL
// except on allocation failure.
FP_API const char* fp_solve_hydraulic_network_json(const char* input_json);
FP_API const char* fp_calculate_nac_voltage_drop_json(const char* input_json);
FP_API const char* fp_calculate_battery_capacity_json(const char* input_json);
FP_API const char* fp_calculate_pump_operating_point_json(const char* input_json);

// Release a string returned by any fp_* function above. NULL is a no-op.
FP_API void fp_free_string(const char* str);

#ifdef __cplusplus
}
#endif

#endif // FIRE_PROTECTION_C_API_H
