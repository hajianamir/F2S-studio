#ifndef FIRE_PROTECTION_UNITS_HPP
#define FIRE_PROTECTION_UNITS_HPP

// Centralised unit-conversion factors and physical constants.
// Single source of truth for all engineering calculations in the core.
// All values are exact (or exact-by-definition) unless noted.

namespace fire_protection {
namespace units {

// ---- Volumetric flow ----
// 1 US gallon (liquid) = 3.785411784 L exactly
constexpr double GPM_TO_LPM  = 3.785411784;
constexpr double LPM_TO_GPM  = 1.0 / GPM_TO_LPM;

// ---- Pressure ----
constexpr double PSI_TO_BAR  = 0.0689475729;   // 1 psi = 6894.75729 Pa; 1 bar = 100000 Pa
constexpr double BAR_TO_PSI  = 1.0 / PSI_TO_BAR;
constexpr double PSI_TO_KPA  = 6.89475729;
constexpr double KPA_TO_PSI  = 1.0 / PSI_TO_KPA;

// ---- Length ----
constexpr double INCH_TO_MM    = 25.4;         // exact by definition
constexpr double MM_TO_INCH    = 1.0 / INCH_TO_MM;
constexpr double FEET_TO_METER = 0.3048;       // exact by definition
constexpr double METER_TO_FEET = 1.0 / FEET_TO_METER;

// ---- Hydraulic / fluid constants (US customary) ----
// Static water column: 1 ft H2O = 0.4335275 psi (at 4 C, standard gravity).
// NFPA 13 hydraulic calc practice commonly rounds to 0.433 psi/ft.
constexpr double PSI_PER_FT_H2O   = 0.4335275;
constexpr double FT_H2O_PER_PSI   = 1.0 / PSI_PER_FT_H2O;  // ~2.3067
// GPM -> cubic feet per second (1 ft^3 = 7.480519 gal)
constexpr double GPM_TO_CFS       = 1.0 / 7.4805194805;
// GPM -> cubic metres per second
constexpr double GPM_TO_M3S       = 0.0000630902;
// 1 metre of water column -> psi
constexpr double M_H2O_TO_PSI     = 9.80665 / 6.89475729;  // ~1.42233
// Standard gravity (SI)
constexpr double G_SI             = 9.80665;

// ---- Hazen-Williams (US customary) ----
// The classic empirical coefficient yields HEAD LOSS IN FEET of water:
//   h_f [ft] = 4.52 * L[ft] * Q[gpm]^1.85 / (C^1.85 * d[inch]^4.87)
// Convert to psi by dividing by FT_H2O_PER_PSI.
constexpr double HW_COEFF_US      = 4.52;
constexpr double HW_EXP_FLOW      = 1.85;
constexpr double HW_EXP_DIAM      = 4.87;
// Hardy Cross exponent for Hazen-Williams head-loss-vs-flow (n in dQ formula).
constexpr double HW_CROSS_N       = 1.85;

// ---- Pipe geometry ----
constexpr double SQFT_PER_SQINCH = 1.0 / 144.0;

inline double gpm_to_lpm(double gpm)   { return gpm * GPM_TO_LPM; }
inline double lpm_to_gpm(double lpm)   { return lpm * LPM_TO_GPM; }

inline double psi_to_bar(double psi)   { return psi * PSI_TO_BAR; }
inline double bar_to_psi(double bar)   { return bar * BAR_TO_PSI; }
inline double psi_to_kpa(double psi)   { return psi * PSI_TO_KPA; }
inline double kpa_to_psi(double kpa)   { return kpa * KPA_TO_PSI; }

inline double inch_to_mm(double inches)  { return inches * INCH_TO_MM; }
inline double mm_to_inch(double mm)      { return mm * MM_TO_INCH; }

inline double feet_to_meter(double feet) { return feet * FEET_TO_METER; }
inline double meter_to_feet(double m)    { return m * METER_TO_FEET; }

// Internal pipe cross-sectional area in square feet from internal diameter in inches.
inline double pipe_area_sqft(double internal_diameter_inch) {
    const double r_ft = (internal_diameter_inch / 12.0) / 2.0;
    return 3.14159265358979323846 * r_ft * r_ft;
}

// Mean flow velocity in ft/s from a flow in GPM and internal diameter in inches.
inline double velocity_fps(double flow_gpm, double internal_diameter_inch) {
    const double area = pipe_area_sqft(internal_diameter_inch);
    return (area > 0.0) ? (flow_gpm * GPM_TO_CFS / area) : 0.0;
}

} // namespace units
} // namespace fire_protection

#endif // FIRE_PROTECTION_UNITS_HPP
