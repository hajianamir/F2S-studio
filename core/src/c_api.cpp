#include "fire_protection/c_api.h"
#include "fire_protection/units.hpp"
#include "fire_protection/hydraulics.hpp"
#include "fire_protection/fire_alarm.hpp"
#include "fire_protection/pump_curve.hpp"

// Real JSON library, vendored as a single header (MIT). Replaces the previous
// hand-rolled fpjson parser, whose BMP-only \u decoder and lack of numeric
// round-tripping made it the most fragile interop surface in the codebase.
#include "nlohmann/json.hpp"

#include <cstdlib>
#include <cstring>
#include <exception>
#include <string>
#include <vector>

using namespace fire_protection;
using json = nlohmann::json;

namespace {

constexpr const char* kVersionString = "1.1.0+abi2";

// Allocate a C string the caller releases with fp_free_string().
const char* make_c_string(const std::string& s) {
    char* buf = static_cast<char*>(std::malloc(s.size() + 1));
    if (!buf) return nullptr;
    std::memcpy(buf, s.c_str(), s.size() + 1);
    return buf;
}

// Replace any ill-formed UTF-8 byte with U+FFFD so a message that quotes raw
// input bytes (e.g. a parse error echoing the offending sequence) can still be
// serialised. nlohmann throws type_error.316 on invalid UTF-8, and doing that
// INSIDE a catch handler would escape every guard and fail-fast the process.
std::string sanitize_utf8(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    std::size_t i = 0;
    while (i < in.size()) {
        const unsigned char c = static_cast<unsigned char>(in[i]);
        std::size_t len = 0;
        if (c < 0x80) len = 1;
        else if ((c & 0xE0) == 0xC0) len = 2;
        else if ((c & 0xF0) == 0xE0) len = 3;
        else if ((c & 0xF8) == 0xF0) len = 4;
        else { out += "?"; ++i; continue; }

        if (i + len > in.size()) { out += "?"; ++i; continue; }
        bool ok = true;
        for (std::size_t k = 1; k < len; ++k) {
            if ((static_cast<unsigned char>(in[i + k]) & 0xC0) != 0x80) { ok = false; break; }
        }
        // Reject overlong encodings and surrogate code points.
        if (ok && len == 2 && c < 0xC2) ok = false;
        if (ok && len == 3) {
            const unsigned char c1 = static_cast<unsigned char>(in[i + 1]);
            if (c == 0xE0 && c1 < 0xA0) ok = false;
            if (c == 0xED && c1 >= 0xA0) ok = false;   // surrogates D800-DFFF
        }
        if (ok && len == 4) {
            const unsigned char c1 = static_cast<unsigned char>(in[i + 1]);
            if (c == 0xF0 && c1 < 0x90) ok = false;
            if (c > 0xF4 || (c == 0xF4 && c1 >= 0x90)) ok = false;
        }
        if (ok) { out.append(in, i, len); i += len; }
        else { out += "?"; ++i; }
    }
    return out;
}

std::string error_result(const std::string& message) {
    // This function is called from catch handlers, so it must never throw.
    try {
        json out = json::object();
        out["success"] = false;
        out["error_message"] = sanitize_utf8(message);
        return out.dump();
    } catch (...) {
        return "{\"success\":false,\"error_message\":\"Unserialisable error\"}";
    }
}

// Read a numeric field, rejecting a present-but-wrong-typed value rather than
// silently substituting the default (that class of bug hid the interop stubs).
bool read_number(const json& obj, const char* key, double fallback, double& out,
                 std::string& error) {
    const auto it = obj.find(key);
    if (it == obj.end() || it->is_null()) { out = fallback; return true; }
    if (!it->is_number()) {
        error = std::string("Field '") + key + "' must be a number.";
        return false;
    }
    out = it->get<double>();
    return true;
}

bool read_string(const json& obj, const char* key, const std::string& fallback,
                 std::string& out, std::string& error) {
    const auto it = obj.find(key);
    if (it == obj.end() || it->is_null()) { out = fallback; return true; }
    if (!it->is_string()) {
        error = std::string("Field '") + key + "' must be a string.";
        return false;
    }
    out = it->get<std::string>();
    return true;
}

bool read_bool(const json& obj, const char* key, bool fallback, bool& out,
               std::string& error) {
    const auto it = obj.find(key);
    if (it == obj.end() || it->is_null()) { out = fallback; return true; }
    if (!it->is_boolean()) {
        error = std::string("Field '") + key + "' must be a boolean.";
        return false;
    }
    out = it->get<bool>();
    return true;
}

// Parse the shared {nodes, pipes} fragment used by the hydraulic endpoints.
bool parse_network(const json& root,
                   std::vector<hydraulics::Node>& nodes,
                   std::vector<hydraulics::Pipe>& pipes,
                   std::string& error) {
    const auto nodes_it = root.find("nodes");
    if (nodes_it == root.end() || !nodes_it->is_array()) {
        error = "Missing 'nodes' array.";
        return false;
    }
    const auto pipes_it = root.find("pipes");
    if (pipes_it == root.end() || !pipes_it->is_array()) {
        error = "Missing 'pipes' array.";
        return false;
    }
    nodes.clear();
    nodes.reserve(nodes_it->size());
    for (const auto& nj : *nodes_it) {
        if (!nj.is_object()) { error = "Every 'nodes' entry must be an object."; return false; }
        hydraulics::Node node;
        if (!read_string(nj, "id", "", node.id, error)) return false;
        if (!read_number(nj, "elevation_ft", 0.0, node.elevation_feet, error)) return false;
        if (!read_number(nj, "k_factor", 0.0, node.k_factor, error)) return false;
        if (!read_number(nj, "min_pressure_psi", 0.0, node.minimum_pressure_psi, error)) return false;
        if (!read_number(nj, "fixed_demand_gpm", 0.0, node.fixed_demand_gpm, error)) return false;
        if (!read_bool(nj, "is_source", false, node.is_source, error)) return false;
        if (!read_number(nj, "source_static_psi", 0.0, node.source_static_pressure_psi, error)) return false;
        if (!read_number(nj, "source_residual_psi", 0.0, node.source_residual_pressure_psi, error)) return false;
        if (!read_number(nj, "source_residual_gpm", 0.0, node.source_residual_flow_gpm, error)) return false;
        if (node.id.empty()) { error = "Every node needs a non-empty 'id'."; return false; }
        nodes.push_back(std::move(node));
    }
    pipes.clear();
    pipes.reserve(pipes_it->size());
    for (const auto& pj : *pipes_it) {
        if (!pj.is_object()) { error = "Every 'pipes' entry must be an object."; return false; }
        hydraulics::Pipe pipe;
        if (!read_string(pj, "id", "", pipe.id, error)) return false;
        if (!read_string(pj, "start", "", pipe.start_node_id, error)) return false;
        if (!read_string(pj, "end", "", pipe.end_node_id, error)) return false;
        if (!read_number(pj, "diameter_inch", 0.0, pipe.internal_diameter_inch, error)) return false;
        if (!read_number(pj, "length_ft", 0.0, pipe.length_feet, error)) return false;
        if (!read_number(pj, "c_factor", 120.0, pipe.c_factor, error)) return false;
        if (!read_number(pj, "roughness_mm", 0.046, pipe.roughness_mm, error)) return false;
        if (!read_number(pj, "fitting_length_ft", 0.0, pipe.fitting_equivalent_length_feet, error)) return false;
        if (pipe.id.empty()) { error = "Every pipe needs a non-empty 'id'."; return false; }
        pipes.push_back(std::move(pipe));
    }
    return true;
}

hydraulics::HeadLossFormula parse_formula(const json& root) {
    const auto it = root.find("formula");
    if (it != root.end() && it->is_string() && it->get<std::string>() == "darcy_weisbach") {
        return hydraulics::HeadLossFormula::DarcyWeisbach;
    }
    return hydraulics::HeadLossFormula::HazenWilliams;
}

// Serialise a hydraulic result. Indices are preserved so a caller can map every
// result back to the input element it came from.
json hydraulic_result_to_json(const hydraulics::CalculationResult& res,
                              const std::vector<hydraulics::Pipe>& pipes) {
    json out = json::object();
    out["success"] = res.success;
    out["converged"] = res.converged;
    out["error_message"] = res.error_message;
    out["iterations_count"] = res.iterations_count;
    out["total_system_flow_gpm"] = res.total_system_flow_gpm;
    out["total_system_demand_pressure_psi"] = res.total_system_demand_pressure_psi;
    out["source_operating_pressure_psi"] = res.source_operating_pressure_psi;
    json pipes_json = json::array();
    for (const auto& pr : res.pipe_results) {
        json pj = json::object();
        pj["pipe_id"] = pr.pipe_id;
        pj["flow_gpm"] = pr.flow_rate_gpm;
        pj["velocity_fps"] = pr.velocity_fps;
        pj["friction_loss_psi"] = pr.friction_loss_psi;
        pj["elevation_loss_psi"] = pr.elevation_loss_psi;
        pj["total_head_loss_psi"] = pr.total_head_loss_psi;
        pipes_json.push_back(std::move(pj));
    }
    out["pipe_results"] = std::move(pipes_json);
    json nodes_json = json::array();
    for (const auto& nr : res.node_results) {
        json nj = json::object();
        nj["node_id"] = nr.node_id;
        nj["pressure_psi"] = nr.pressure_psi;
        nj["demand_gpm"] = nr.total_demand_gpm;
        nodes_json.push_back(std::move(nj));
    }
    out["node_results"] = std::move(nodes_json);
    out["input_pipe_count"] = pipes.size();
    return out;
}

// Guards against a malformed document reaching the engines, and lets a caller
// pin the contract version it was written against.
const char* handle_abi_mismatch(const json& root) {
    const auto it = root.find("abi_version");
    if (it != root.end() && it->is_number_integer()) {
        const long long requested = it->get<long long>();
        if (requested != FP_ABI_VERSION) {
            return make_c_string(error_result(
                "ABI version mismatch: the request declares abi_version " +
                std::to_string(requested) + " but this library implements " +
                std::to_string(FP_ABI_VERSION) + "."));
        }
    }
    return nullptr;
}

} // namespace

