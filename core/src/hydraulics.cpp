#include "fire_protection/hydraulics.hpp"
#include "fire_protection/units.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fire_protection {
namespace hydraulics {

namespace {

using units::FT_H2O_PER_PSI;
using units::HW_COEFF_US;
using units::HW_EXP_FLOW;
using units::HW_EXP_DIAM;
using units::PSI_PER_FT_H2O;
using units::GPM_TO_M3S;
using units::M_H2O_TO_PSI;
using units::G_SI;
using units::velocity_fps;

constexpr double kPi = 3.14159265358979323846;

// Signed friction head loss for the chosen flow direction and head-loss model.
double friction_loss_psi(HeadLossFormula formula, double flow_gpm, double length_ft,
                         const Pipe& pipe) {
    if (formula == HeadLossFormula::HazenWilliams) {
        return HydraulicEngine::calculate_hazen_williams_loss_psi(
            flow_gpm, length_ft, pipe.c_factor, pipe.internal_diameter_inch);
    }
    return HydraulicEngine::calculate_darcy_weisbach_loss_psi(
        flow_gpm, pipe.design_length_feet(), pipe.roughness_mm, pipe.internal_diameter_inch);
}

// Hazen-Williams resistance R such that hf_psi = R * |Q|^(n-1) * Q (n = 1.85).
double hw_resistance(double length_ft, double c_factor, double diameter_inch) {
    const double head_ft = HW_COEFF_US * length_ft /
                           (std::pow(c_factor, HW_EXP_FLOW) * std::pow(diameter_inch, HW_EXP_DIAM));
    return head_ft / FT_H2O_PER_PSI;
}

// Solve a dense M x M system with partial pivoting. A singular or non-finite
// Jacobian is a solver error; returning a zero vector here can look like convergence.
bool solve_linear(std::vector<std::vector<double>> A,
                  std::vector<double> b,
                  std::vector<double>& x) {
    const int M = static_cast<int>(A.size());
    if (b.size() != A.size()) return false;
    if (M == 0) { x.clear(); return true; }

    double matrix_scale = 0.0;
    for (const auto& row : A) {
        if (static_cast<int>(row.size()) != M) return false;
        for (const double value : row) {
            if (!std::isfinite(value)) return false;
            matrix_scale = std::max(matrix_scale, std::abs(value));
        }
    }
    if (!(matrix_scale > 0.0) || !std::isfinite(matrix_scale)) return false;
    const double pivot_tolerance = std::numeric_limits<double>::epsilon() *
                                   matrix_scale * static_cast<double>(M) * 16.0;

    for (int col = 0; col < M; ++col) {
        int pivot = col;
        for (int row = col + 1; row < M; ++row) {
            if (std::abs(A[row][col]) > std::abs(A[pivot][col])) pivot = row;
        }
        if (!(std::abs(A[pivot][col]) > pivot_tolerance)) return false;
        if (!std::isfinite(b[pivot])) return false;
        std::swap(A[col], A[pivot]);
        std::swap(b[col], b[pivot]);

        for (int row = col + 1; row < M; ++row) {
            const double factor = A[row][col] / A[col][col];
            if (!std::isfinite(factor)) return false;
            A[row][col] = 0.0;
            for (int k = col + 1; k < M; ++k) A[row][k] -= factor * A[col][k];
            b[row] -= factor * b[col];
        }
    }

    x.assign(M, 0.0);
    for (int row = M - 1; row >= 0; --row) {
        double rhs = b[row];
        for (int col = row + 1; col < M; ++col) rhs -= A[row][col] * x[col];
        if (!(std::abs(A[row][row]) > pivot_tolerance)) return false;
        x[row] = rhs / A[row][row];
        if (!std::isfinite(x[row])) return false;
    }
    return true;
}

bool validate_network(const std::vector<Node>& nodes,
                     const std::vector<Pipe>& pipes,
                     HeadLossFormula formula,
                     bool require_tree,
                     int& source_index,
                     std::unordered_map<std::string, int>& node_index,
                     std::string& error) {
    if (nodes.empty() || pipes.empty()) {
        error = "Network must contain at least one node and one pipe.";
        return false;
    }
    if (formula != HeadLossFormula::HazenWilliams &&
        formula != HeadLossFormula::DarcyWeisbach) {
        error = "Unsupported hydraulic head-loss formula.";
        return false;
    }
    if (require_tree && pipes.size() != nodes.size() - 1) {
        error = "A tree network must contain exactly node_count - 1 pipes.";
        return false;
    }

    node_index.clear();
    node_index.reserve(nodes.size() * 2);
    source_index = -1;
    bool has_demand = false;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        const Node& node = nodes[i];
        if (node.id.empty()) {
            error = "Every node needs a non-empty id.";
            return false;
        }
        if (!node_index.emplace(node.id, static_cast<int>(i)).second) {
            error = "Duplicate node id: " + node.id;
            return false;
        }
        if (!std::isfinite(node.elevation_feet) ||
            !std::isfinite(node.k_factor) ||
            !std::isfinite(node.minimum_pressure_psi) ||
            !std::isfinite(node.fixed_demand_gpm) ||
            !std::isfinite(node.source_static_pressure_psi) ||
            !std::isfinite(node.source_residual_pressure_psi) ||
            !std::isfinite(node.source_residual_flow_gpm)) {
            error = "Node '" + node.id + "' contains a non-finite value.";
            return false;
        }
        if (node.k_factor < 0.0 || node.minimum_pressure_psi < 0.0 ||
            node.fixed_demand_gpm < 0.0 || node.source_static_pressure_psi < 0.0 ||
            node.source_residual_pressure_psi < 0.0 || node.source_residual_flow_gpm < 0.0) {
            error = "Node '" + node.id + "' contains a negative demand or pressure.";
            return false;
        }
        if (node.is_source) {
            if (source_index >= 0) {
                error = "Exactly one source node is allowed.";
                return false;
            }
            if (node.k_factor > 0.0 || node.fixed_demand_gpm > 0.0) {
                error = "The source node cannot also be a demand point.";
                return false;
            }
            source_index = static_cast<int>(i);
        }
        has_demand = has_demand || node.k_factor > 0.0 || node.fixed_demand_gpm > 0.0;
    }
    if (source_index < 0) {
        error = "No source node defined for network.";
        return false;
    }
    if (!has_demand) {
        error = "Network has no demand points.";
        return false;
    }

