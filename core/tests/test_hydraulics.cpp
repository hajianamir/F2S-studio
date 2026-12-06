#include "fire_protection/hydraulics.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace fire_protection::hydraulics;

namespace {

int failures = 0;
void expect_near(double actual, double expected, const std::string& label, double tol = 0.01) {
    if (std::abs(actual - expected) > tol) {
        std::cerr << "[FAIL] " << label << ": expected " << expected << ", got " << actual << "\n";
        ++failures;
        return;
    }
    std::cout << "[PASS] " << label << " = " << actual << "\n";
}
void expect_true(bool cond, const std::string& label) {
    if (!cond) { std::cerr << "[FAIL] " << label << "\n"; ++failures; return; }
    std::cout << "[PASS] " << label << "\n";
}

// Helper: recover the start/end node id of a pipe by its id.
std::string pipe_start_id(const std::string& pid, const std::vector<Pipe>& pipes) {
    for (const auto& p : pipes) if (p.id == pid) return p.start_node_id;
    return "";
}
std::string pipe_end_id(const std::string& pid, const std::vector<Pipe>& pipes) {
    for (const auto& p : pipes) if (p.id == pid) return p.end_node_id;
    return "";
}


// Hazen-Williams must return PSI (the classic 4.52 constant yields feet of head).
// Q=100 gpm, C=120, d=2.067 in, L=100 ft -> 9.396 ft head = 4.073 psi.
void test_hazen_williams_psi() {
    double psi = HydraulicEngine::calculate_hazen_williams_loss_psi(100.0, 100.0, 120.0, 2.067);
    expect_near(psi, 4.073, "HW 100gpm/C120/2.067in/100ft = psi (not ft-head)", 0.02);
    // The old buggy value was the feet-of-head number (~9.40) mislabelled as psi.
    expect_true(psi < 5.0, "HW returns psi, not the ~9.4 ft-of-head value");
}

// Sprinkler orifice: Q = K * sqrt(P).  K=5.6, P=10 -> 17.709 gpm.
void test_sprinkler_flow() {
    double q = HydraulicEngine::calculate_sprinkler_flow_gpm(5.6, 10.0);
    expect_near(q, 17.709, "Q = 5.6*sqrt(10)", 0.001);
}

// Tree solver: continuity - each pipe carries the SUM of downstream sprinkler flow.
void test_tree_continuity() {
    HydraulicEngine engine;
    std::vector<Node> nodes = {
        {"SRC", 0.0, 0.0, 0.0, 0.0, true},
        {"N1",  10.0, 5.6, 7.0, 0.0, false},
        {"N2",  10.0, 5.6, 7.0, 0.0, false},
        {"N3",  10.0, 5.6, 7.0, 0.0, false},
    };
    std::vector<Pipe> pipes = {
        {"P_SRC", "SRC", "N1", 2.067, 50.0, 120.0, 0.046, 0.0},
        {"P12",   "N1", "N2", 1.380, 12.0, 120.0, 0.046, 0.0},
        {"P23",   "N2", "N3", 1.049, 12.0, 120.0, 0.046, 0.0},
    };

    auto r = engine.solve_tree_network(nodes, pipes);
    expect_true(r.success && r.converged, "tree solver converged");

    // Sum of the three sprinkler discharges.
    double sum_q = 0.0;
    for (const auto& n : r.node_results) if (n.node_id != "SRC") sum_q += n.total_demand_gpm;

    // The source pipe must carry the TOTAL downstream flow (continuity).
    double src_pipe_flow = 0.0;
    for (const auto& p : r.pipe_results) if (p.pipe_id == "P_SRC") src_pipe_flow = p.flow_rate_gpm;
    expect_near(src_pipe_flow, sum_q, "P_SRC carries sum of all sprinklers (continuity)", 0.05);

    // The most remote sprinkler must sit at its 7 psi minimum (critical node).
    double p_n3 = 0.0;
    for (const auto& n : r.node_results) if (n.node_id == "N3") p_n3 = n.pressure_psi;
    expect_near(p_n3, 7.0, "most remote sprinkler at its 7 psi minimum", 0.05);

    // Source pressure must exceed every sprinkler pressure (energy loss downstream).
    double src_p = r.source_operating_pressure_psi;
    expect_true(src_p >= p_n3, "source pressure >= most remote sprinkler pressure");
}

// Tree solver: every sprinkler stays at/above its minimum.
void test_tree_all_above_minimum() {
    HydraulicEngine engine;
    std::vector<Node> nodes = {
        {"SRC", 0.0, 0.0, 0.0, 0.0, true},
        {"A", 5.0, 5.6, 7.0, 0.0, false},
        {"B", 5.0, 8.2, 7.0, 0.0, false},
        {"C", 5.0, 5.6, 7.0, 0.0, false},
    };
    std::vector<Pipe> pipes = {
        {"P1", "SRC", "A", 2.067, 30.0, 120.0, 0.046, 0.0},
        {"P2", "A", "B", 1.500, 20.0, 120.0, 0.046, 0.0},
        {"P3", "B", "C", 1.049, 20.0, 120.0, 0.046, 0.0},
    };
    auto r = engine.solve_tree_network(nodes, pipes);
    expect_true(r.success, "tree solver converged (elevation case)");
    for (const auto& n : r.node_results) {
        if (n.node_id != "SRC") {
            expect_true(n.pressure_psi >= 6.99,
                        "sprinkler " + n.node_id + " at/above minimum (" +
                        std::to_string(n.pressure_psi) + " psi)");
        }
    }
}

// Grid (Hardy Cross) solver: continuity is preserved at every node.
void test_grid_continuity() {
    HydraulicEngine engine;
    std::vector<Node> nodes = {
        {"SRC", 0.0, 0.0, 0.0, 0.0, true},
        {"G1", 12.0, 5.6, 10.0, 0.0, false},
        {"G2", 12.0, 5.6, 10.0, 0.0, false},
        {"G4", 12.0, 5.6, 10.0, 0.0, false},
        {"G3", 12.0, 5.6, 10.0, 0.0, false},
    };
    std::vector<Pipe> pipes = {
        {"P_FEED", "SRC", "G1", 2.5, 40.0, 120.0, 0.046, 0.0},
        {"P12", "G1", "G2", 1.5, 20.0, 120.0, 0.046, 0.0},
        {"P24", "G2", "G4", 1.5, 20.0, 120.0, 0.046, 0.0},
        {"P43", "G4", "G3", 1.5, 20.0, 120.0, 0.046, 0.0},
        {"P31", "G3", "G1", 1.5, 20.0, 120.0, 0.046, 0.0},
    };

    auto r = engine.solve_grid_network_hardy_cross(nodes, pipes);
    expect_true(r.success && r.converged, "Hardy Cross converged");

    // No flow collapse (the old broken solver decayed all flows to ~0).
    double max_flow = 0.0;
    for (const auto& p : r.pipe_results) max_flow = std::max(max_flow, std::abs(p.flow_rate_gpm));
    expect_true(max_flow > 1.0, "grid flows did not collapse to zero (max " +
                std::to_string(max_flow) + " gpm)");

    // Nodal continuity: (inflow - outflow) - drawoff == 0 at each grid node.
    // Note the sign: a node's net inflow must EQUAL its drawoff, so we SUBTRACT the
    // drawoff and assert the residual is zero. (net[i] += drawoff here would invert
    // the check and wrongly fail a correct solution.)
    std::vector<double> net(nodes.size(), 0.0);
    for (const auto& p : r.pipe_results) {
        int si = -1, ei = -1;
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            if (nodes[i].id == pipe_start_id(p.pipe_id, pipes)) si = (int)i;
            if (nodes[i].id == pipe_end_id(p.pipe_id, pipes)) ei = (int)i;
        }
        if (si >= 0) net[si] -= p.flow_rate_gpm;   // outflow (signed flow start->end)
        if (ei >= 0) net[ei] += p.flow_rate_gpm;   // inflow
    }
    // Subtract each node's drawoff; the residual must be ~0 for a valid solution.
    for (const auto& n : r.node_results) {
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            if (nodes[i].id == n.node_id && !nodes[i].is_source) {
                net[i] -= n.total_demand_gpm;
            }
        }
    }
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        if (!nodes[i].is_source) {
            expect_near(net[i], 0.0, "grid continuity at " + nodes[i].id, 0.1);
        }
    }

    // All sprinklers at/above their 10 psi minimum.
    for (const auto& n : r.node_results) {
        if (n.node_id != "SRC") {
            expect_true(n.pressure_psi >= 9.9,
                        "grid sprinkler " + n.node_id + " at/above 10 psi (" +
                        std::to_string(n.pressure_psi) + ")");
        }
    }
}

