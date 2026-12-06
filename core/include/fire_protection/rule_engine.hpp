#ifndef FIRE_PROTECTION_RULE_ENGINE_HPP
#define FIRE_PROTECTION_RULE_ENGINE_HPP

#include "fire_protection/c_api.h"

#include <string>
#include <vector>

namespace fire_protection {
namespace rules {

// A single seeded rule loaded from a standard rule-set JSON file
// (e.g. core/rules/nfpa13_2022.json).
struct Rule {
    std::string id;
    std::string category;
    std::string description;
    std::string parameter;
    std::string condition;   // "<=", ">=", "between", "=="
    double limit_value{0.0}; // `value` boolean literals map to 1.0 / 0.0 for equality
    double min_value{0.0};   // used when condition == "between"
    double max_value{0.0};
    std::string unit;
    std::string severity;    // "Error" | "Critical" | "Warning"
};

// Outcome of evaluating one rule against a design parameter value.
struct RuleEvaluation {
    Rule rule;
    double actual_value{0.0};
    bool is_compliant{false};
    bool evaluated{false};        // false for missing inputs or invalid rule/value data.
    std::string message;          // Human-readable pass/fail description.
};

// Aggregate result for a full standard evaluation.
struct StandardEvaluation {
    std::string standard;
    std::string edition;
    std::vector<RuleEvaluation> evaluations;
    int rules_evaluated{0};
    int rules_passed{0};
    int rules_failed{0};
    int rules_not_applicable{0};
    bool all_compliant{false}; // true only if every rule was evaluated and passed
};

class FP_API RuleEngine {
public:
    RuleEngine() = default;

    // Parse a rule-set JSON document (the format of core/rules/*.json).
    // Returns false and populates 'error' if the document is malformed.
    static bool load_rules_from_json(const std::string& json_text,
                                     std::string& standard,
                                     std::string& edition,
                                     std::vector<Rule>& rules,
                                     std::string& error);

    // Evaluate a single rule against a parameter value.
    static RuleEvaluation evaluate_rule(const Rule& rule, double actual_value);

    // Evaluate every rule against the supplied parameter map
    // (parameter name -> value). Rules whose parameter is absent are marked
    // not-evaluated rather than failed.
    static StandardEvaluation evaluate_standard(const std::vector<Rule>& rules,
                                                const std::string& standard,
                                                const std::string& edition,
                                                const std::vector<std::pair<std::string, double>>& parameters);
};

} // namespace rules
} // namespace fire_protection

#endif // FIRE_PROTECTION_RULE_ENGINE_HPP
