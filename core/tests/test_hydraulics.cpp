#include "fire_protection/hydraulics.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <iostream>
#include <string>
#include <vector>

using namespace fire_protection::hydraulics;

namespace {

int failures = 0;
void expect_near(double actual, double expected, const std::string& label, double tol = 0.01) {
    if (!std::isfinite(actual) || !std::isfinite(expected) || std::abs(actual - expected) > tol) {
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

// Darcy-Weisbach grid solving must use its nonlinear signed head-loss law, preserve
// reverse flows, and satisfy both nodal continuity and pipe energy balance.
void test_darcy_weisbach_grid_integrity() {
    HydraulicEngine engine;
    const std::vector<Node> nodes = {
        {"SRC", 0.0, 0.0, 0.0, 0.0, true},
        {"A", 12.0, 5.6, 10.0, 0.0, false},
        {"B", 14.0, 6.0, 12.0, 0.0, false},
        {"C", 7.0, 4.2, 10.0, 0.0, false},
    };
    const std::vector<Pipe> pipes = {
        {"P0", "SRC", "A", 2.5, 45.0, 120.0, 0.046, 0.0},
        {"P1", "A", "B", 1.5, 30.0, 120.0, 0.046, 0.0},
        {"P2", "B", "C", 1.5, 30.0, 120.0, 0.046, 0.0},
        // Deliberately points toward the source; a valid solution must report a
        // negative signed flow where the actual direction is A -> C.
        {"P3", "C", "A", 1.5, 30.0, 120.0, 0.046, 0.0},
    };

    const auto result = engine.solve_grid_network_hardy_cross(
        nodes, pipes, HeadLossFormula::DarcyWeisbach);
    expect_true(result.success && result.converged,
                "Darcy-Weisbach grid solver converges after checking residuals");
    expect_true(result.pipe_results.size() == pipes.size(),
                "Darcy-Weisbach grid emits every pipe result");
    expect_true(result.node_results.size() == nodes.size(),
                "Darcy-Weisbach grid emits every node result");

    std::vector<double> net_inflow(nodes.size(), 0.0);
    bool has_reverse_flow = false;
    for (const auto& pipe_result : result.pipe_results) {
        const auto pipe_it = std::find_if(pipes.begin(), pipes.end(), [&](const Pipe& pipe) {
            return pipe.id == pipe_result.pipe_id;
        });
        if (pipe_it == pipes.end()) {
            expect_true(false, "Darcy-Weisbach result pipe id exists in the input");
            continue;
        }
        has_reverse_flow = has_reverse_flow || pipe_result.flow_rate_gpm < -1e-6;

        const double expected_friction = HydraulicEngine::calculate_darcy_weisbach_loss_psi(
            pipe_result.flow_rate_gpm, pipe_it->design_length_feet(),
            pipe_it->roughness_mm, pipe_it->internal_diameter_inch);
        expect_near(pipe_result.friction_loss_psi, expected_friction,
                    "reported Darcy-Weisbach loss matches signed formula for " + pipe_it->id,
                    1e-8);

        const auto start_it = std::find_if(nodes.begin(), nodes.end(), [&](const Node& node) {
            return node.id == pipe_it->start_node_id;
        });
        const auto end_it = std::find_if(nodes.begin(), nodes.end(), [&](const Node& node) {
            return node.id == pipe_it->end_node_id;
        });
        const auto start_result = std::find_if(result.node_results.begin(), result.node_results.end(),
            [&](const NodeResult& node) { return node.node_id == pipe_it->start_node_id; });
        const auto end_result = std::find_if(result.node_results.begin(), result.node_results.end(),
            [&](const NodeResult& node) { return node.node_id == pipe_it->end_node_id; });
        if (start_it == nodes.end() || end_it == nodes.end() ||
            start_result == result.node_results.end() || end_result == result.node_results.end()) {
            expect_true(false, "Darcy-Weisbach pipe endpoints appear in solver results");
            continue;
        }

        const double elevation_loss = (end_it->elevation_feet - start_it->elevation_feet) *
                                      0.433527504;
        expect_near(start_result->pressure_psi - end_result->pressure_psi,
                    expected_friction + elevation_loss,
                    "Darcy-Weisbach energy balance for " + pipe_it->id, 1e-5);

        const auto start_index = static_cast<std::size_t>(std::distance(nodes.begin(), start_it));
        const auto end_index = static_cast<std::size_t>(std::distance(nodes.begin(), end_it));
        net_inflow[start_index] -= pipe_result.flow_rate_gpm;
        net_inflow[end_index] += pipe_result.flow_rate_gpm;
    }
    expect_true(has_reverse_flow, "Darcy-Weisbach grid preserves signed reverse flow");

    double total_demand = 0.0;
    for (const auto& node_result : result.node_results) {
        const auto node_it = std::find_if(nodes.begin(), nodes.end(), [&](const Node& node) {
            return node.id == node_result.node_id;
        });
        if (node_it == nodes.end() || node_it->is_source) continue;
        const auto index = static_cast<std::size_t>(std::distance(nodes.begin(), node_it));
        expect_near(net_inflow[index], node_result.total_demand_gpm,
                    "Darcy-Weisbach nodal continuity at " + node_it->id, 1e-6);
        expect_true(node_result.pressure_psi + 1e-6 >= node_it->minimum_pressure_psi,
                    "Darcy-Weisbach minimum pressure at " + node_it->id);
        total_demand += node_result.total_demand_gpm;
    }
    expect_near(result.total_system_flow_gpm, total_demand,
                "Darcy-Weisbach reported total flow equals nodal demand", 1e-8);
    const auto source_result = std::find_if(result.node_results.begin(), result.node_results.end(),
        [](const NodeResult& node) { return node.node_id == "SRC"; });
    expect_true(source_result != result.node_results.end(),
                "Darcy-Weisbach source node appears in solver results");
    if (source_result != result.node_results.end()) {
        expect_near(result.source_operating_pressure_psi, source_result->pressure_psi,
                    "Darcy-Weisbach source pressure matches source node pressure", 1e-8);
        expect_near(-net_inflow.front(), total_demand,
                    "Darcy-Weisbach source flow supplies total demand", 1e-6);
    }
}

// Invalid topology and geometry must fail closed rather than report a partial solve.
void test_network_validation() {
    HydraulicEngine engine;
    const std::vector<Node> nodes = {
        {"SRC", 0.0, 0.0, 0.0, 0.0, true},
        {"N1", 0.0, 5.6, 7.0, 0.0, false},
        {"N2", 0.0, 0.0, 0.0, 0.0, false},
    };
    const std::vector<Pipe> valid_tree = {
        {"P1", "SRC", "N1", 2.067, 50.0, 120.0, 0.046, 0.0},
        {"P2", "N1", "N2", 1.5, 30.0, 120.0, 0.046, 0.0},
    };
    const auto valid_result = engine.solve_tree_network(nodes, valid_tree);
    expect_true(valid_result.success, "valid tree network passes input validation");
    expect_true(valid_result.pipe_results.size() == valid_tree.size(),
                "tree results include all input pipes");
    if (valid_result.pipe_results.size() == valid_tree.size()) {
        for (std::size_t i = 0; i < valid_tree.size(); ++i) {
            expect_true(valid_result.pipe_results[i].pipe_id == valid_tree[i].id,
                        "tree pipe results retain input order");
        }
    }

    std::vector<Pipe> zero_diameter = valid_tree;
    zero_diameter[0].internal_diameter_inch = 0.0;
    const auto zero_diameter_result = engine.solve_tree_network(nodes, zero_diameter);
    expect_true(!zero_diameter_result.success && !zero_diameter_result.error_message.empty(),
                "tree solver rejects zero-diameter pipe");

    std::vector<Pipe> cyclic_tree = valid_tree;
    cyclic_tree.push_back({"P3", "SRC", "N2", 1.5, 30.0, 120.0, 0.046, 0.0});
    const auto cyclic_tree_result = engine.solve_tree_network(nodes, cyclic_tree);
    expect_true(!cyclic_tree_result.success,
                "tree solver rejects looped topology instead of ignoring a pipe");

    std::vector<Node> duplicate_nodes = nodes;
    duplicate_nodes[2].id = "N1";
    const auto duplicate_result = engine.solve_tree_network(duplicate_nodes, valid_tree);
    expect_true(!duplicate_result.success,
                "tree solver rejects duplicate node ids");

    const auto disconnected_grid = engine.solve_grid_network_hardy_cross(
        nodes, {valid_tree[0]}, HeadLossFormula::HazenWilliams);
    expect_true(!disconnected_grid.success,
                "grid solver rejects nodes disconnected from the source");

    std::vector<Pipe> zero_diameter_grid = {
        {"P1", "SRC", "N1", 0.0, 50.0, 120.0, 0.046, 0.0},
        {"P2", "N1", "N2", 1.5, 30.0, 120.0, 0.046, 0.0},
    };
    const auto invalid_grid = engine.solve_grid_network_hardy_cross(
        nodes, zero_diameter_grid, HeadLossFormula::HazenWilliams);
    expect_true(!invalid_grid.success,
                "grid solver rejects zero-diameter pipe");

    const auto invalid_formula = engine.solve_tree_network(
        nodes, valid_tree, static_cast<HeadLossFormula>(99));
    expect_true(!invalid_formula.success,
                "tree solver rejects unsupported head-loss formula");
    expect_true(std::isnan(HydraulicEngine::calculate_hazen_williams_loss_psi(
                    10.0, -1.0, 120.0, 2.0)),
                "Hazen-Williams helper rejects negative pipe length");
    expect_true(std::isnan(HydraulicEngine::calculate_sprinkler_flow_gpm(-1.0, 10.0)),
                "sprinkler helper rejects negative K-factor");
}

// A fixed outflow still has to meet its explicit minimum residual pressure.
void test_fixed_demand_pressure_requirement() {
    HydraulicEngine engine;
    const std::vector<Node> nodes = {
        {"SRC", 0.0, 0.0, 0.0, 0.0, true},
        {"OUTLET", 20.0, 2.0, 15.0, 3.0, false},
    };
    const std::vector<Pipe> pipes = {
        {"P1", "SRC", "OUTLET", 2.067, 40.0, 120.0, 0.046, 0.0},
    };
    const auto result = engine.solve_tree_network(nodes, pipes);
    expect_true(result.success && result.converged,
                "tree solve converges for combined sprinkler and fixed draw-off");
    const auto outlet = std::find_if(result.node_results.begin(), result.node_results.end(),
        [](const NodeResult& node) { return node.node_id == "OUTLET"; });
    expect_true(outlet != result.node_results.end(),
                "fixed-demand outlet appears in tree results");
    if (outlet != result.node_results.end()) {
        const double expected_flow = 2.0 * std::sqrt(15.0) + 3.0;
        expect_near(outlet->pressure_psi, 15.0,
                    "fixed-demand outlet meets its requested pressure", 1e-5);
        expect_near(outlet->total_demand_gpm, expected_flow,
                    "fixed and sprinkler demands are additive", 1e-5);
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
    test_darcy_weisbach_grid_integrity();
    test_network_validation();
    test_fixed_demand_pressure_requirement();
    test_error_paths();
    if (failures) { std::cerr << failures << " hydraulics test(s) FAILED.\n"; return 1; }
    std::cout << "All hydraulics tests passed.\n";
    return 0;
}
