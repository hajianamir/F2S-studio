#include "fire_protection/rule_engine.hpp"

// Real JSON library (vendored single header, MIT) - the same one used by the C
// ABI. The previous private copy of a hand-rolled parser meant rule sets and the
// interop contract could disagree about escaping and numeric handling.
#include "nlohmann/json.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <sstream>
#include <unordered_set>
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

bool read_numeric_value(const json* value, double& result, bool allow_boolean = false) {
    if (value == nullptr) return false;
    if (value->is_number()) {
        result = value->get<double>();
    } else if (allow_boolean && value->is_boolean()) {
        // Boolean equality rules use numeric parameter inputs: true -> 1, false -> 0.
        result = value->get<bool>() ? 1.0 : 0.0;
    } else {
        return false;
    }
    return std::isfinite(result);
}

bool is_supported_condition(const std::string& condition) {
    return condition == "<=" || condition == ">=" ||
           condition == "between" || condition == "==";
}

bool has_valid_threshold(const fire_protection::rules::Rule& rule) {
    if (rule.condition == "between") {
        return std::isfinite(rule.min_value) && std::isfinite(rule.max_value) &&
               rule.min_value <= rule.max_value;
    }
    return std::isfinite(rule.limit_value);
}

} // namespace

namespace fire_protection {
namespace rules {

bool RuleEngine::load_rules_from_json(const std::string& json_text,
                                      std::string& standard,
                                      std::string& edition,
                                      std::vector<Rule>& rules,
                                      std::string& error) {
    standard.clear();
    edition.clear();
    rules.clear();
    error.clear();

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

    const std::string parsed_standard = get_string(root, "standard", "");
    const std::string parsed_edition = get_string(root, "edition", "");
    if (parsed_standard.empty() || parsed_edition.empty()) {
        error = "Rule-set JSON needs non-empty 'standard' and 'edition' values.";
        return false;
    }

    const auto arr = root.find("rules");
    if (arr == root.end() || !arr->is_array() || arr->empty()) {
        error = "Rule-set JSON needs a non-empty 'rules' array.";
        return false;
    }

    std::vector<Rule> parsed_rules;
    parsed_rules.reserve(arr->size());
    std::unordered_set<std::string> rule_ids;
    rule_ids.reserve(arr->size() * 2);
    for (const auto& r : *arr) {
        if (!r.is_object()) {
            error = "Every entry in 'rules' must be an object.";
            return false;
        }

        Rule rule;
        rule.id = get_string(r, "id", "");
        rule.category = get_string(r, "category", "");
        rule.description = get_string(r, "description", "");
        rule.parameter = get_string(r, "parameter", "");
        rule.unit = get_string(r, "unit", "");
        rule.severity = get_string(r, "severity", "");
        if (rule.id.empty() || rule.parameter.empty()) {
            error = "Every rule needs non-empty 'id' and 'parameter' values.";
            return false;
        }
        if (!rule_ids.insert(rule.id).second) {
            error = "Duplicate rule id: " + rule.id;
            return false;
        }

        const auto condition_it = r.find("condition");
        const auto operator_it = r.find("operator");
        if (condition_it != r.end() && operator_it != r.end() &&
            (!condition_it->is_string() || !operator_it->is_string() ||
             condition_it->get<std::string>() != operator_it->get<std::string>())) {
            error = "Rule '" + rule.id + "' has conflicting 'condition' and 'operator' fields.";
            return false;
        }
        const json* condition_value = condition_it != r.end()
            ? &*condition_it
            : (operator_it != r.end() ? &*operator_it : nullptr);
        if (condition_value == nullptr || !condition_value->is_string()) {
            error = "Rule '" + rule.id + "' needs a string 'condition' or 'operator'.";
            return false;
        }
        rule.condition = condition_value->get<std::string>();
        if (!is_supported_condition(rule.condition)) {
            error = "Rule '" + rule.id + "' has unsupported condition '" +
                    rule.condition + "'.";
            return false;
        }

        if (rule.condition == "between") {
            const auto min_it = r.find("min_value");
            const auto max_it = r.find("max_value");
            const json* min_json = min_it != r.end() ? &*min_it : nullptr;
            const json* max_json = max_it != r.end() ? &*max_it : nullptr;
            if (!read_numeric_value(min_json, rule.min_value) ||
                !read_numeric_value(max_json, rule.max_value) ||
                rule.min_value > rule.max_value) {
                error = "Rule '" + rule.id + "' needs finite, ordered min_value and max_value.";
                return false;
            }
        } else {
            const auto limit_it = r.find("limit_value");
            const auto value_it = r.find("value");
            const bool allow_boolean = rule.condition == "==";
            if (limit_it != r.end() && value_it != r.end()) {
                double alias_value = 0.0;
                if (!read_numeric_value(&*limit_it, rule.limit_value, allow_boolean) ||
                    !read_numeric_value(&*value_it, alias_value, allow_boolean) ||
                    rule.limit_value != alias_value) {
                    error = "Rule '" + rule.id + "' has invalid or conflicting 'limit_value'/'value' fields.";
                    return false;
                }
            } else {
                const json* limit_json = limit_it != r.end()
                    ? &*limit_it
                    : (value_it != r.end() ? &*value_it : nullptr);
                if (!read_numeric_value(limit_json, rule.limit_value, allow_boolean)) {
                    error = "Rule '" + rule.id + "' needs a finite numeric or boolean limit_value/value.";
                    return false;
                }
            }
        }
        parsed_rules.push_back(std::move(rule));
    }

    standard = parsed_standard;
    edition = parsed_edition;
    rules = std::move(parsed_rules);
    return true;
}

RuleEvaluation RuleEngine::evaluate_rule(const Rule& rule, double actual_value) {
    RuleEvaluation ev;
    ev.rule = rule;
    ev.actual_value = actual_value;

    if (!std::isfinite(actual_value)) {
        ev.message = "Rule '" + rule.id + "' not evaluated (actual value is non-finite).";
        return ev;
    }
    if (!is_supported_condition(rule.condition)) {
        ev.message = "Unsupported condition: " + rule.condition;
        return ev;
    }
    if (!has_valid_threshold(rule)) {
        ev.message = "Rule '" + rule.id + "' not evaluated (invalid threshold data).";
        return ev;
    }

    ev.evaluated = true;
    if (rule.condition == "<=") {
        ev.is_compliant = (actual_value <= rule.limit_value);
    } else if (rule.condition == ">=") {
        ev.is_compliant = (actual_value >= rule.limit_value);
    } else if (rule.condition == "==") {
        ev.is_compliant = (actual_value == rule.limit_value);
    } else if (rule.condition == "between") {
        ev.is_compliant = (actual_value >= rule.min_value && actual_value <= rule.max_value);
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
        if (!ev.evaluated) {
            ++result.rules_not_applicable;
            continue;
        }
        ++result.rules_evaluated;
        if (ev.is_compliant) ++result.rules_passed;
        else ++result.rules_failed;
    }

    result.all_compliant = result.rules_evaluated > 0 &&
                           result.rules_failed == 0 &&
                           result.rules_not_applicable == 0;
    return result;
}

} // namespace rules
} // namespace fire_protection