// Funnel every public entry point through one handler so a C++ exception
// (nlohmann throws on unpaired surrogate escapes) never crosses the
// extern "C" boundary, where it would fail-fast as 0xC0000409 instead of
// returning an error document to the caller.
namespace {
template <typename Fn>
const char* guard_call(Fn&& fn) {
    try {
        return fn();
    } catch (const json::exception& e) {
        return make_c_string(error_result(std::string("JSON error: ") + e.what()));
    } catch (const std::exception& e) {
        return make_c_string(error_result(std::string("Internal error: ") + e.what()));
    } catch (...) {
        return make_c_string(error_result("Unknown internal error."));
    }
}
} // namespace

extern "C" {

FP_API int fp_abi_version(void) { return FP_ABI_VERSION; }

FP_API const char* fp_abi_version_string(void) { return kVersionString; }

FP_API double fp_gpm_to_lpm(double gpm) { return units::gpm_to_lpm(gpm); }
FP_API double fp_lpm_to_gpm(double lpm) { return units::lpm_to_gpm(lpm); }
FP_API double fp_psi_to_bar(double psi) { return units::psi_to_bar(psi); }
FP_API double fp_bar_to_psi(double bar) { return units::bar_to_psi(bar); }

FP_API double fp_calculate_hazen_williams_loss(double flow_gpm, double length_ft,
                                               double c_factor, double diameter_inch) {
    return hydraulics::HydraulicEngine::calculate_hazen_williams_loss_psi(
        flow_gpm, length_ft, c_factor, diameter_inch);
}

FP_API double fp_calculate_sprinkler_flow(double k_factor, double pressure_psi) {
    return hydraulics::HydraulicEngine::calculate_sprinkler_flow_gpm(k_factor, pressure_psi);
}

FP_API const char* fp_solve_hydraulic_network_json(const char* input_json) {
    return guard_call([&]() -> const char* {
    if (!input_json) return make_c_string(error_result("Null input JSON."));
    {
        const json root = json::parse(input_json);
        if (!root.is_object()) return make_c_string(error_result("Root must be a JSON object."));
        if (const char* mismatch = handle_abi_mismatch(root)) return mismatch;

        std::vector<hydraulics::Node> nodes;
        std::vector<hydraulics::Pipe> pipes;
        std::string error;
        if (!parse_network(root, nodes, pipes, error)) {
            return make_c_string(error_result(error));
        }

        const auto formula = parse_formula(root);
        std::string solver = "tree";
        if (!read_string(root, "solver", "tree", solver, error)) {
            return make_c_string(error_result(error));
        }
        if (solver != "tree" && solver != "grid") {
            return make_c_string(error_result(
                "Field 'solver' must be 'tree' or 'grid', got '" + solver + "'."));
        }

        hydraulics::HydraulicEngine engine;
        const hydraulics::CalculationResult res =
            (solver == "grid")
                ? engine.solve_grid_network_hardy_cross(nodes, pipes, formula)
                : engine.solve_tree_network(nodes, pipes, formula);

        return make_c_string(hydraulic_result_to_json(res, pipes).dump());
    }
    });
}

FP_API const char* fp_calculate_nac_voltage_drop_json(const char* input_json) {
    return guard_call([&]() -> const char* {
    if (!input_json) return make_c_string(error_result("Null input JSON."));
    {
        const json root = json::parse(input_json);
        if (!root.is_object()) return make_c_string(error_result("Root must be a JSON object."));
        if (const char* mismatch = handle_abi_mismatch(root)) return mismatch;

        fire_alarm::NacCircuit circuit;
        std::string error;
        if (!read_string(root, "circuit_id", "NAC", circuit.id, error)) {
            return make_c_string(error_result(error));
        }
        if (!read_number(root, "nominal_voltage", 24.0, circuit.nominal_voltage_volts, error)) {
            return make_c_string(error_result(error));
        }
        if (!read_number(root, "wire_resistance_per_1000ft", 3.07,
                         circuit.wire_resistance_per_1000ft_ohms, error)) {
            return make_c_string(error_result(error));
        }
        double min_allowed = fire_alarm::FireAlarmEngine::kDefaultMinApplianceVoltage;
        if (!read_number(root, "min_allowed_voltage", min_allowed, min_allowed, error)) {
            return make_c_string(error_result(error));
        }
        const auto apps = root.find("appliances");
        if (apps != root.end()) {
            if (!apps->is_array()) {
                return make_c_string(error_result("Field 'appliances' must be an array."));
            }
            for (const auto& aj : *apps) {
                if (!aj.is_object()) {
                    return make_c_string(error_result("Every appliance must be an object."));
                }
                fire_alarm::NotificationAppliance app;
                if (!read_string(aj, "id", "", app.id, error)) return make_c_string(error_result(error));
                if (!read_number(aj, "current_a", 0.0, app.current_draw_amperes, error)) return make_c_string(error_result(error));
                if (!read_number(aj, "distance_ft", 0.0, app.distance_from_source_feet, error)) return make_c_string(error_result(error));
                if (!read_number(aj, "listed_min_voltage",
                                 fire_alarm::FireAlarmEngine::kDefaultMinApplianceVoltage,
                                 app.listed_min_voltage_volts, error)) {
                    return make_c_string(error_result(error));
                }
                circuit.appliances.push_back(std::move(app));
            }
        }

        const auto res = fire_alarm::FireAlarmEngine::calculate_nac_voltage_drop(circuit, min_allowed);
        json out = json::object();
        out["success"] = true;
        out["circuit_id"] = res.circuit_id;
        out["total_current_amperes"] = res.total_current_amperes;
        out["total_voltage_drop_volts"] = res.total_voltage_drop_volts;
        out["end_of_line_voltage_volts"] = res.end_of_line_voltage_volts;
        out["is_compliant"] = res.is_compliant;
        out["warning_message"] = res.warning_message;
        return make_c_string(out.dump());
    }
    });
}

FP_API const char* fp_calculate_battery_capacity_json(const char* input_json) {
    return guard_call([&]() -> const char* {
    if (!input_json) return make_c_string(error_result("Null input JSON."));
    {
        const json root = json::parse(input_json);
        if (!root.is_object()) return make_c_string(error_result("Root must be a JSON object."));
        if (const char* mismatch = handle_abi_mismatch(root)) return mismatch;

        fire_alarm::BatteryCalculationInput input;
        std::string error;
        if (!read_number(root, "standby_current_a", 0.0, input.standby_current_amperes, error)) return make_c_string(error_result(error));
        if (!read_number(root, "standby_hours", 24.0, input.standby_hours, error)) return make_c_string(error_result(error));
        if (!read_number(root, "alarm_current_a", 0.0, input.alarm_current_amperes, error)) return make_c_string(error_result(error));
        if (!read_number(root, "alarm_minutes", 5.0, input.alarm_minutes, error)) return make_c_string(error_result(error));
        if (!read_number(root, "safety_margin", 1.20, input.safety_margin_factor, error)) return make_c_string(error_result(error));
        if (!read_number(root, "ambient_temp_c", 25.0, input.ambient_temp_c, error)) return make_c_string(error_result(error));

        const auto res = fire_alarm::FireAlarmEngine::calculate_battery_capacity(input);
        json out = json::object();
        out["success"] = true;
        out["standby_amp_hours"] = res.standby_amp_hours;
        out["alarm_amp_hours"] = res.alarm_amp_hours;
        out["total_required_amp_hours"] = res.total_required_amp_hours;
        out["temperature_derating_factor"] = res.temperature_derating_factor;
        out["recommended_battery_capacity_ah"] = res.recommended_battery_capacity_ah;
        return make_c_string(out.dump());
    }
    });
}

FP_API const char* fp_calculate_pump_operating_point_json(const char* input_json) {
    return guard_call([&]() -> const char* {
    if (!input_json) return make_c_string(error_result("Null input JSON."));
    {
        const json root = json::parse(input_json);
        if (!root.is_object()) return make_c_string(error_result("Root must be a JSON object."));
        if (const char* mismatch = handle_abi_mismatch(root)) return mismatch;

        std::string error;
        double rated_flow = 0.0, rated_pressure = 0.0;
        double shutoff_ratio = 0.0, ratio_150 = 0.0, suction = 0.0;
        if (!read_number(root, "rated_flow_gpm", 0.0, rated_flow, error)) return make_c_string(error_result(error));
        if (!read_number(root, "rated_pressure_psi", 0.0, rated_pressure, error)) return make_c_string(error_result(error));
        if (!read_number(root, "shutoff_pressure_ratio", 0.0, shutoff_ratio, error)) return make_c_string(error_result(error));
        if (!read_number(root, "pressure_ratio_at_150_percent", 0.0, ratio_150, error)) return make_c_string(error_result(error));
        if (!read_number(root, "suction_pressure_psi", 0.0, suction, error)) return make_c_string(error_result(error));

        hydraulics::PumpCurve pump;
        if (!hydraulics::PumpCurve::fit_from_anchors(
                rated_flow, rated_pressure * shutoff_ratio, rated_pressure,
                rated_pressure * ratio_150, pump)) {
            return make_c_string(error_result(
                "The supplied pump anchors do not define a valid, decreasing curve."));
        }
        const auto envelope = pump.check_nfpa20_envelope();

        std::vector<hydraulics::Node> nodes;
        std::vector<hydraulics::Pipe> pipes;
        if (!parse_network(root, nodes, pipes, error)) {
            return make_c_string(error_result(error));
        }

        const auto op = hydraulics::find_pump_operating_point(
            nodes, pipes, pump, suction, parse_formula(root));

        json out = json::object();
        out["success"] = op.converged;
        out["converged"] = op.converged;
        out["operating_flow_gpm"] = op.operating_flow_gpm;
        out["net_pump_head_psi"] = op.net_pump_head_psi;
        out["total_supply_pressure_psi"] = op.total_supply_pressure_psi;
        out["suction_pressure_psi"] = op.suction_pressure_psi;
        out["iterations_count"] = op.iterations;
        out["pump_satisfies_demand"] = op.pump_satisfies_demand;
        json env = json::object();
        env["is_compliant"] = envelope.is_compliant;
        env["shutoff_pressure_ratio"] = envelope.shutoff_pressure_ratio;
        env["pressure_ratio_at_150_percent"] = envelope.pressure_ratio_at_150_percent;
        env["shutoff_too_high"] = envelope.shutoff_too_high;
        env["pressure_at_150_percent_too_low"] = envelope.pressure_at_150_percent_too_low;
        out["nfpa20_envelope"] = std::move(env);
        if (!op.converged) {
            out["error_message"] =
                "The pump curve does not intersect the system demand curve.";
        }
        return make_c_string(out.dump());
    }
    });
}

FP_API void fp_free_string(const char* str) {
    if (str) std::free(const_cast<char*>(str));
}

} // extern "C"