    std::unordered_set<std::string> pipe_ids;
    pipe_ids.reserve(pipes.size() * 2);
    for (const Pipe& pipe : pipes) {
        if (pipe.id.empty()) {
            error = "Every pipe needs a non-empty id.";
            return false;
        }
        if (!pipe_ids.insert(pipe.id).second) {
            error = "Duplicate pipe id: " + pipe.id;
            return false;
        }
        if (pipe.start_node_id.empty() || pipe.end_node_id.empty() ||
            node_index.find(pipe.start_node_id) == node_index.end() ||
            node_index.find(pipe.end_node_id) == node_index.end()) {
            error = "Pipe '" + pipe.id + "' references an unknown or empty node id.";
            return false;
        }
        if (pipe.start_node_id == pipe.end_node_id) {
            error = "Pipe '" + pipe.id + "' cannot connect a node to itself.";
            return false;
        }
        if (!std::isfinite(pipe.internal_diameter_inch) ||
            !std::isfinite(pipe.length_feet) ||
            !std::isfinite(pipe.fitting_equivalent_length_feet) ||
            !std::isfinite(pipe.c_factor) ||
            !std::isfinite(pipe.roughness_mm)) {
            error = "Pipe '" + pipe.id + "' contains a non-finite value.";
            return false;
        }
        const double design_length_feet = pipe.design_length_feet();
        if (pipe.internal_diameter_inch <= 0.0 || pipe.length_feet < 0.0 ||
            pipe.fitting_equivalent_length_feet < 0.0 ||
            !(design_length_feet > 0.0) || !std::isfinite(design_length_feet) ||
            pipe.roughness_mm < 0.0) {
            error = "Pipe '" + pipe.id + "' must have positive diameter/design length and non-negative fitting length/roughness.";
            return false;
        }
        if (formula == HeadLossFormula::HazenWilliams && !(pipe.c_factor > 0.0)) {
            error = "Pipe '" + pipe.id + "' must have a positive Hazen-Williams C-factor.";
            return false;
        }
    }
    return true;
}

// Positive derivative dh_f/dQ for the selected signed head-loss relation.
double head_loss_derivative(HeadLossFormula formula, double flow_gpm, const Pipe& pipe) {
    if (formula == HeadLossFormula::HazenWilliams) {
        const double resistance = hw_resistance(pipe.design_length_feet(), pipe.c_factor,
                                                pipe.internal_diameter_inch);
        return units::HW_EXP_FLOW * resistance *
               std::pow(std::max(std::abs(flow_gpm), 1e-12), units::HW_EXP_FLOW - 1.0);
    }

    // Darcy-Weisbach includes a flow-dependent friction factor. Differentiate the
    // actual implementation numerically so the grid solver uses the same law as
    // result reporting (including Reynolds-number and roughness effects).
    const double step = std::max(1e-6, std::abs(flow_gpm) * 1e-5);
    const double high = HydraulicEngine::calculate_darcy_weisbach_loss_psi(
        flow_gpm + step, pipe.design_length_feet(), pipe.roughness_mm,
        pipe.internal_diameter_inch);
    const double low = HydraulicEngine::calculate_darcy_weisbach_loss_psi(
        flow_gpm - step, pipe.design_length_feet(), pipe.roughness_mm,
        pipe.internal_diameter_inch);
    return (high - low) / (2.0 * step);
}

} // namespace

