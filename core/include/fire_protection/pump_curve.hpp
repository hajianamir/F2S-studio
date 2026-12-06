#ifndef FIRE_PROTECTION_PUMP_CURVE_HPP
#define FIRE_PROTECTION_PUMP_CURVE_HPP

#include "fire_protection/c_api.h"
#include "fire_protection/hydraulics.hpp"

#include <cmath>
#include <vector>

namespace fire_protection {
namespace hydraulics {

// ---------------------------------------------------------------------------
// Fire pump performance curve and operating-point determination (NFPA 20).
//
// NFPA 20 6.2.1 / 6.2.2 constrain the shape of a fire pump curve relative to
// its nameplate (rated) point:
//
//   6.2.1  the pump shall furnish not less than 150 % of rated capacity at
//          not less than 65 % of total rated head;
//   6.2.2  the shutoff head shall not exceed 140 % of rated head.
//
// The standard places NO lower bound on shutoff head, so none is asserted here.
//
// Curve model. The three published anchors (shutoff, rated, 150 % flow) are
// reproduced EXACTLY by the power law
//
//       H(Q) = H0 - k * Q^m,          m = ln[(H0-H150)/(H0-Hr)] / ln(1.5)
//
// which is the classic fire-pump form. Unlike a quadratic fitted to the same
// anchors, it is monotonically decreasing for every admissible anchor set: a
// flat-topped pump curve (e.g. 120 / 100 / 72) forces a *negative* linear term
// in a quadratic fit, producing a curve that rises before it falls. The power
// law has no such pathology, so a certified curve can never be rejected merely
// because it is flat at the top.
// ---------------------------------------------------------------------------

// NFPA 20 6.2.1 / 6.2.2 acceptance ratios.
struct PumpCurveLimits {
    double max_shutoff_pressure_ratio{1.40};              // H(0)/H(rated) <= 1.40
    double min_pressure_ratio_at_150_percent_flow{0.65};  // H(1.5Qr)/H(Qr) >= 0.65
};

struct PumpCurveEnvelope {
    bool is_compliant{true};
    bool shutoff_too_high{false};
    bool pressure_at_150_percent_too_low{false};
    double shutoff_pressure_ratio{0.0};        // H(0) / H(rated)
    double pressure_ratio_at_150_percent{0.0}; // H(1.5Qr) / H(rated)
};

class FP_API PumpCurve {
public:
    double shutoff_head_psi{0.0};              // H0
    double rated_head_psi{0.0};                // Hr
    double head_at_150_percent_flow_psi{0.0};  // H150
    double rated_flow_gpm{0.0};                // Qr
    double curve_coefficient_k{0.0};           // k [psi / gpm^m]
    double curve_exponent_m{0.0};              // m [-]

    // A curve is usable only when finite and strictly decreasing in flow over
    // [0, 1.5*Qr]. Degenerate anchors (H150 >= Hr) describe a pump that gains
    // head with flow, which no fire pump does, and are rejected.
    bool isValid() const {
        if (!std::isfinite(rated_flow_gpm) || !(rated_flow_gpm > 0.0)) return false;
        if (!std::isfinite(rated_head_psi) || !(rated_head_psi > 0.0)) return false;
        if (!std::isfinite(shutoff_head_psi) || !(shutoff_head_psi > 0.0)) return false;
        if (!std::isfinite(head_at_150_percent_flow_psi)) return false;
        if (!std::isfinite(curve_coefficient_k) || !(curve_coefficient_k >= 0.0)) return false;
        if (!std::isfinite(curve_exponent_m) || !(curve_exponent_m > 0.0)) return false;
        return true;
    }

    // Net head delivered at a flow [psi]. May go negative past run-out, which is
    // physically honest: the pump cannot push beyond its own curve.
    double head_at(double flow_gpm) const {
        if (!isValid()) return 0.0;
        const double q = (flow_gpm > 0.0) ? flow_gpm : 0.0;
        return shutoff_head_psi - curve_coefficient_k * std::pow(q, curve_exponent_m);
    }

    // Flow the pump delivers at a net head [gpm]; 0 at or above shutoff.
    double flow_at(double head_psi) const {
        if (!isValid()) return 0.0;
        const double deficit = shutoff_head_psi - head_psi;
        if (!(deficit > 0.0)) return 0.0;
        if (curve_coefficient_k <= 0.0) return 0.0;
        return std::pow(deficit / curve_coefficient_k, 1.0 / curve_exponent_m);
    }

