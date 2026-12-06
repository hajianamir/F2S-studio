#include "fire_protection/pump_curve.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace fire_protection::hydraulics;

namespace {

int failures = 0;

void expect_near(double actual, double expected, const std::string& label, double tol = 1e-6) {
    if (std::abs(actual - expected) > tol) {
        std::cerr << "[FAIL] " << label << ": expected " << expected
                  << ", got " << actual << "\n";
        ++failures;
        return;
    }
    std::cout << "[PASS] " << label << " = " << actual << "\n";
}
void expect_true(bool cond, const std::string& label) {
    if (!cond) { std::cerr << "[FAIL] " << label << "\n"; ++failures; return; }
    std::cout << "[PASS] " << label << "\n";
}
void expect_false(bool cond, const std::string& label) { expect_true(!cond, label); }

// ---------------------------------------------------------------------------
// NFPA 20 6.2.1 / 6.2.2 envelope, anchored to a published-style curve:
//   1500 gpm @ 100 psi rated, 120 psi shutoff, 72 psi at 150 % flow.
// ---------------------------------------------------------------------------
void test_power_law_reproduces_anchors_exactly() {
    PumpCurve c;
    const bool ok = PumpCurve::fit_from_anchors(1500.0, 120.0, 100.0, 72.0, c);
    expect_true(ok, "fit from NFPA 20 anchors succeeds");
    // The whole point of the power law: all three anchors are hit exactly.
    expect_near(c.head_at(0.0), 120.0, "H(0) = shutoff head", 1e-9);
    expect_near(c.head_at(1500.0), 100.0, "H(Qr) = rated head", 1e-9);
    expect_near(c.head_at(2250.0), 72.0, "H(1.5Qr) = 150 % head", 1e-9);
    // Reference coefficients from the independent Python derivation.
    expect_near(c.curve_coefficient_k, 2.775262e-06, "power-law k", 1e-12);
    expect_near(c.curve_exponent_m, 2.159172, "power-law m", 1e-6);
}

// A flat-topped curve (120/100/72) is what broke the quadratic model: a quadratic
// fitted to these anchors has a NEGATIVE linear term and rises before it falls.
void test_flat_topped_curve_is_monotone() {
    PumpCurve c = PumpCurve::from_rated_point(1500.0, 100.0, 1.20, 0.72);
    expect_true(c.isValid(), "flat-topped curve accepted");
    double prev = c.head_at(0.0);
    for (double q = 50.0; q <= 2250.0; q += 50.0) {
        const double h = c.head_at(q);
        if (h > prev + 1e-9) {
            std::cerr << "[FAIL] curve is not monotone at Q=" << q << "\n";
            ++failures;
            return;
        }
        prev = h;
    }
    std::cout << "[PASS] flat-topped curve is strictly decreasing over [0, 1.5Qr]\n";
}

void test_steep_curve_anchors() {
    // 140/100/65 is exactly the NFPA 20 worst-case admissible envelope corner.
    PumpCurve c;
    expect_true(PumpCurve::fit_from_anchors(1500.0, 140.0, 100.0, 65.0, c),
                "140/100/65 curve fits");
    expect_near(c.head_at(2250.0), 65.0, "H(1.5Qr) = 65", 1e-9);
    expect_true(c.isValid(), "140/100/65 accepted as valid");
}

void test_envelope_accepts_compliant_curve() {
    PumpCurve c = PumpCurve::from_rated_point(1500.0, 100.0, 1.20, 0.72);
    const auto env = c.check_nfpa20_envelope();
    expect_near(env.shutoff_pressure_ratio, 1.20, "shutoff ratio = 1.20");
    expect_near(env.pressure_ratio_at_150_percent, 0.72, "150 % ratio = 0.72");
    expect_true(env.is_compliant, "1.20 / 0.72 curve complies with NFPA 20");
}

void test_envelope_rejects_excessive_shutoff() {
    // 6.2.2: shutoff shall not exceed 140 % of rated head.
    PumpCurve c = PumpCurve::from_rated_point(1500.0, 100.0, 1.45, 0.75);
    const auto env = c.check_nfpa20_envelope();
    expect_near(env.shutoff_pressure_ratio, 1.45, "shutoff ratio = 1.45");
    expect_true(env.shutoff_too_high, "shutoff > 140 % flagged");
    expect_false(env.is_compliant, "1.45 curve rejected by NFPA 20 6.2.2");
}

void test_envelope_rejects_low_150_percent_head() {
    // 6.2.1: not less than 65 % of rated head at 150 % of rated capacity.
    PumpCurve c = PumpCurve::from_rated_point(1500.0, 100.0, 1.20, 0.60);
    const auto env = c.check_nfpa20_envelope();
    expect_near(env.pressure_ratio_at_150_percent, 0.60, "150 % ratio = 0.60");
    expect_true(env.pressure_at_150_percent_too_low, "150 % head < 65 % flagged");
    expect_false(env.is_compliant, "0.60 curve rejected by NFPA 20 6.2.1");
}

void test_envelope_boundary_is_inclusive() {
    // The code limits are inclusive: exactly 1.40 and exactly 0.65 must pass.
    PumpCurve c = PumpCurve::from_rated_point(1500.0, 100.0, 1.40, 0.65);
    const auto env = c.check_nfpa20_envelope();
    expect_near(env.shutoff_pressure_ratio, 1.40, "boundary shutoff ratio = 1.40");
    expect_near(env.pressure_ratio_at_150_percent, 0.65, "boundary 150 % ratio = 0.65");
    expect_true(env.is_compliant, "1.40 / 0.65 boundary curve complies");
}

void test_head_flow_inversion() {
    PumpCurve c = PumpCurve::from_rated_point(1500.0, 100.0, 1.20, 0.72);
    // flow_at(head_at(Q)) must return Q for any flow on the curve.
    for (double q : {0.0, 250.0, 750.0, 1200.0, 1500.0, 2000.0, 2250.0}) {
        const double h = c.head_at(q);
        const double back = c.flow_at(h);
        expect_near(back, q, "flow_at(head_at(Q)) round-trips at Q=" + std::to_string(q), 1e-6);
    }
    expect_near(c.flow_at(c.shutoff_head_psi), 0.0, "flow at shutoff head is zero", 1e-12);
}

void test_degenerate_anchors_rejected() {
    PumpCurve c;
    expect_false(PumpCurve::fit_from_anchors(0.0, 120.0, 100.0, 72.0, c),
                 "zero rated flow rejected");
    expect_false(PumpCurve::fit_from_anchors(1500.0, 120.0, 100.0, 130.0, c),
                 "anchors with H150 > Hr (rising curve) rejected");
    expect_false(PumpCurve::fit_from_anchors(1500.0, 100.0, 100.0, 72.0, c),
                 "zero-head-drop at rated flow rejected");
}

// ---------------------------------------------------------------------------
// Demand curve at a fixed supply pressure (independent of the pump).
// Tree: SRC -> N1 -> N2 -> N3, K = 5.6, 2.067/1.380/1.049 in, 50/12/12 ft.
// ---------------------------------------------------------------------------
std::vector<Node> tree_nodes() {
    return {
        {"SRC", 0.0, 0.0, 0.0, 0.0, true},
        {"N1", 10.0, 5.6, 7.0, 0.0, false},
        {"N2", 10.0, 5.6, 7.0, 0.0, false},
        {"N3", 10.0, 5.6, 7.0, 0.0, false},
    };
}
std::vector<Pipe> tree_pipes() {
    return {
        {"P_SRC", "SRC", "N1", 2.067, 50.0, 120.0, 0.046, 0.0},
        {"P12", "N1", "N2", 1.380, 12.0, 120.0, 0.046, 0.0},
        {"P23", "N2", "N3", 1.049, 12.0, 120.0, 0.046, 0.0},
    };
}

void test_supply_point_matches_hand_calculation() {
    // At exactly 12.579079 psi the most remote sprinkler lands on its 7 psi
    // minimum; that value was derived independently (Python) from the physics.
    const auto sp = solve_tree_at_supply_pressure(tree_nodes(), tree_pipes(), 12.579079);
    expect_true(sp.solved, "demand curve solved at 12.579079 psi");
    expect_near(sp.total_flow_gpm, 45.644470, "total flow at critical supply pressure", 1e-4);
    expect_near(sp.node_pressures_psi[3], 7.0, "remote sprinkler at 7 psi", 1e-4);
    expect_near(sp.node_pressures_psi[1], 7.766495, "N1 at 7.766495 psi", 1e-4);
    // Mass balance: the source pipe carries the sum of the three sprinkler flows.
    expect_near(sp.pipe_flows_gpm[0], sp.total_flow_gpm, "source pipe carries total flow", 1e-9);
    // N1 discharges K*sqrt(P1); P12 must carry exactly the subtree below it.
    expect_near(sp.pipe_flows_gpm[1], sp.total_flow_gpm - 5.6 * std::sqrt(sp.node_pressures_psi[1]),
                "P12 = total flow minus N1 discharge", 1e-6);
}

void test_supply_point_increases_with_pressure() {
    // Demand must be monotone non-decreasing in supply pressure; the operating
    // point bisection depends on this property.
    double prev = -1.0;
    for (double p = 10.0; p <= 60.0; p += 10.0) {
        const auto sp = solve_tree_at_supply_pressure(tree_nodes(), tree_pipes(), p);
        expect_true(sp.solved, "demand solved at " + std::to_string(p) + " psi");
        expect_true(sp.total_flow_gpm > prev,
                    "demand increases with pressure (" + std::to_string(sp.total_flow_gpm) + ")");
        prev = sp.total_flow_gpm;
    }
}

void test_supply_point_rejects_loop() {
    auto nodes = tree_nodes();
    auto pipes = tree_pipes();
    pipes.push_back({"P_LOOP", "N1", "N3", 1.5, 30.0, 120.0, 0.046, 0.0});
    const auto sp = solve_tree_at_supply_pressure(nodes, pipes, 20.0);
    expect_false(sp.solved, "loop rejected by the tree demand solver");
}

void test_supply_point_rejects_disconnected() {
    auto nodes = tree_nodes();
    nodes.push_back({"ORPHAN", 0.0, 5.6, 7.0, 0.0, false});
    const auto sp = solve_tree_at_supply_pressure(nodes, tree_pipes(), 20.0);
    expect_false(sp.solved, "disconnected node rejected");
}

// ---------------------------------------------------------------------------
// Operating point = intersection of the pump curve and the demand curve.
// ---------------------------------------------------------------------------
void test_operating_point_balances_pump_and_demand() {
    PumpCurve pump = PumpCurve::from_rated_point(1500.0, 100.0, 1.20, 0.72);
    const auto op = find_pump_operating_point(tree_nodes(), tree_pipes(), pump, 0.0);
    expect_true(op.converged, "operating point converged");
    // The defining invariant: at the operating flow, pump head == system demand.
    const double pump_head = pump.head_at(op.operating_flow_gpm);
    expect_near(op.net_pump_head_psi, pump_head, "reported head equals curve at Q", 1e-9);
    expect_near(op.total_supply_pressure_psi, pump_head,
                "pump head equals system demand pressure (zero suction)", 1e-6);
    // And re-solving the demand curve at that pressure reproduces the flow.
    const auto sp = solve_tree_at_supply_pressure(tree_nodes(), tree_pipes(),
                                                  op.total_supply_pressure_psi);
    expect_near(sp.total_flow_gpm, op.operating_flow_gpm,
                "demand at operating pressure matches operating flow", 1e-4);
    expect_true(op.operating_flow_gpm > 0.0, "pump delivers positive flow");
    expect_true(op.operating_flow_gpm < 1500.0,
                "operating flow sits below rated on the demand curve");
    // Exact values from an independent Python derivation of the same physics.
    expect_near(op.operating_flow_gpm, 172.457051, "operating flow = 172.457051 gpm", 1e-4);
    expect_near(op.total_supply_pressure_psi, 119.812638,
                "operating pressure = 119.812638 psi", 1e-4);
}

void test_operating_point_respects_suction_pressure() {
    PumpCurve pump = PumpCurve::from_rated_point(1500.0, 100.0, 1.20, 0.72);
    const auto dry = find_pump_operating_point(tree_nodes(), tree_pipes(), pump, 0.0);
    const auto wet = find_pump_operating_point(tree_nodes(), tree_pipes(), pump, 30.0);
    expect_true(dry.converged && wet.converged, "both suction cases converge");
    expect_true(wet.operating_flow_gpm > dry.operating_flow_gpm,
                "suction pressure raises the operating flow");
    expect_near(wet.total_supply_pressure_psi,
                wet.net_pump_head_psi + 30.0,
                "total supply = net pump head + suction", 1e-6);
}

void test_operating_point_rejects_bad_pump() {
    PumpCurve invalid;   // default-constructed: not valid
    const auto op = find_pump_operating_point(tree_nodes(), tree_pipes(), invalid, 0.0);
    expect_false(op.converged, "invalid pump curve yields no operating point");
}

} // namespace

int main() {
    std::cout << "--- Fire Pump Curve Tests (NFPA 20 Ch.6) ---\n";
    test_power_law_reproduces_anchors_exactly();
    test_flat_topped_curve_is_monotone();
    test_steep_curve_anchors();
    test_envelope_accepts_compliant_curve();
    test_envelope_rejects_excessive_shutoff();
    test_envelope_rejects_low_150_percent_head();
    test_envelope_boundary_is_inclusive();
    test_head_flow_inversion();
    test_degenerate_anchors_rejected();
    test_supply_point_matches_hand_calculation();
    test_supply_point_increases_with_pressure();
    test_supply_point_rejects_loop();
    test_supply_point_rejects_disconnected();
    test_operating_point_balances_pump_and_demand();
    test_operating_point_respects_suction_pressure();
    test_operating_point_rejects_bad_pump();
    if (failures) { std::cerr << failures << " pump curve test(s) FAILED.\n"; return 1; }
    std::cout << "All pump curve tests passed.\n";
    return 0;
}
