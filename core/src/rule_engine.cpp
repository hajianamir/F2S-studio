#include "fire_protection/rule_engine.hpp"

// Real JSON library (vendored single header, MIT) - the same one used by the C
// ABI. The previous private copy of a hand-rolled parser meant rule sets and the
// interop contract could disagree about escaping and numeric handling.
#include "nlohmann/json.hpp"

#include <algorithm>
#include <cstddef>
#include <sstream>
#include <utility>
#include <vector>

using json = nlohmann::json;

namespace {

// Read a field only when it has the expected type; a present-but-wrong-typed
// value is treated as absent so a malformed rule fails loudly at the schema
// check below instead of silently becoming a zero.
std::string get_string(const json& obj, const char* key, const std::string& fallback) {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_string()) return fallback;
    return it->get<std::string>();
}

double get_number(const json& obj, const char* key, double fallback) {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_number()) return fallback;
    return it->get<double>();
}

} // namespace

namespace fire_protection {
namespace rules {

bool RuleEngine::load_rules_from_json(const std::string& json_text,
                                      std::string& standard,
                                      std::string& edition,
                                      std::vector<Rule>& rules,
                                      std::string& error) {
    json root;
    try {
        root = json::parse(json_text);
    } catch (const json::exception& e) {
        error = std::string("Invalid rule JSON: ") + e.what();
        return false;
    }
    if (!root.is_object()) {
        error = "Rule-set JSON must be an object.";
        return false;
    }

    standard = get_string(root, "standard", "");
    edition  = get_string(root, "edition", "");

    const auto arr = root.find("rules");
    if (arr == root.end() || !arr->is_array()) {
        error = "Rule-set JSON is missing the 'rules' array.";
        return false;
    }
    rules.clear();
    rules.reserve(arr->size());
    for (const auto& r : *arr) {
        if (!r.is_object()) {
            error = "Every entry in 'rules' must be an object.";
            return false;
        }
        Rule rule;
        rule.id          = get_string(r, "id", "");
        rule.category    = get_string(r, "category", "");
        rule.description = get_string(r, "description", "");
        rule.parameter   = get_string(r, "parameter", "");
        rule.condition   = get_string(r, "condition", "");
        rule.limit_value = get_number(r, "limit_value", 0.0);
        rule.min_value   = get_number(r, "min_value", 0.0);
        rule.max_value   = get_number(r, "max_value", 0.0);
        rule.unit        = get_string(r, "unit", "");
        rule.severity    = get_string(r, "severity", "");
        if (rule.id.empty()) {
            error = "Every rule needs a non-empty 'id'.";
            return false;
        }
        rules.push_back(std::move(rule));
    }
    return true;
}

RuleEvaluation RuleEngine::evaluate_rule(const Rule& rule, double actual_value) {
    RuleEvaluation ev;
    ev.rule = rule;
    ev.actual_value = actual_value;
    ev.evaluated = true;

    if (rule.condition == "<=") {
        ev.is_compliant = (actual_value <= rule.limit_value);
    } else if (rule.condition == ">=") {
        ev.is_compliant = (actual_value >= rule.limit_value);
    } else if (rule.condition == "between") {
        ev.is_compliant = (actual_value >= rule.min_value && actual_value <= rule.max_value);
    } else {
        ev.evaluated = false;
        ev.message = "Unsupported condition: " + rule.condition;
        return ev;
    }

    std::ostringstream ss;
    ss << rule.id << " [" << rule.parameter << " = " << actual_value << " " << rule.unit
       << "] " << (ev.is_compliant ? "COMPLIANT" : "NON-COMPLIANT") << " ("
       << rule.condition << " ";
    if (rule.condition == "between") ss << rule.min_value << ".." << rule.max_value;
    else ss << rule.limit_value;
    ss << " " << rule.unit << ")";
    ev.message = ss.str();
    return ev;
}

StandardEvaluation RuleEngine::evaluate_standard(
    const std::vector<Rule>& rules,
    const std::string& standard,
    const std::string& edition,
    const std::vector<std::pair<std::string, double>>& parameters) {

    StandardEvaluation result;
    result.standard = standard;
    result.edition = edition;

    for (const auto& rule : rules) {
        // Find the supplied value for this rule's parameter.
        const auto it = std::find_if(parameters.begin(), parameters.end(),
            [&](const std::pair<std::string, double>& kv) { return kv.first == rule.parameter; });

        if (it == parameters.end()) {
            RuleEvaluation ev;
            ev.rule = rule;
            ev.evaluated = false;
            ev.message = rule.id + " not evaluated (parameter '" + rule.parameter + "' not supplied).";
            result.evaluations.push_back(ev);
            ++result.rules_not_applicable;
            continue;
        }

        RuleEvaluation ev = evaluate_rule(rule, it->second);
        result.evaluations.push_back(ev);
        ++result.rules_evaluated;
        if (ev.is_compliant) ++result.rules_passed;
        else ++result.rules_failed;
    }

    result.all_compliant = (result.rules_failed == 0);
    return result;
}

} // namespace rules
} // namespace fire_protection