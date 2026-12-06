#include "fire_protection/pump_curve.hpp"
#include "fire_protection/units.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fire_protection {
namespace hydraulics {

namespace {

double friction_loss_for(double flow_gpm, const Pipe& pipe, HeadLossFormula formula) {
    if (formula == HeadLossFormula::HazenWilliams) {
        return HydraulicEngine::calculate_hazen_williams_loss_psi(
            flow_gpm, pipe.design_length_feet(), pipe.c_factor,
            pipe.internal_diameter_inch);
    }
    return HydraulicEngine::calculate_darcy_weisbach_loss_psi(
        flow_gpm, pipe.design_length_feet(), pipe.roughness_mm,
        pipe.internal_diameter_inch);
}

// BFS layout of a branched network: parent node and parent pipe of every node.
struct TreeLayout {
    std::vector<int> order;        // source first
    std::vector<int> parent_node;
    std::vector<int> parent_pipe;
};

bool build_layout(const std::vector<Node>& nodes, const std::vector<Pipe>& pipes, int root,
                  TreeLayout& layout) {
    const int N = static_cast<int>(nodes.size());
    const int E = static_cast<int>(pipes.size());
    std::unordered_map<std::string, int> index;
    index.reserve(static_cast<std::size_t>(N) * 2);
    for (int i = 0; i < N; ++i) index[nodes[i].id] = i;

    std::vector<std::vector<std::pair<int, int>>> adj(N);
    for (int e = 0; e < E; ++e) {
        const auto it_s = index.find(pipes[e].start_node_id);
        const auto it_e = index.find(pipes[e].end_node_id);
        if (it_s == index.end() || it_e == index.end()) return false;
        adj[it_s->second].push_back({it_e->second, e});
        adj[it_e->second].push_back({it_s->second, e});
    }

    layout.order.clear();
    layout.parent_node.assign(N, -1);
    layout.parent_pipe.assign(N, -1);
    layout.order.push_back(root);
    std::vector<char> visited(N, 0), used_pipe(E, 0);
    visited[root] = 1;
    for (std::size_t head = 0; head < layout.order.size(); ++head) {
        const int u = layout.order[head];
        for (const auto& nb : adj[u]) {
            const int v = nb.first;
            const int e = nb.second;
            if (visited[v]) continue;
            if (used_pipe[e]) return false;   // would close a loop: not a tree
            used_pipe[e] = 1;
            visited[v] = 1;
            layout.parent_node[v] = u;
            layout.parent_pipe[v] = e;
            layout.order.push_back(v);
        }
    }
    if (static_cast<int>(layout.order.size()) != N) return false;   // disconnected
    // A branched network has exactly N-1 pipes. Any extra pipe closes a loop and
    // would otherwise be silently dropped, producing flows that ignore that pipe.
    int used = 0;
    for (int e = 0; e < E; ++e) used += used_pipe[e];
    return used == E && E == N - 1;
}

} // namespace

SupplyPoint solve_tree_at_supply_pressure(
    const std::vector<Node>& nodes,
    const std::vector<Pipe>& pipes,
    double supply_pressure_psi,
    HeadLossFormula formula,
    int max_iterations,
    double tolerance_psi) {
    SupplyPoint out;
    if (nodes.empty() || pipes.empty()) return out;
    if (!std::isfinite(supply_pressure_psi) || supply_pressure_psi < 0.0) return out;

    int root = -1;
    for (int i = 0; i < static_cast<int>(nodes.size()); ++i) {
        if (nodes[i].is_source) { root = i; break; }
    }
    if (root < 0) return out;

    TreeLayout layout;
    if (!build_layout(nodes, pipes, root, layout)) return out;   // loop or disconnected

    const int N = static_cast<int>(nodes.size());
    std::vector<double> pressure(N, supply_pressure_psi);
    std::vector<double> next_pressure(N, supply_pressure_psi);
    std::vector<double> subtree(N, 0.0);

    bool converged = false;
    for (int it = 0; it < max_iterations; ++it) {
        // Mass balance: nodal discharge, accumulated back toward the source.
        for (int i = 0; i < N; ++i) {
            subtree[i] = (nodes[i].k_factor > 0.0)
                ? HydraulicEngine::calculate_sprinkler_flow_gpm(nodes[i].k_factor, pressure[i])
                : nodes[i].fixed_demand_gpm;
        }
        for (std::size_t i = layout.order.size(); i-- > 1;) {
            const int u = layout.order[i];
            const int p = layout.parent_node[u];
            if (p >= 0) subtree[p] += subtree[u];
        }

        // Energy balance: propagate source pressure outward.
        next_pressure.assign(N, supply_pressure_psi);
        double max_delta = 0.0;
        for (std::size_t i = 1; i < layout.order.size(); ++i) {
            const int u = layout.order[i];
            const int p = layout.parent_node[u];
            const Pipe& pipe = pipes[layout.parent_pipe[u]];
            const double fric = friction_loss_for(subtree[u], pipe, formula);
            const double elev =
                (nodes[u].elevation_feet - nodes[p].elevation_feet) * units::PSI_PER_FT_H2O;
            next_pressure[u] = next_pressure[p] - (fric + elev);
            max_delta = std::max(max_delta, std::abs(next_pressure[u] - pressure[u]));
        }
        pressure = next_pressure;
        if (max_delta < tolerance_psi) { converged = true; break; }
    }

    out.solved = converged;
    out.supply_pressure_psi = supply_pressure_psi;
    out.total_flow_gpm = subtree[root];
    out.node_pressures_psi.assign(N, 0.0);
    for (int i = 0; i < N; ++i) out.node_pressures_psi[i] = pressure[i];
    out.pipe_flows_gpm.assign(pipes.size(), 0.0);
    for (int u = 0; u < N; ++u) {
        const int e = layout.parent_pipe[u];
        if (e >= 0) out.pipe_flows_gpm[e] = subtree[u];
    }
    return out;
}

PumpOperatingPoint find_pump_operating_point(
    const std::vector<Node>& nodes,
    const std::vector<Pipe>& pipes,
    const PumpCurve& pump,
    double suction_pressure_psi,
    HeadLossFormula formula) {
    PumpOperatingPoint op;
    if (!pump.isValid()) return op;
    if (!std::isfinite(suction_pressure_psi) || suction_pressure_psi < 0.0) return op;

    // The operating point solves  supply(P) == suction + H(Q(P)).
    // supply(P) and H both increase as the flow falls, so define the residual
    //   g(P) = supply_demand(P) - [suction + H(Q(P))]
    // and find its root by bisection over [0, suction + H0].
    auto residual = [&](double supply_psi, SupplyPoint& pt) -> double {
        pt = solve_tree_at_supply_pressure(nodes, pipes, supply_psi, formula);
        if (!pt.solved) return 0.0;
        return supply_psi - (suction_pressure_psi + pump.head_at(pt.total_flow_gpm));
    };

    double lo = 0.0;
    double hi = suction_pressure_psi + pump.shutoff_head_psi;
    SupplyPoint pt_lo, pt_hi;
    const double g_lo = residual(lo, pt_lo);
    const double g_hi = residual(hi, pt_hi);
    if (!pt_lo.solved || !pt_hi.solved) return op;
    if (g_lo == 0.0) {
        op.converged = true;
        op.operating_flow_gpm = pt_lo.total_flow_gpm;
        op.net_pump_head_psi = pump.head_at(pt_lo.total_flow_gpm);
        op.total_supply_pressure_psi = lo;
        op.pressure_at_operating_flow_psi = lo;
        op.suction_pressure_psi = suction_pressure_psi;
        op.pump_satisfies_demand = pt_lo.total_flow_gpm > 0.0;
        return op;
    }
    // No root inside the bracket means the pump cannot reach the demand at all.
    if ((g_lo < 0.0) == (g_hi < 0.0)) return op;

    double mid = 0.5 * (lo + hi);
    SupplyPoint pt_mid;
    for (int it = 1; it <= 300; ++it) {
        mid = 0.5 * (lo + hi);
        const double g = residual(mid, pt_mid);
        if (!pt_mid.solved) return op;
        if (std::abs(g) < 1e-10 || (hi - lo) < 1e-10) {
            op.converged = true;
            op.iterations = it;
            break;
        }
        if ((g < 0.0) == (g_lo < 0.0)) { lo = mid; } else { hi = mid; }
    }
    if (!op.converged) return op;

    op.suction_pressure_psi = suction_pressure_psi;
    op.operating_flow_gpm = pt_mid.total_flow_gpm;
    op.net_pump_head_psi = pump.head_at(pt_mid.total_flow_gpm);
    op.total_supply_pressure_psi = mid;
    op.pressure_at_operating_flow_psi = mid;
    op.pump_satisfies_demand = pt_mid.total_flow_gpm > 0.0;
    return op;
}

} // namespace hydraulics
} // namespace fire_protection