double HydraulicEngine::calculate_hazen_williams_loss_psi(double flow_gpm, double length_ft,
                                                          double c_factor, double diameter_inch) {
    if (!std::isfinite(flow_gpm) || !std::isfinite(length_ft) ||
        !std::isfinite(c_factor) || !std::isfinite(diameter_inch) ||
        length_ft < 0.0 || c_factor <= 0.0 || diameter_inch <= 0.0) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    const double abs_flow = std::abs(flow_gpm);
    if (length_ft == 0.0 || abs_flow < 1e-12) return 0.0;

    // Classic US-customary form yields HEAD LOSS IN FEET of water:
    //   h_f[ft] = 4.52 * L * Q^1.85 / (C^1.85 * d^4.87); psi = h_f / (ft H2O per psi).
    const double head_ft = HW_COEFF_US * length_ft * std::pow(abs_flow, HW_EXP_FLOW) /
                           (std::pow(c_factor, HW_EXP_FLOW) * std::pow(diameter_inch, HW_EXP_DIAM));
    const double loss_psi = head_ft / FT_H2O_PER_PSI;
    if (!std::isfinite(loss_psi)) return std::numeric_limits<double>::quiet_NaN();
    return (flow_gpm >= 0.0) ? loss_psi : -loss_psi;
}

double HydraulicEngine::calculate_darcy_weisbach_loss_psi(double flow_gpm, double length_ft,
                                                          double roughness_mm, double diameter_inch,
                                                          double fluid_temp_c) {
    if (!std::isfinite(flow_gpm) || !std::isfinite(length_ft) ||
        !std::isfinite(roughness_mm) || !std::isfinite(diameter_inch) ||
        !std::isfinite(fluid_temp_c) || length_ft < 0.0 || roughness_mm < 0.0 ||
        diameter_inch <= 0.0 || fluid_temp_c <= -273.15) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    const double abs_flow = std::abs(flow_gpm);
    if (length_ft == 0.0 || abs_flow < 1e-12) return 0.0;

    const double Q_m3s    = abs_flow * GPM_TO_M3S;
    const double d_m      = diameter_inch * 0.0254;
    const double L_m      = length_ft * 0.3048;
    const double eps_m    = roughness_mm * 0.001;
    const double area     = kPi * d_m * d_m / 4.0;
    const double velocity = Q_m3s / area;

    // Kinematic viscosity of water [m^2/s]: 1.004e-6 at 20 C, approximated by
    // the documented exponential temperature model used in this calculation core.
    const double nu = 1.004e-6 * std::exp(-0.02 * (fluid_temp_c - 20.0));
    const double Re = velocity * d_m / nu;
    if (!(nu > 0.0) || !std::isfinite(Re) || !(Re > 0.0)) {
        return std::numeric_limits<double>::quiet_NaN();
    }

    double f;
    if (Re < 2300.0) {
        f = 64.0 / Re;   // Laminar (Hagen-Poiseuille).
    } else {
        // Swamee-Jain explicit approximation of the Colebrook-White equation.
        const double log_argument = (eps_m / (3.7 * d_m)) +
                                    (5.74 / std::pow(Re, 0.9));
        if (!(log_argument > 0.0) || !std::isfinite(log_argument)) {
            return std::numeric_limits<double>::quiet_NaN();
        }
        f = 0.25 / std::pow(std::log10(log_argument), 2.0);
    }
    const double h_f_m = f * (L_m / d_m) * (velocity * velocity / (2.0 * G_SI));
    const double loss_psi = h_f_m * M_H2O_TO_PSI;
    if (!std::isfinite(loss_psi)) return std::numeric_limits<double>::quiet_NaN();
    return (flow_gpm >= 0.0) ? loss_psi : -loss_psi;
}