// Non-convergence / empty input must report success=false, not silently succeed.
void test_error_paths() {
    HydraulicEngine engine;
    std::vector<Node> nodes = {{"SRC", 0, 0, 0, 0, true}};
    std::vector<Pipe> pipes;
    auto r = engine.solve_tree_network(nodes, pipes);
    expect_true(!r.success, "empty network reports success=false");

    std::vector<Node> n2 = {{"SRC", 0, 0, 0, 0, true}, {"N1", 10, 5.6, 7, 0, false}};
    std::vector<Pipe> p2 = {{"P1", "SRC", "N1", 2.067, 50, 120, 0.046, 0}};
    auto r2 = engine.solve_tree_network(n2, p2);
    expect_true(r2.success, "single-sprinkler tree converges");
    expect_true(r2.converged, "single-sprinkler tree reports converged");
}

} // namespace

int main() {
    std::cout << "--- Hydraulics Engine Tests (NFPA 13) ---\n";
    test_hazen_williams_psi();
    test_sprinkler_flow();
    test_tree_continuity();
    test_tree_all_above_minimum();
    test_grid_continuity();
    test_error_paths();
    if (failures) { std::cerr << failures << " hydraulics test(s) FAILED.\n"; return 1; }
    std::cout << "All hydraulics tests passed.\n";
    return 0;
}
