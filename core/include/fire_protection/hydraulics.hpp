#include "fire_protection/c_api.h"
#ifndef FIRE_PROTECTION_HYDRAULICS_HPP
#define FIRE_PROTECTION_HYDRAULICS_HPP

#include <string>
#include <vector>
#include <cmath>

namespace fire_protection {
namespace hydraulics {

// Choice of friction head-loss model.
enum class HeadLossFormula {
    HazenWilliams,   // Empirical, water only, room temperature (NFPA 13 practice).
    DarcyWeisbach    // Physics-based; valid for any Newtonian fluid / temperature.
};

struct Pipe {
    std::string id;
    std::string start_node_id;
    std::string end_node_id;
    double internal_diameter_inch{0.0}; // Internal diameter [in]
    double length_feet{0.0};            // Pipe length [ft]
    double c_factor{120.0};             // Hazen-Williams C (e.g. 120 for steel)
    double roughness_mm{0.046};         // Absolute roughness for Darcy-Weisbach [mm]
    double fitting_equivalent_length_feet{0.0}; // Equivalent length of valves & fittings [ft]

    // Total design length used for friction loss (pipe + fittings).
    double design_length_feet() const { return length_feet + fitting_equivalent_length_feet; }
};

struct Node {
    std::string id;
    double elevation_feet{0.0};
    double k_factor{0.0};               // Sprinkler K [gpm/psi^0.5]; 0 => junction.
    double minimum_pressure_psi{0.0};   // Required residual pressure at this node.
    double fixed_demand_gpm{0.0};       // Fixed outflow demand [gpm].
    bool is_source{false};              // Water supply / pump node.
    double source_static_pressure_psi{0.0};
    double source_residual_pressure_psi{0.0};
    double source_residual_flow_gpm{0.0};
};

struct PipeResult {
    std::string pipe_id;
    double flow_rate_gpm{0.0};       // Signed flow (start -> end positive) [gpm]
    double velocity_fps{0.0};        // Mean velocity [ft/s]
    double friction_loss_psi{0.0};   // Friction head loss [psi]
    double elevation_loss_psi{0.0};  // Elevation head change start->end [psi]
    double total_head_loss_psi{0.0}; // friction + elevation [psi]
};

struct NodeResult {
    std::string node_id;
    double pressure_psi{0.0};        // Residual pressure at node [psi]
    double total_demand_gpm{0.0};    // Discharge flow at node [gpm]
};

struct CalculationResult {
    bool success{false};
    bool converged{false};           // Iterative solvers report true convergence here.
    std::string error_message;
    int iterations_count{0};
    double total_system_flow_gpm{0.0};          // Sum of nodal discharge (continuity).
    double total_system_demand_pressure_psi{0.0};
    double source_operating_pressure_psi{0.0};
    std::vector<PipeResult> pipe_results;
    std::vector<NodeResult> node_results;
};

class FP_API HydraulicEngine {
public:
    HydraulicEngine() = default;

    // NFPA 13 minimum operating pressure for a sprinkler [psi].
    static constexpr double kMinSprinklerPressurePsi = 7.0;

    // Hazen-Williams friction loss in PSI (US customary).
    // h_f[ft] = 4.52 * L * Q^1.85 / (C^1.85 * d^4.87); psi = h_f / ftH2O_per_psi.
    static double calculate_hazen_williams_loss_psi(double flow_gpm, double length_ft,
                                                    double c_factor, double diameter_inch);

    // Darcy-Weisbach friction loss in PSI.
    static double calculate_darcy_weisbach_loss_psi(double flow_gpm, double length_ft,
                                                    double roughness_mm, double diameter_inch,
                                                    double fluid_temp_c = 20.0);

    // Sprinkler discharge: Q = K * sqrt(P).
    static double calculate_sprinkler_flow_gpm(double k_factor, double pressure_psi);

    // Solve a branched (tree) sprinkler network.
    // Flows are accumulated from the remote ends to the source (mass balance), then
    // pressures are propagated from the source to each sprinkler (energy balance).
    // The required source pressure is solved by fixed-point iteration until every
    // sprinkler is at or above its minimum pressure.
    CalculationResult solve_tree_network(
        const std::vector<Node>& nodes,
        const std::vector<Pipe>& pipes,
        HeadLossFormula formula = HeadLossFormula::HazenWilliams);

    // Solve a looped/grid network with the Global Gradient Algorithm (GGA).
    // This legacy method name is retained for source and ABI compatibility. The
    // solver uses signed pipe flows and a nodal-head Newton linearization, enforces
    // continuity at every non-source node, and verifies both continuity and energy
    // residuals before reporting convergence. Sprinkler draw-offs use their design
    // minimum pressures; the calculated source pressure is shifted to meet all of
    // those pressure requirements.
    CalculationResult solve_grid_network_hardy_cross(
        const std::vector<Node>& nodes,
        const std::vector<Pipe>& pipes,
        HeadLossFormula formula = HeadLossFormula::HazenWilliams,
        int max_iterations = 200,
        double tolerance_gpm = 0.01);
};

} // namespace hydraulics
} // namespace fire_protection

#endif // FIRE_PROTECTION_HYDRAULICS_HPP
