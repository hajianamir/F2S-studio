#include "fire_protection/rule_engine.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace fire_protection::rules;

namespace {

int failures = 0;
void expect_true(bool cond, const std::string& label) {
    if (!cond) { std::cerr << "[FAIL] " << label << "\n"; ++failures; return; }
    std::cout << "[PASS] " << label << "\n";
}

// Embedded subset of core/rules/nfpa13_2022.json (exact schema).
const char* kNFPA13Json = R"({
  "standard": "NFPA 13",
  "edition": "2022",
  "rules": [
    { "id": "NFPA13-2022-8.6.2.1", "category": "Sprinkler Spacing",
      "description": "Max coverage area per sprinkler for light hazard shall not exceed 225 sq ft.",
      "parameter": "coverage_area_sqft", "condition": "<=", "limit_value": 225.0,
      "unit": "sq ft", "severity": "Error" },
    { "id": "NFPA13-2022-10.2.1", "category": "Hydraulic Pressure",
      "description": "Minimum operating pressure for any sprinkler shall not be less than 7 psi.",
      "parameter": "min_sprinkler_pressure_psi", "condition": ">=", "limit_value": 7.0,
      "unit": "psi", "severity": "Critical" },
    { "id": "NFPA13-2022-8.6.4.1", "category": "Deflector Distance",
      "description": "Deflector to ceiling distance shall be between 1 in and 12 in.",
      "parameter": "deflector_distance_inches", "condition": "between",
      "min_value": 1.0, "max_value": 12.0, "unit": "in", "severity": "Error" }
  ]
})";

void test_load_rules() {
    std::string standard, edition, error;
    std::vector<Rule> rules;
    bool ok = RuleEngine::load_rules_from_json(kNFPA13Json, standard, edition, rules, error);
    expect_true(ok, "load_rules_from_json parses the NFPA 13 rule set");
    if (!ok) { std::cerr << "  error: " << error << "\n"; return; }
    expect_true(standard == "NFPA 13", "standard name parsed");
    expect_true(edition == "2022", "edition parsed");
    expect_true(rules.size() == 3, "three rules loaded (got " + std::to_string(rules.size()) + ")");
    expect_true(rules[0].id == "NFPA13-2022-8.6.2.1", "first rule id");
    expect_true(rules[0].condition == "<=", "first rule condition");
    expect_true(rules[0].limit_value == 225.0, "first rule limit");
}

void test_evaluate_standard() {
    std::string standard, edition, error;
    std::vector<Rule> rules;
    (void)RuleEngine::load_rules_from_json(kNFPA13Json, standard, edition, rules, error);

    // All parameters supplied and compliant.
    std::vector<std::pair<std::string,double>> params = {
        {"coverage_area_sqft", 200.0},          // <= 225 -> pass
        {"min_sprinkler_pressure_psi", 7.5},    // >= 7   -> pass
        {"deflector_distance_inches", 6.0}      // between 1..12 -> pass
    };
    auto result = RuleEngine::evaluate_standard(rules, standard, edition, params);
    expect_true(result.rules_evaluated == 3, "all three rules evaluated");
    expect_true(result.rules_failed == 0, "no failures on compliant design");
    expect_true(result.all_compliant, "all_compliant true");

    // Non-compliant coverage area must fail.
    std::vector<std::pair<std::string,double>> bad = {
        {"coverage_area_sqft", 300.0},          // > 225 -> FAIL
        {"min_sprinkler_pressure_psi", 7.5},
        {"deflector_distance_inches", 6.0}
    };
    auto r2 = RuleEngine::evaluate_standard(rules, standard, edition, bad);
    expect_true(r2.rules_failed == 1, "over-area design fails one rule");
    expect_true(!r2.all_compliant, "all_compliant false when a rule fails");
    expect_true(!r2.evaluations[0].is_compliant, "coverage rule marked non-compliant");

    // A between-rule outside the range must fail.
    std::vector<std::pair<std::string,double>> outOfRange = {
        {"coverage_area_sqft", 200.0},
        {"min_sprinkler_pressure_psi", 7.5},
        {"deflector_distance_inches", 15.0}     // > 12 -> FAIL
    };
    auto r3 = RuleEngine::evaluate_standard(rules, standard, edition, outOfRange);
    expect_true(r3.rules_failed == 1, "deflector out of range fails");
    expect_true(!r3.evaluations[2].is_compliant, "deflector rule marked non-compliant");
}

void test_missing_parameter_not_failed() {
    std::string standard, edition, error;
    std::vector<Rule> rules;
    (void)RuleEngine::load_rules_from_json(kNFPA13Json, standard, edition, rules, error);

    // Only supply one parameter; the others must be "not evaluated", not failed.
    std::vector<std::pair<std::string,double>> partial = {
        {"coverage_area_sqft", 200.0}
    };
    auto result = RuleEngine::evaluate_standard(rules, standard, edition, partial);
    expect_true(result.rules_evaluated == 1, "one rule evaluated");
    expect_true(result.rules_not_applicable == 2, "two rules not applicable");
    expect_true(result.rules_failed == 0, "missing params are not failures");
}

void test_malformed_json_rejected() {
    std::string standard, edition, error;
    std::vector<Rule> rules;
    bool ok = RuleEngine::load_rules_from_json("{ not valid ", standard, edition, rules, error);
    expect_true(!ok, "malformed rule JSON is rejected");
    expect_true(!error.empty(), "error message populated");
}

} // namespace

int main() {
    std::cout << "--- Rule Engine Tests (NFPA 13 seeded rules) ---\n";
    test_load_rules();
    test_evaluate_standard();
    test_missing_parameter_not_failed();
    test_malformed_json_rejected();
    if (failures) { std::cerr << failures << " rule engine test(s) FAILED.\n"; return 1; }
    std::cout << "All rule engine tests passed.\n";
    return 0;
}