    // Fit the power law exactly through the three certified anchors.
    static bool fit_from_anchors(double rated_flow_gpm, double shutoff_head_psi,
                                 double rated_head_psi, double head_at_150_percent_psi,
                                 PumpCurve& out) {
        if (!(rated_flow_gpm > 0.0) || !(shutoff_head_psi > 0.0) ||
            !(rated_head_psi > 0.0) || !(head_at_150_percent_psi > 0.0)) {
            return false;
        }
        const double d_rated = shutoff_head_psi - rated_head_psi;
        const double d_150 = shutoff_head_psi - head_at_150_percent_psi;
        if (!(d_rated > 0.0) || !(d_150 > d_rated)) {
            return false;   // not a decreasing curve
        }
        const double m = std::log(d_150 / d_rated) / std::log(1.5);
        if (!(m > 0.0) || !std::isfinite(m)) return false;
        const double k = d_rated / std::pow(rated_flow_gpm, m);
        if (!(k > 0.0) || !std::isfinite(k)) return false;
        out = PumpCurve{};
        out.shutoff_head_psi = shutoff_head_psi;
        out.rated_head_psi = rated_head_psi;
        out.head_at_150_percent_flow_psi = head_at_150_percent_psi;
        out.rated_flow_gpm = rated_flow_gpm;
        out.curve_coefficient_k = k;
        out.curve_exponent_m = m;
        return out.isValid();
    }

    // Build from the rated point plus the two ratios read off the certified curve.
    static PumpCurve from_rated_point(double rated_flow_gpm, double rated_head_psi,
                                      double shutoff_pressure_ratio,
                                      double pressure_ratio_at_150_percent_flow) {
        PumpCurve curve;
        (void)fit_from_anchors(rated_flow_gpm,
                              rated_head_psi * shutoff_pressure_ratio,
                              rated_head_psi,
                              rated_head_psi * pressure_ratio_at_150_percent_flow,
                              curve);
        return curve;
    }

    // NFPA 20 6.2.1 / 6.2.2 acceptance test.
    PumpCurveEnvelope check_nfpa20_envelope(
        const PumpCurveLimits& limits = PumpCurveLimits{}) const {
        PumpCurveEnvelope e;
        if (!isValid()) { e.is_compliant = false; e.shutoff_too_high = true; return e; }
        e.shutoff_pressure_ratio = shutoff_head_psi / rated_head_psi;
        e.pressure_ratio_at_150_percent = head_at_150_percent_flow_psi / rated_head_psi;
        e.shutoff_too_high =
            e.shutoff_pressure_ratio > limits.max_shutoff_pressure_ratio + 1e-12;
        e.pressure_at_150_percent_too_low =
            e.pressure_ratio_at_150_percent <
            limits.min_pressure_ratio_at_150_percent_flow - 1e-12;
        e.is_compliant = !(e.shutoff_too_high || e.pressure_at_150_percent_too_low);
        return e;
    }
};

// System demand curve solved at a FIXED source pressure: every sprinkler
// discharges K*sqrt(P) at its own solved pressure, and flows accumulate to the
// source so nodal continuity holds exactly.
struct SupplyPoint {
    bool solved{false};
    double supply_pressure_psi{0.0};
    double total_flow_gpm{0.0};
    std::vector<double> node_pressures_psi;   // in the input node order
    std::vector<double> pipe_flows_gpm;       // in the input pipe order
};

// Operating point where a pump curve intersects the system demand curve.
struct PumpOperatingPoint {
    bool converged{false};
    double suction_pressure_psi{0.0};
    double operating_flow_gpm{0.0};
    double net_pump_head_psi{0.0};         // pump curve value at the operating flow
    double total_supply_pressure_psi{0.0}; // net head + suction pressure
    double pressure_at_operating_flow_psi{0.0}; // demand curve value (== supply)
    bool pump_satisfies_demand{false};     // every sprinkler met its minimum
    int iterations{0};
};

// Solve a branched network at a fixed supply pressure.
FP_API SupplyPoint solve_tree_at_supply_pressure(
    const std::vector<Node>& nodes,
    const std::vector<Pipe>& pipes,
    double supply_pressure_psi,
    HeadLossFormula formula = HeadLossFormula::HazenWilliams,
    int max_iterations = 200,
    double tolerance_psi = 1e-10);

// Intersect the pump curve with the demand curve by bisection on supply pressure
// (demand is monotone non-decreasing in pressure, so the root is unique).
FP_API PumpOperatingPoint find_pump_operating_point(
    const std::vector<Node>& nodes,
    const std::vector<Pipe>& pipes,
    const PumpCurve& pump,
    double suction_pressure_psi = 0.0,
    HeadLossFormula formula = HeadLossFormula::HazenWilliams);

} // namespace hydraulics
} // namespace fire_protection

#endif // FIRE_PROTECTION_PUMP_CURVE_HPP
