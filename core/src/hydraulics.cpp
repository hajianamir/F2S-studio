#include "fire_protection/hydraulics.hpp"
#include "fire_protection/units.hpp"

#include <algorithm>
#include <cmath>
#include <queue>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fire_protection {
namespace hydraulics {

namespace {

using units::FT_H2O_PER_PSI;
using units::HW_COEFF_US;
using units::HW_EXP_FLOW;
using units::HW_EXP_DIAM;
using units::HW_CROSS_N;
using units::PSI_PER_FT_H2O;
using units::GPM_TO_M3S;
using units::M_H2O_TO_PSI;
using units::G_SI;
using units::velocity_fps;

constexpr double kPi = 3.14159265358979323846;

// Non-negative friction loss magnitude for the chosen head-loss model.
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

// Solve a dense M x M linear system by Gaussian elimination with partial pivoting.
std::vector<double> solve_linear(std::vector<std::vector<double>> A, std::vector<double> b) {
    const int M = static_cast<int>(A.size());
    for (int col = 0; col < M; ++col) {
        int piv = col;
        for (int row = col + 1; row < M; ++row)
            if (std::abs(A[row][col]) > std::abs(A[piv][col])) piv = row;
        std::swap(A[col], A[piv]);
        std::swap(b[col], b[piv]);
        if (std::abs(A[col][col]) < 1e-14) continue;
        for (int row = 0; row < M; ++row) {
            if (row == col) continue;
            const double factor = A[row][col] / A[col][col];
            for (int k = col; k < M; ++k) A[row][k] -= factor * A[col][k];
            b[row] -= factor * b[col];
        }
    }
    std::vector<double> x(M, 0.0);
    for (int i = 0; i < M; ++i)
        if (std::abs(A[i][i]) > 1e-14) x[i] = b[i] / A[i][i];
    return x;
}

} // namespace

double HydraulicEngine::calculate_hazen_williams_loss_psi(double flow_gpm, double length_ft,
                                                          double c_factor, double diameter_inch) {
    if (length_ft <= 0.0 || c_factor <= 0.0 || diameter_inch <= 0.0) return 0.0;
    const double abs_flow = std::abs(flow_gpm);
    if (abs_flow < 1e-9) return 0.0;

    // Classic US-customary form yields HEAD LOSS IN FEET of water:
    //   h_f[ft] = 4.52 * L * Q^1.85 / (C^1.85 * d^4.87); psi = h_f / (ft H2O per psi).
    const double head_ft = HW_COEFF_US * length_ft * std::pow(abs_flow, HW_EXP_FLOW) /
                           (std::pow(c_factor, HW_EXP_FLOW) * std::pow(diameter_inch, HW_EXP_DIAM));
    const double loss_psi = head_ft / FT_H2O_PER_PSI;
    return (flow_gpm >= 0.0) ? loss_psi : -loss_psi;
}

double HydraulicEngine::calculate_darcy_weisbach_loss_psi(double flow_gpm, double length_ft,
                                                          double roughness_mm, double diameter_inch,
                                                          double fluid_temp_c) {
    if (length_ft <= 0.0 || diameter_inch <= 0.0) return 0.0;
    const double abs_flow = std::abs(flow_gpm);
    if (abs_flow < 1e-9) return 0.0;

    const double Q_m3s    = abs_flow * GPM_TO_M3S;
    const double d_m      = diameter_inch * 0.0254;
    const double L_m      = length_ft * 0.3048;
    const double eps_m    = roughness_mm * 0.001;
    const double area     = kPi * d_m * d_m / 4.0;
    const double velocity = Q_m3s / area;

    // Kinematic viscosity of water [m^2/s]: 1.004e-6 at 20 C, ~2 %/C adjustment.
    const double nu = 1.004e-6 * std::exp(-0.02 * (fluid_temp_c - 20.0));
    const double Re = velocity * d_m / nu;

    double f;
    if (Re < 2300.0) {
        f = 64.0 / Re;   // Laminar (Hagen-Poiseuille).
    } else {
        // Swamee-Jain explicit approximation of the Colebrook-White equation.
        f = 0.25 / std::pow(std::log10((eps_m / (3.7 * d_m)) + (5.74 / std::pow(Re, 0.9))), 2.0);
    }
    const double h_f_m = f * (L_m / d_m) * (velocity * velocity / (2.0 * G_SI));
    const double loss_psi = h_f_m * M_H2O_TO_PSI;
    return (flow_gpm >= 0.0) ? loss_psi : -loss_psi;
}

double HydraulicEngine::calculate_sprinkler_flow_gpm(double k_factor, double pressure_psi) {
    if (k_factor <= 0.0 || pressure_psi <= 0.0) return 0.0;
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

    if (nodes.empty() || pipes.empty()) {
        result.error_message = "Network is empty.";
        return result;
    }

    const int N = static_cast<int>(nodes.size());
    const int E = static_cast<int>(pipes.size());

    std::unordered_map<std::string, int> node_index;
    node_index.reserve(static_cast<std::size_t>(N) * 2);
    for (int i = 0; i < N; ++i) node_index[nodes[i].id] = i;

    int root = -1;
    for (int i = 0; i < N; ++i) {
        if (nodes[i].is_source) {
            if (root >= 0) {
                result.error_message = "Multiple source nodes are not allowed in a tree network.";
                return result;
            }
            root = i;
        }
    }
    if (root < 0) {
        result.error_message = "No source node defined for tree network.";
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
    for (int i = 0; i < N; ++i)
        if (nodes[i].k_factor > 0.0) p[i] = std::max(nodes[i].minimum_pressure_psi, min_psi);

    auto compute_demand = [&](std::vector<double>& demand) {
        for (int i = 0; i < N; ++i) {
            const Node& nd = nodes[i];
            demand[i] = (nd.k_factor > 0.0)
                ? calculate_sprinkler_flow_gpm(nd.k_factor, p[i])
                : nd.fixed_demand_gpm;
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
        for (int i = 0; i < N; ++i) subtree[i] = demand[i];
        for (const int u : post_order) {
            for (const auto& [v, e] : adj[u]) {
                if (v != parent[u] && parent[v] == u) subtree[u] += subtree[v];
            }
        }
        for (const int u : bfs_order) {
            if (parent[u] < 0) { path_loss[u] = 0.0; continue; }
            const Pipe& pipe = pipes[parent_pipe[u]];
            const double fric = friction_loss_psi(formula, subtree[u], pipe.design_length_feet(), pipe);
            const double elev = (nodes[u].elevation_feet - nodes[parent[u]].elevation_feet) * PSI_PER_FT_H2O;
            path_loss[u] = path_loss[parent[u]] + fric + elev;
        }
        double required_src = 0.0;
        for (int i = 0; i < N; ++i)
            if (nodes[i].k_factor > 0.0 || nodes[i].fixed_demand_gpm > 0.0)
                required_src = std::max(required_src, p[i] + path_loss[i]);
        source_p = std::max(required_src, 0.0);
        for (const int u : bfs_order) {
            if (parent[u] < 0) { p_new[u] = source_p; continue; }
            const Pipe& pipe = pipes[parent_pipe[u]];
            const double fric = friction_loss_psi(formula, subtree[u], pipe.design_length_feet(), pipe);
            const double elev = (nodes[u].elevation_feet - nodes[parent[u]].elevation_feet) * PSI_PER_FT_H2O;
            p_new[u] = p_new[parent[u]] - (fric + elev);
        }
        double max_dp = 0.0;
        for (int i = 0; i < N; ++i) max_dp = std::max(max_dp, std::abs(p_new[i] - p[i]));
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

    std::vector<char> pipe_emitted(E, 0);
    result.pipe_results.reserve(E);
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
        result.pipe_results.push_back(pr);
        pipe_emitted[e] = 1;
    }
    for (int e = 0; e < E; ++e) {
        if (pipe_emitted[e]) continue;
        PipeResult pr;
        pr.pipe_id = pipes[e].id;
        result.pipe_results.push_back(pr);
    }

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
    result.success = false;

    if (nodes.empty() || pipes.empty()) {
        result.error_message = "Network is empty.";
        return result;
    }

    const int N = static_cast<int>(nodes.size());
    const int E = static_cast<int>(pipes.size());

    // Locate the source (pressure reference node).
    int src = -1;
    for (int i = 0; i < N; ++i) if (nodes[i].is_source) { src = i; break; }
    if (src < 0) {
        result.error_message = "No source node defined for grid network.";
        return result;
    }

    // Edge endpoints and node index map.
    std::unordered_map<std::string, int> node_index;
    node_index.reserve(static_cast<std::size_t>(N) * 2);
    for (int i = 0; i < N; ++i) node_index[nodes[i].id] = i;
    std::vector<int> eu(E), ev(E);
    for (int e = 0; e < E; ++e) {
        const auto it_s = node_index.find(pipes[e].start_node_id);
        const auto it_e = node_index.find(pipes[e].end_node_id);
        if (it_s == node_index.end() || it_e == node_index.end()) {
            result.error_message = "Pipe references an unknown node id: " + pipes[e].id;
            return result;
        }
        eu[e] = it_s->second;
        ev[e] = it_e->second;
    }

    // Unknowns = all nodes except the source.
    std::vector<int> unknown;
    unknown.reserve(N - 1);
    for (int i = 0; i < N; ++i) if (i != src) unknown.push_back(i);
    std::unordered_map<int,int> pos;
    pos.reserve(static_cast<std::size_t>(unknown.size()) * 2);
    for (std::size_t k = 0; k < unknown.size(); ++k) pos[unknown[k]] = static_cast<int>(k);
    const int M = static_cast<int>(unknown.size());
    if (M <= 0) {
        result.error_message = "Grid network has no demand nodes.";
        return result;
    }

    // Pipe resistances R for the chosen friction model.
    std::vector<double> R(E, 0.0);
    for (int e = 0; e < E; ++e) {
        if (formula == HeadLossFormula::HazenWilliams) {
            R[e] = hw_resistance(pipes[e].design_length_feet(), pipes[e].c_factor,
                                 pipes[e].internal_diameter_inch);
        } else {
            // For Darcy-Weisbach, hf = f(L/d)(v^2/2g); derive an equivalent R about
            // a reference flow so the same Newton machinery applies.
            const double d_in = pipes[e].internal_diameter_inch;
            const double L_ft = pipes[e].design_length_feet();
            const double area_sqft = kPi * std::pow(d_in / 12.0 / 2.0, 2.0);
            const double v_per_gpm = 1.0 / (area_sqft * 448.831);   // ft/s per gpm
            // hf_psi = f*(L/d)*(v^2/2g)*psi_per_ftwater ; f ~ 0.02 reference.
            const double f_ref = 0.02;
            const double g_ft = G_SI / 0.3048;
            R[e] = f_ref * (L_ft / d_in) * (v_per_gpm * v_per_gpm / (2.0 * g_ft)) *
                   FT_H2O_PER_PSI;
        }
    }

    const double min_psi = kMinSprinklerPressurePsi;
    constexpr double kPressureTol = 1e-9;

    // ---- Fixed design draw-offs at each sprinkler's minimum pressure. ----
    // Design demand D_k = K*sqrt(P_min) per sprinkler (NFPA 13 practice). Solving with
    // these fixed demands and then anchoring the source pressure at the critical node
    // guarantees every sprinkler operates at or above its required minimum pressure.
    std::vector<double> D(N, 0.0), p_work(N, 0.0), Q(E, 0.5);
    for (int i = 0; i < N; ++i) {
        const Node& nd = nodes[i];
        D[i] = (nd.k_factor > 0.0)
            ? calculate_sprinkler_flow_gpm(nd.k_factor, std::max(nd.minimum_pressure_psi, min_psi))
            : nd.fixed_demand_gpm;
        if (nd.is_source) D[i] = 0.0;
    }
    p_work[src] = 0.0;   // GGA solves with the source at gauge 0

    // ---- Global Gradient (Newton) on nodal pressures. ----
    bool converged = false;
    for (int it = 1; it <= max_iterations; ++it) {
        result.iterations_count = it;

        std::vector<double> F(M, 0.0);
        std::vector<std::vector<double>> A(M, std::vector<double>(M, 0.0));
        std::vector<double> Qe(E, 0.0);
        for (int e = 0; e < E; ++e) {
            const double q0 = Q[e];
            const double hf0 = R[e] * std::pow(std::abs(q0), HW_CROSS_N - 1.0) * q0;
            const double t = 1.0 / (HW_CROSS_N * R[e] * std::pow(std::abs(q0), HW_CROSS_N - 1.0));
            const double c = q0 - t * hf0;
            Qe[e] = t * (p_work[eu[e]] - p_work[ev[e]]) + c;
        }
        for (int k = 0; k < N; ++k) {
            const auto it_k = pos.find(k);
            if (it_k == pos.end()) continue;
            double net = 0.0;
            for (int e = 0; e < E; ++e) {
                if (ev[e] == k) net += Qe[e];
                if (eu[e] == k) net -= Qe[e];
            }
            F[it_k->second] = net - D[k];
        }
        for (int e = 0; e < E; ++e) {
            const int i = eu[e], j = ev[e];
            const double t = 1.0 / (HW_CROSS_N * R[e] *
                                    std::pow(std::abs(Q[e]), HW_CROSS_N - 1.0));
            const auto it_j = pos.find(j);
            if (it_j != pos.end()) {
                const int jj = it_j->second;
                const auto it_i = pos.find(i);
                if (it_i != pos.end()) { const int ii = it_i->second; A[jj][ii] += t; A[jj][jj] -= t; }
                else A[jj][jj] -= t;
            }
            const auto it_i = pos.find(i);
            if (it_i != pos.end()) {
                const int ii = it_i->second;
                const auto it_j2 = pos.find(j);
                if (it_j2 != pos.end()) { const int jj = it_j2->second; A[ii][ii] -= t; A[ii][jj] += t; }
                else A[ii][ii] -= t;
            }
        }
        const std::vector<double> dp = solve_linear(A, F);
        double max_dp = 0.0;
        for (std::size_t k = 0; k < unknown.size(); ++k) {
            p_work[unknown[k]] -= dp[k];
            max_dp = std::max(max_dp, std::abs(dp[k]));
        }
        double max_dq = 0.0;
        for (int e = 0; e < E; ++e) {
            const double q0 = Q[e];
            const double hf0 = R[e] * std::pow(std::abs(q0), HW_CROSS_N - 1.0) * q0;
            const double t = 1.0 / (HW_CROSS_N * R[e] * std::pow(std::abs(q0), HW_CROSS_N - 1.0));
            const double c = q0 - t * hf0;
            const double qn = t * (p_work[eu[e]] - p_work[ev[e]]) + c;
            max_dq = std::max(max_dq, std::abs(qn - q0));
            Q[e] = qn;
        }
        // Use a tight internal tolerance (well below the public tolerance_gpm) so the
        // converged solution satisfies nodal continuity to machine precision.
        if (max_dp < kPressureTol && max_dq < 1e-9) { converged = true; break; }
    }

    // ---- Anchor the solution at the critical demand node. ----
    // The GGA solved with the source fixed at gauge 0, so raw node pressures p_work
    // are relative and may be negative. NFPA 13 practice: raise the entire solution
    // by a constant so the CRITICAL (lowest-pressure) demand node sits exactly at
    // its required minimum. A constant shift does not change any flow or the
    // continuity balance (D[]), so the balanced solution is preserved.
    // crit_min must be the CRITICAL (lowest-pressure) node's OWN minimum,
    // not the global min_psi. The loop below collapsed to min_psi, which
    // would report a 10-psi sprinkler at only 7 psi.
    int critical_idx = -1;
    double min_demand_p = 0.0;
    for (int j = 0; j < N; ++j) {
        const bool demand_pt = (nodes[j].k_factor > 0.0 || nodes[j].fixed_demand_gpm > 0.0);
        if (!demand_pt) continue;
        if (critical_idx < 0 || p_work[j] < min_demand_p) {
            min_demand_p = p_work[j];
            critical_idx = j;
        }
    }
    double crit_min = min_psi;
    if (critical_idx >= 0) crit_min = std::max(nodes[critical_idx].minimum_pressure_psi, min_psi);
    const double deficit = std::max(crit_min - min_demand_p, 0.0);
    const double source_p = p_work[src] + deficit;

    std::vector<double> p_final(N, 0.0);
    for (int i = 0; i < N; ++i) p_final[i] = p_work[i] + deficit;

    // ---- Assemble results. ----
    result.pipe_results.reserve(E);
    for (int e = 0; e < E; ++e) {
        const Pipe& pipe = pipes[e];
        const double flow = Q[e];
        const double fric = friction_loss_psi(formula, flow, pipe.design_length_feet(), pipe);
        const double elev = (nodes[ev[e]].elevation_feet - nodes[eu[e]].elevation_feet) * PSI_PER_FT_H2O;
        PipeResult pr;
        pr.pipe_id = pipe.id;
        pr.flow_rate_gpm = flow;
        pr.velocity_fps = velocity_fps(std::abs(flow), pipe.internal_diameter_inch);
        pr.friction_loss_psi = fric;
        pr.elevation_loss_psi = elev;
        pr.total_head_loss_psi = fric + elev;
        result.pipe_results.push_back(pr);
    }

    double total_flow = 0.0;
    result.node_results.reserve(N);
    for (int i = 0; i < N; ++i) {
        const Node& nd = nodes[i];
        // Report the operating-point draw-off actually balanced by the solver (D[i]),
        // not a re-computation from the shifted pressure, so continuity stays exact.
        const double dd = D[i];
        NodeResult nr;
        nr.node_id = nd.id;
        nr.pressure_psi = p_final[i];
        nr.total_demand_gpm = dd;
        result.node_results.push_back(nr);
        if (!nd.is_source) total_flow += dd;
        if (nd.is_source) result.source_operating_pressure_psi = source_p;
    }

    result.total_system_flow_gpm = total_flow;
    result.total_system_demand_pressure_psi = source_p;
    result.converged = converged;
    result.success = converged;
    if (!converged) {
        result.error_message = "Grid solver (GGA) did not converge within the iteration limit.";
    }
    return result;
}
} // namespace hydraulics
} // namespace fire_protection
