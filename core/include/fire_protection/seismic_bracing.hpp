#ifndef FIRE_PROTECTION_SEISMIC_BRACING_HPP
#define FIRE_PROTECTION_SEISMIC_BRACING_HPP

#include "fire_protection/c_api.h"
#include <string>

namespace fire_protection {
namespace seismic {

// Input for an NFPA 13 Chapter 18 zone-of-influence sway brace calculation.
struct SeismicZoneInput {
    // Short-period spectral acceleration S_ds from ASCE 7 / NFPA 13 Ch.18.
    double short_period_spectral_acceleration_sds{1.0};
    // Component importance factor I_p. NFPA 13 requires I_p = 1.5 for fire protection systems.
    double component_importance_factor_ip{1.5};
    // Total water-filled pipe weight within the zone of influence W_p [lb].
    double total_pipe_weight_lbs{1200.0};
    // Sway brace installation angle measured FROM VERTICAL [degrees], typically 30-90.
    double brace_angle_degrees{45.0};
};

struct SeismicBraceResult {
    double seismic_coefficient_cp{0.0};         // C_p = 0.5 * S_ds * I_p  (NFPA 13 Ch.18)
    double horizontal_seismic_force_f_pw{0.0};  // F_pw = C_p * W_p  [lb]
    double required_brace_load_lbs{0.0};        // Axial load along the brace = F_pw / sin(angle)
    bool   input_valid{false};                  // All inputs within NFPA-permitted ranges.
    std::string validation_message;             // Empty when input_valid is true.
    // NOTE: A "recommended_brace_type" is intentionally NOT returned. Sway-brace load
    // ratings come from the manufacturer's UL/FM listing and must be selected against
    // that listing - not from a generic load threshold baked into this library.
};

class FP_API SeismicEngine {
public:
    // NFPA 13 Chapter 18 seismic coefficient C_p = 0.5 * S_ds * I_p.
    // The historical NFPA 13 (2019) equation 18.5.9.3 does NOT impose a cap on C_p.
    // The previously fabricated min(..., 0.50) cap has been removed. If a project's
    // governing code/edition imposes a cap, it must be applied explicitly by the caller.
    static double seismic_coefficient_cp(double sds, double ip);

    // Horizontal seismic force F_pw = C_p * W_p [lb].
    static double horizontal_force_pw(double cp, double wp);

    // Axial load along a brace at 'brace_angle_degrees' from vertical = F_pw / sin(angle).
    // Returns the required brace design load in pounds.
    static double required_brace_load_lbs(double fpw, double brace_angle_degrees,
                                          bool* angle_valid = nullptr);

    // Validate the NFPA 13 Chapter 18 input ranges. Returns true when all inputs are usable.
    static bool validate_input(const SeismicZoneInput& input, std::string& message);

    // Full calculation. Populates input_valid / validation_message on bad input.
    static SeismicBraceResult calculate_sway_brace_load(const SeismicZoneInput& input);
};

} // namespace seismic
} // namespace fire_protection

#endif // FIRE_PROTECTION_SEISMIC_BRACING_HPP
