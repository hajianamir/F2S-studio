#include "fire_protection/seismic_bracing.hpp"

#include <cmath>

// MSVC does not define M_PI by default in strict C++ mode; define it ourselves.
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include <sstream>

namespace fire_protection {
namespace seismic {

double SeismicEngine::seismic_coefficient_cp(double sds, double ip) {
    // NFPA 13 Chapter 18 seismic coefficient: C_p = 0.5 * S_ds * I_p.
    // No cap is imposed here (see header note); the caller applies any code-specific cap.
    return 0.5 * sds * ip;
}

double SeismicEngine::horizontal_force_pw(double cp, double wp) {
    // NFPA 13 Chapter 18: F_pw = C_p * W_p.
    return cp * wp;
}

double SeismicEngine::required_brace_load_lbs(double fpw, double brace_angle_degrees,
                                              bool* angle_valid) {
    const double angle_rad = brace_angle_degrees * (M_PI / 180.0);
    const double sin_angle = std::sin(angle_rad);
    if (angle_valid) *angle_valid = (sin_angle > 1e-6);
    // Axial brace load: the brace resists the horizontal force F_pw through its
    // horizontal component brace_force * sin(angle_from_vertical).
    // => brace_force = F_pw / sin(angle_from_vertical). At 45 deg this is F_pw * sqrt(2).
    if (sin_angle <= 1e-6) {
        return 0.0;   // Invalid angle (0 or 180 deg) - caller must check angle_valid.
    }
    return fpw / sin_angle;
}

bool SeismicEngine::validate_input(const SeismicZoneInput& input, std::string& message) {
    std::ostringstream ss;
    bool ok = true;

    if (input.short_period_spectral_acceleration_sds <= 0.0) {
        ss << "S_ds must be positive. ";
        ok = false;
    }
    if (input.component_importance_factor_ip <= 0.0) {
        ss << "I_p must be positive (NFPA 13 requires 1.5 for fire protection systems). ";
        ok = false;
    }
    if (input.total_pipe_weight_lbs <= 0.0) {
        ss << "W_p must be positive. ";
        ok = false;
    }
    // Brace angle from vertical must lie in the open interval (0, 180) so sin(angle) > 0;
    // practical NFPA 13 sway braces are installed between 30 and 90 degrees.
    if (input.brace_angle_degrees <= 0.0 || input.brace_angle_degrees >= 180.0) {
        ss << "Brace angle must be between 0 and 180 degrees from vertical. ";
        ok = false;
    }

    message = ss.str();
    return ok;
}

SeismicBraceResult SeismicEngine::calculate_sway_brace_load(const SeismicZoneInput& input) {
    SeismicBraceResult res;

    res.input_valid = validate_input(input, res.validation_message);
    if (!res.input_valid) {
        res.seismic_coefficient_cp = 0.0;
        res.horizontal_seismic_force_f_pw = 0.0;
        res.required_brace_load_lbs = 0.0;
        return res;
    }

    res.seismic_coefficient_cp = seismic_coefficient_cp(
        input.short_period_spectral_acceleration_sds, input.component_importance_factor_ip);
    res.horizontal_seismic_force_f_pw = horizontal_force_pw(
        res.seismic_coefficient_cp, input.total_pipe_weight_lbs);

    bool angle_ok = false;
    res.required_brace_load_lbs = required_brace_load_lbs(
        res.horizontal_seismic_force_f_pw, input.brace_angle_degrees, &angle_ok);
    if (!angle_ok) {
        res.input_valid = false;
        res.validation_message = "Brace angle produces a zero/horizontal installation; "
                                 "the axial load is undefined.";
        res.required_brace_load_lbs = 0.0;
    }

    // NOTE: no fabricated brace-type selection. See header.
    return res;
}

} // namespace seismic
} // namespace fire_protection