double HydraulicEngine::calculate_sprinkler_flow_gpm(double k_factor, double pressure_psi) {
    if (!std::isfinite(k_factor) || !std::isfinite(pressure_psi) || k_factor < 0.0) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    // A sprinkler has no outflow at zero or sub-atmospheric gauge pressure;
    // this is a valid intermediate state while a fixed-supply solve iterates.
    if (k_factor == 0.0 || pressure_psi <= 0.0) return 0.0;
    return k_factor * std::sqrt(pressure_psi);
}

// ---------------------------------------------------------------------------
// Tree network solver.
//   Mass balance : each pipe carries the discharge of the subtree below it.
//   Energy bal.  : pressure propagated from the source outward.
//   Operating pt : fixed-point iteration on the required source pressure so that
//                  every sprinkler stays at or above its minimum pressure.
// ---------------------------------------------------------------------------
CalculationResult HydraulicEngine::solve_tree_network(
    const std::vector<Node>& nodes,
    const std::vector<Pipe>& pipes,
    HeadLossFormula formula) {
    CalculationResult result;

    const int N = static_cast<int>(nodes.size());
    const int E = static_cast<int>(pipes.size());
    int root = -1;
    std::unordered_map<std::string, int> node_index;
    if (!validate_network(nodes, pipes, formula, true, root, node_index,
                          result.error_message)) {
        return result;
    }

    std::vector<std::vector<std::pair<int,int>>> adj(N);
    for (int e = 0; e < E; ++e) {
        const auto it_s = node_index.find(pipes[e].start_node_id);
        const auto it_e = node_index.find(pipes[e].end_node_id);
        if (it_s == node_index.end() || it_e == node_index.end()) {
            result.error_message = "Pipe references an unknown node id: " + pipes[e].id;
            return result;
        }
        adj[it_s->second].push_back({it_e->second, e});
        adj[it_e->second].push_back({it_s->second, e});
    }

    std::vector<int> parent(N, -1), parent_pipe(N, -1), bfs_order;
    std::vector<char> visited(N, 0);
    std::queue<int> q;
    q.push(root); visited[root] = 1; bfs_order.push_back(root);
    while (!q.empty()) {
        const int u = q.front(); q.pop();
        for (const auto& [v, e] : adj[u]) {
            if (!visited[v]) {
                visited[v] = 1; parent[v] = u; parent_pipe[v] = e;
                bfs_order.push_back(v); q.push(v);
            }
        }
    }
    for (int i = 0; i < N; ++i) {
        if (!visited[i]) {
            result.error_message = "Node is not connected to the source: " + nodes[i].id;
            return result;
        }
    }
    std::vector<int> post_order(bfs_order.rbegin(), bfs_order.rend());

    const double min_psi = kMinSprinklerPressurePsi;
    std::vector<double> p(N, 0.0);
    for (int i = 0; i < N; ++i) {
        if (nodes[i].k_factor > 0.0 || nodes[i].fixed_demand_gpm > 0.0) {
            const double required_pressure = nodes[i].k_factor > 0.0
                ? std::max(nodes[i].minimum_pressure_psi, min_psi)
                : nodes[i].minimum_pressure_psi;
            p[i] = required_pressure;
        }
    }

    auto compute_demand = [&](std::vector<double>& demand) {
        for (int i = 0; i < N; ++i) {
            const Node& nd = nodes[i];
            const double sprinkler_demand = nd.k_factor > 0.0
                ? calculate_sprinkler_flow_gpm(nd.k_factor, p[i])
                : 0.0;
            demand[i] = sprinkler_demand + nd.fixed_demand_gpm;
        }
    };

    constexpr int    kMaxIter = 500;
    constexpr double kPTol    = 1e-6;
    std::vector<double> demand(N), subtree(N), path_loss(N), p_new(N);
    double source_p = 0.0;
    bool converged = false;

    for (int iter = 1; iter <= kMaxIter; ++iter) {
        result.iterations_count = iter;
        compute_demand(demand);
        for (int i = 0; i < N; ++i) {
            if (!std::isfinite(demand[i]) || demand[i] < 0.0) {
                result.error_message = "Node '" + nodes[i].id + "' produced a non-finite demand.";
                return result;
            }
            subtree[i] = demand[i];
        }
        for (const int u : post_order) {
            for (const auto& [v, e] : adj[u]) {
                if (v != parent[u] && parent[v] == u) subtree[u] += subtree[v];
            }
            if (!std::isfinite(subtree[u])) {
                result.error_message = "Node '" + nodes[u].id + "' produced a non-finite subtree flow.";
                return result;
            }
        }
        for (const int u : bfs_order) {
            if (parent[u] < 0) { path_loss[u] = 0.0; continue; }
            const Pipe& pipe = pipes[parent_pipe[u]];
            const double fric = friction_loss_psi(formula, subtree[u], pipe.design_length_feet(), pipe);
            const double elev = (nodes[u].elevation_feet - nodes[parent[u]].elevation_feet) * PSI_PER_FT_H2O;
            path_loss[u] = path_loss[parent[u]] + fric + elev;
            if (!std::isfinite(fric) || !std::isfinite(elev) || !std::isfinite(path_loss[u])) {
                result.error_message = "Pipe '" + pipe.id + "' produced a non-finite head loss.";
                return result;
            }
        }
        double required_src = 0.0;
        for (int i = 0; i < N; ++i) {
            if (nodes[i].k_factor > 0.0 || nodes[i].fixed_demand_gpm > 0.0) {
                required_src = std::max(required_src, p[i] + path_loss[i]);
            }
        }
        source_p = std::max(required_src, 0.0);
        if (!std::isfinite(source_p)) {
            result.error_message = "Tree solver produced a non-finite source pressure.";
            return result;
        }
        for (const int u : bfs_order) {
            if (parent[u] < 0) { p_new[u] = source_p; continue; }
            const Pipe& pipe = pipes[parent_pipe[u]];
            const double fric = friction_loss_psi(formula, subtree[u], pipe.design_length_feet(), pipe);
            const double elev = (nodes[u].elevation_feet - nodes[parent[u]].elevation_feet) * PSI_PER_FT_H2O;
            p_new[u] = p_new[parent[u]] - (fric + elev);
            if (!std::isfinite(p_new[u])) {
                result.error_message = "Node '" + nodes[u].id + "' produced a non-finite pressure.";
                return result;
            }
        }
        double max_dp = 0.0;
        for (int i = 0; i < N; ++i) {
            max_dp = std::max(max_dp, std::abs(p_new[i] - p[i]));
        }
        if (!std::isfinite(max_dp)) {
            result.error_message = "Tree solver produced a non-finite pressure correction.";
            return result;
        }
        p = p_new;
        if (max_dp < kPTol) { converged = true; break; }
    }

    compute_demand(demand);
    for (int i = 0; i < N; ++i) subtree[i] = demand[i];
    for (const int u : post_order) {
        for (const auto& [v, e] : adj[u]) {
            if (v != parent[u] && parent[v] == u) subtree[u] += subtree[v];
        }
    }

    // Store by input pipe index. This keeps the public result order stable and,
    // together with input_index in the JSON adapter, makes correspondence explicit.
    std::vector<PipeResult> pipe_results(E);
    for (const int u : bfs_order) {
        if (parent[u] < 0) continue;
        const int e = parent_pipe[u];
        const Pipe& pipe = pipes[e];
        const double flow = subtree[u];
        const double fric = friction_loss_psi(formula, flow, pipe.design_length_feet(), pipe);
        const double elev = (nodes[u].elevation_feet - nodes[parent[u]].elevation_feet) * PSI_PER_FT_H2O;
        PipeResult pr;
        pr.pipe_id = pipe.id;
        pr.flow_rate_gpm = flow;
        pr.velocity_fps = velocity_fps(flow, pipe.internal_diameter_inch);
        pr.friction_loss_psi = fric;
        pr.elevation_loss_psi = elev;
        pr.total_head_loss_psi = fric + elev;
        pipe_results[e] = std::move(pr);
    }
    result.pipe_results = std::move(pipe_results);

    double total_flow = 0.0;
    result.node_results.reserve(N);
    for (int i = 0; i < N; ++i) {
        NodeResult nr;
        nr.node_id = nodes[i].id;
        nr.pressure_psi = p[i];
        nr.total_demand_gpm = demand[i];
        result.node_results.push_back(nr);
        if (!nodes[i].is_source) total_flow += demand[i];
        if (nodes[i].is_source) result.source_operating_pressure_psi = source_p;
    }

    result.total_system_flow_gpm = total_flow;
    result.total_system_demand_pressure_psi = source_p;
    result.converged = converged;
    result.success = converged;
    if (!converged) {
        result.error_message = "Tree solver did not converge within the iteration limit.";
    }
    return result;
}

// ---------------------------------------------------------------------------
// Looped / grid network solver - Global Gradient Algorithm (Todini / EPANET).
//
// The previous "Hardy Cross" implementation built loop walks that were not
// closed cycles, so its corrections violated nodal continuity. GGA enforces
// nodal mass balance DIRECTLY and is the modern industry method.
//
//   Unknowns : nodal pressures p (source node pressure fixed).
//   Pipe e   : hf_psi = R_e * |Q|^(n-1) * Q   (n = 1.85 for Hazen-Williams)
//              Linearized at Q0:  Q = t*(p_i - p_j) + c
//                t = 1/(n R_e |Q0|^(n-1)),  c = Q0 - t*hf(Q0)
//   Newton   : continuity residual F_k = (sum Q_in - sum Q_out) - D_k = 0
//   Solved each iteration for the nodal-pressure correction.
//   Draw-offs D_k are the FIXED design demands at each sprinkler's minimum
//   pressure (D = K*sqrt(P_min)); the critical node is then anchored at that
//   minimum so every sprinkler meets its required pressure.
// ---------------------------------------------------------------------------
CalculationResult HydraulicEngine::solve_grid_network_hardy_cross(
    const std::vector<Node>& nodes,
    const std::vector<Pipe>& pipes,
    HeadLossFormula formula,
    int max_iterations,
    double tolerance_gpm) {
    CalculationResult result;

    if (max_iterations <= 0 || !std::isfinite(tolerance_gpm) || tolerance_gpm <= 0.0) {
        result.error_message = "Grid solver iteration limit and flow tolerance must be positive.";
        return result;
    }

    const int N = static_cast<int>(nodes.size());
    const int E = static_cast<int>(pipes.size());
    int src = -1;
    std::unordered_map<std::string, int> node_index;
    if (!validate_network(nodes, pipes, formula, false, src, node_index,
                          result.error_message)) {
        return result;
    }

    std::vector<int> eu(E), ev(E);
    std::vector<std::vector<int>> adj(N);
    for (int e = 0; e < E; ++e) {
        eu[e] = node_index.at(pipes[e].start_node_id);
        ev[e] = node_index.at(pipes[e].end_node_id);
        adj[eu[e]].push_back(ev[e]);
        adj[ev[e]].push_back(eu[e]);
    }

    // A GGA pressure solve is only defined for one connected component anchored
    // at one fixed-head source. Reject disconnected islands instead of returning
    // a singular or partially balanced solution.
    std::vector<char> visited(N, 0);
    std::queue<int> pending;
    pending.push(src);
    visited[src] = 1;
    while (!pending.empty()) {
        const int u = pending.front();
        pending.pop();
        for (const int v : adj[u]) {
            if (!visited[v]) {
                visited[v] = 1;
                pending.push(v);
            }
        }
    }
    for (int i = 0; i < N; ++i) {
        if (!visited[i]) {
            result.error_message = "Node is not connected to the source: " + nodes[i].id;
            return result;
        }
    }

    std::vector<int> unknown;
    unknown.reserve(static_cast<std::size_t>(N - 1));
    std::vector<int> position(N, -1);
    for (int i = 0; i < N; ++i) {
        if (i == src) continue;
        position[i] = static_cast<int>(unknown.size());
        unknown.push_back(i);
    }
    const int M = static_cast<int>(unknown.size());
    if (M == 0) {
        result.error_message = "Grid network has no non-source demand nodes.";
        return result;
    }

    // Design draw-offs are held at each sprinkler's minimum design pressure;
    // fixed demands are additive when a node represents both load types.
    std::vector<double> demand(N, 0.0);
    std::vector<double> elevation_head(N, 0.0);
    std::vector<double> hydraulic_head(N, 0.0);
    for (int i = 0; i < N; ++i) {
        const Node& node = nodes[i];
        elevation_head[i] = node.elevation_feet * PSI_PER_FT_H2O;
        const double design_pressure = node.k_factor > 0.0
            ? std::max(node.minimum_pressure_psi, kMinSprinklerPressurePsi)
            : node.minimum_pressure_psi;
        demand[i] = node.fixed_demand_gpm +
            (node.k_factor > 0.0
                ? calculate_sprinkler_flow_gpm(node.k_factor, design_pressure)
                : 0.0);
        if (node.is_source) demand[i] = 0.0;
        if (!std::isfinite(elevation_head[i]) || !std::isfinite(demand[i])) {
            result.error_message = "Network produces a non-finite elevation head or demand.";
            return result;
        }
    }
    hydraulic_head[src] = 0.0; // arbitrary datum; the critical pressure is anchored below

    // Initial signed pipe-flow estimate. GGA corrects flow directions from the
    // pressure solution; the small nonzero seed keeps the derivative defined.
    std::vector<double> flow(E, 0.5);
    bool converged = false;
    constexpr double kHeadResidualTolerancePsi = 1e-6;
    constexpr double kPressureCorrectionTolerancePsi = 1e-6;

    for (int iteration = 1; iteration <= max_iterations; ++iteration) {
        result.iterations_count = iteration;
        std::vector<double> conductance(E, 0.0);
        std::vector<double> intercept(E, 0.0);
        std::vector<double> linearized_flow(E, 0.0);

        bool valid_linearization = true;
        for (int e = 0; e < E; ++e) {
            const Pipe& pipe = pipes[e];
            const double head_loss = friction_loss_psi(
                formula, flow[e], pipe.design_length_feet(), pipe);
            const double derivative = head_loss_derivative(formula, flow[e], pipe);
            if (!std::isfinite(head_loss) || !std::isfinite(derivative) || !(derivative > 0.0)) {
                result.error_message = "Could not linearize pipe '" + pipe.id +
                                       "' at the current flow.";
                valid_linearization = false;
                break;
            }
            conductance[e] = 1.0 / derivative;
            intercept[e] = flow[e] - conductance[e] * head_loss;
            linearized_flow[e] = conductance[e] *
                (hydraulic_head[eu[e]] - hydraulic_head[ev[e]]) + intercept[e];
            if (!std::isfinite(conductance[e]) || !std::isfinite(linearized_flow[e])) {
                result.error_message = "Pipe '" + pipe.id + "' produced a non-finite flow estimate.";
                valid_linearization = false;
                break;
            }
        }
        if (!valid_linearization) return result;

        std::vector<double> residual(M, 0.0);
        for (int node = 0; node < N; ++node) {
            const int row = position[node];
            if (row < 0) continue;
            double net_inflow = 0.0;
            for (int e = 0; e < E; ++e) {
                if (ev[e] == node) net_inflow += linearized_flow[e];
                if (eu[e] == node) net_inflow -= linearized_flow[e];
            }
            residual[row] = net_inflow - demand[node];
        }

        std::vector<std::vector<double>> jacobian(M, std::vector<double>(M, 0.0));
        for (int e = 0; e < E; ++e) {
            const int i = eu[e];
            const int j = ev[e];
            const double t = conductance[e];
            const int row_j = position[j];
            const int row_i = position[i];
            if (row_j >= 0) {
                if (row_i >= 0) jacobian[row_j][row_i] += t;
                jacobian[row_j][row_j] -= t;
            }
            if (row_i >= 0) {
                jacobian[row_i][row_i] -= t;
                if (row_j >= 0) jacobian[row_i][row_j] += t;
            }
        }

        std::vector<double> head_correction;
        if (!solve_linear(std::move(jacobian), std::move(residual), head_correction)) {
            result.error_message = "Grid solver Jacobian is singular or non-finite.";
            return result;
        }
        double max_pressure_correction = 0.0;
        for (int k = 0; k < M; ++k) {
            hydraulic_head[unknown[k]] -= head_correction[k];
            max_pressure_correction = std::max(max_pressure_correction,
                                               std::abs(head_correction[k]));
        }

        double max_flow_change = 0.0;
        std::vector<double> net_flow(N, 0.0);
        for (int e = 0; e < E; ++e) {
            const double next_flow = conductance[e] *
                (hydraulic_head[eu[e]] - hydraulic_head[ev[e]]) + intercept[e];
            if (!std::isfinite(next_flow)) {
                result.error_message = "Grid solver produced a non-finite pipe flow.";
                return result;
            }
            max_flow_change = std::max(max_flow_change, std::abs(next_flow - flow[e]));
            flow[e] = next_flow;
            net_flow[eu[e]] -= next_flow;
            net_flow[ev[e]] += next_flow;
        }

        double max_continuity_residual = 0.0;
        for (const int node : unknown) {
            max_continuity_residual = std::max(
                max_continuity_residual, std::abs(net_flow[node] - demand[node]));
        }
        double max_energy_residual = 0.0;
        for (int e = 0; e < E; ++e) {
            const Pipe& pipe = pipes[e];
            const double actual_loss = friction_loss_psi(
                formula, flow[e], pipe.design_length_feet(), pipe);
            if (!std::isfinite(actual_loss)) {
                result.error_message = "Pipe '" + pipe.id + "' produced a non-finite head loss.";
                return result;
            }
            const double energy_residual =
                hydraulic_head[eu[e]] - hydraulic_head[ev[e]] - actual_loss;
            max_energy_residual = std::max(max_energy_residual, std::abs(energy_residual));
        }

        if (max_continuity_residual <= tolerance_gpm &&
            max_energy_residual <= kHeadResidualTolerancePsi &&
            max_flow_change <= tolerance_gpm &&
            max_pressure_correction <= kPressureCorrectionTolerancePsi) {
            converged = true;
            break;
        }
    }

    if (!converged) {
        result.error_message = "Grid solver did not satisfy continuity and energy tolerances within the iteration limit.";
        return result;
    }

    // The network solution above uses a zero hydraulic-head datum at the source.
    // Shift all heads equally to satisfy every demand point's own minimum pressure.
    double pressure_shift = 0.0;
    for (int i = 0; i < N; ++i) {
        const Node& node = nodes[i];
        if (node.k_factor <= 0.0 && node.fixed_demand_gpm <= 0.0) continue;
        const double minimum_pressure = node.k_factor > 0.0
            ? std::max(node.minimum_pressure_psi, kMinSprinklerPressurePsi)
            : node.minimum_pressure_psi;
        const double pressure_at_zero_datum = hydraulic_head[i] - elevation_head[i];
        pressure_shift = std::max(pressure_shift,
                                  minimum_pressure - pressure_at_zero_datum);
    }
    pressure_shift = std::max(pressure_shift, 0.0);

    result.pipe_results.reserve(E);
    for (int e = 0; e < E; ++e) {
        const Pipe& pipe = pipes[e];
        const double fric = friction_loss_psi(
            formula, flow[e], pipe.design_length_feet(), pipe);
        const double elev = (nodes[ev[e]].elevation_feet - nodes[eu[e]].elevation_feet) *
                            PSI_PER_FT_H2O;
        PipeResult pipe_result;
        pipe_result.pipe_id = pipe.id;
        pipe_result.flow_rate_gpm = flow[e];
        pipe_result.velocity_fps = velocity_fps(std::abs(flow[e]), pipe.internal_diameter_inch);
        pipe_result.friction_loss_psi = fric;
        pipe_result.elevation_loss_psi = elev;
        pipe_result.total_head_loss_psi = fric + elev;
        result.pipe_results.push_back(std::move(pipe_result));
    }

    result.node_results.reserve(N);
    double total_flow = 0.0;
    for (int i = 0; i < N; ++i) {
        NodeResult node_result;
        node_result.node_id = nodes[i].id;
        node_result.pressure_psi = hydraulic_head[i] - elevation_head[i] + pressure_shift;
        node_result.total_demand_gpm = demand[i];
        result.node_results.push_back(std::move(node_result));
        if (!nodes[i].is_source) total_flow += demand[i];
        if (nodes[i].is_source) {
            result.source_operating_pressure_psi = hydraulic_head[i] - elevation_head[i] + pressure_shift;
        }
    }

    result.total_system_flow_gpm = total_flow;
    result.total_system_demand_pressure_psi = result.source_operating_pressure_psi;
    result.converged = true;
    result.success = true;
    return result;
}
} // namespace hydraulics
} // namespace fire_protection
