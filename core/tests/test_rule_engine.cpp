#include "fire_protection/rule_engine.hpp"

#include "nlohmann/json.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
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
    expect_true(!result.all_compliant,
                "unevaluated required rules cannot be reported as fully compliant");
}

void test_non_finite_actual_value_is_not_reported_as_a_pass() {
    std::string standard, edition, error;
    std::vector<Rule> rules;
    const bool loaded = RuleEngine::load_rules_from_json(
        kNFPA13Json, standard, edition, rules, error);
    expect_true(loaded, "rule set loads for non-finite input test");
    if (!loaded || rules.empty()) return;

    const auto result = RuleEngine::evaluate_standard(
        rules, standard, edition,
        {{"coverage_area_sqft", std::numeric_limits<double>::quiet_NaN()}});
    expect_true(result.rules_evaluated == 0 && result.rules_passed == 0 &&
                    result.rules_failed == 0,
                "non-finite actual value is not counted as an evaluated pass or failure");
    expect_true(result.rules_not_applicable == static_cast<int>(rules.size()),
                "non-finite and missing values are reported as not applicable");
    expect_true(!result.all_compliant,
                "non-finite or missing inputs cannot result in full compliance");
}

void test_malformed_json_rejected() {
    std::string standard, edition, error;
    std::vector<Rule> rules;
    bool ok = RuleEngine::load_rules_from_json("{ not valid ", standard, edition, rules, error);
    expect_true(!ok, "malformed rule JSON is rejected");
    expect_true(!error.empty(), "error message populated");
}

std::string read_rule_file(const std::string& path) {
    std::ifstream file(path);
    if (!file) return {};
    std::ostringstream contents;
    contents << file.rdbuf();
    return contents.str();
}

void test_repository_rule_sets_load_with_their_declared_schema() {
    const std::vector<std::string> rule_files = {
        "core/rules/bs9251_2021.json",
        "core/rules/en12845_2020.json",
        "core/rules/nfpa13_2019.json",
        "core/rules/nfpa13_2022.json",
        "core/rules/nfpa13_storage_2022.json",
        "core/rules/nfpa72_2022.json",
    };

    for (const std::string& path : rule_files) {
        const std::string json_text = read_rule_file(path);
        expect_true(!json_text.empty(), "rule-set file is readable: " + path);
        if (json_text.empty()) continue;

        std::string standard, edition, error;
        std::vector<Rule> rules;
        const bool loaded = RuleEngine::load_rules_from_json(
            json_text, standard, edition, rules, error);
        expect_true(loaded, "repository rule-set schema loads: " + path);
        if (loaded) {
            expect_true(!standard.empty() && !edition.empty() && !rules.empty(),
                        "repository rule-set metadata and rules are populated: " + path);
            for (const Rule& rule : rules) {
                expect_true(!rule.parameter.empty() &&
                            (rule.condition == "<=" || rule.condition == ">=" ||
                             rule.condition == "between" || rule.condition == "=="),
                            "loaded rule has a supported parameter/operator: " + rule.id);
            }
        }
    }
}

void test_invalid_rule_schema_fails_without_partial_output() {
    std::string standard = "stale standard";
    std::string edition = "stale edition";
    std::string error;
    std::vector<Rule> rules = {{"stale", "", "", "", "<=", 1.0}};
    const std::string unsupported_operator = R"({
      "standard":"Test Standard",
      "edition":"1",
      "rules":[{"id":"TEST-1","parameter":"value","operator":"!=" ,"value":1}]
    })";

    const bool loaded = RuleEngine::load_rules_from_json(
        unsupported_operator, standard, edition, rules, error);
    expect_true(!loaded, "unsupported rule operator is rejected while loading");
    expect_true(!error.empty(), "unsupported operator returns an error message");
    expect_true(standard.empty() && edition.empty() && rules.empty(),
                "failed rule load does not leave stale or partial output");

    const std::string boolean_ordering = R"({
      "standard":"Test Standard",
      "edition":"1",
      "rules":[{"id":"TEST-2","parameter":"flag","operator":">=","value":true}]
    })";
    const bool boolean_loaded = RuleEngine::load_rules_from_json(
        boolean_ordering, standard, edition, rules, error);
    expect_true(!boolean_loaded,
                "boolean rule values are rejected for non-equality operators");
    expect_true(standard.empty() && edition.empty() && rules.empty(),
                "invalid boolean rule load also leaves no partial output");

    const std::string conflicting_operators = R"({
      "standard":"Test Standard",
      "edition":"1",
      "rules":[{"id":"TEST-3","parameter":"value","condition":">=","operator":"<=","limit_value":12}]
    })";
    const bool conflicting_operators_loaded = RuleEngine::load_rules_from_json(
        conflicting_operators, standard, edition, rules, error);
    expect_true(!conflicting_operators_loaded,
                "conflicting condition/operator aliases are rejected");

    const std::string conflicting_limits = R"({
      "standard":"Test Standard",
      "edition":"1",
      "rules":[{"id":"TEST-4","parameter":"value","operator":">=","limit_value":12,"value":11}]
    })";
    const bool conflicting_limits_loaded = RuleEngine::load_rules_from_json(
        conflicting_limits, standard, edition, rules, error);
    expect_true(!conflicting_limits_loaded,
                "conflicting limit_value/value aliases are rejected");

    const std::string duplicate_ids = R"({
      "standard":"Test Standard",
      "edition":"1",
      "rules":[
        {"id":"DUPLICATE","parameter":"first","operator":"<=","value":1},
        {"id":"DUPLICATE","parameter":"second","operator":"<=","value":2}
      ]
    })";
    const bool duplicate_ids_loaded = RuleEngine::load_rules_from_json(
        duplicate_ids, standard, edition, rules, error);
    expect_true(!duplicate_ids_loaded, "duplicate rule identifiers are rejected");
}

void test_storage_rule_discriminator_and_boolean_equality() {
    const std::string json_text = read_rule_file("core/rules/nfpa13_storage_2022.json");
    if (json_text.empty()) {
        expect_true(false, "NFPA 13 storage rule file is readable");
        return;
    }

    std::string standard, edition, error;
    std::vector<Rule> rules;
    const bool loaded = RuleEngine::load_rules_from_json(json_text, standard, edition, rules, error);
    expect_true(loaded, "NFPA 13 storage rule set loads");
    if (!loaded) {
        std::cerr << "  error: " << error << "\n";
        return;
    }

    const auto head_count_rule = std::find_if(rules.begin(), rules.end(), [](const Rule& rule) {
        return rule.id == "NFPA13-STORAGE-R02";
    });
    expect_true(head_count_rule != rules.end(), "storage head-count discriminator exists");
    if (head_count_rule != rules.end()) {
        expect_true(head_count_rule->parameter == "esfr_min_design_heads" &&
                    head_count_rule->condition == ">=" &&
                    head_count_rule->limit_value == 12.0,
                    "storage rule parameter, operator and threshold map from the JSON schema");

        const std::string report_text = read_rule_file(
            "benchmark/storage_discriminator_test_report.json");
        expect_true(!report_text.empty(), "storage discriminator report is readable");
        if (!report_text.empty()) {
            try {
                const nlohmann::json report = nlohmann::json::parse(report_text);
                expect_true(report.at("status").get<std::string>() == "PASSED",
                            "storage report status reflects a regression test result");
                const auto& evidence = report.at("evidence");
                expect_true(evidence.at("test_source").get<std::string>() ==
                                "core/tests/test_rule_engine.cpp::test_storage_rule_discriminator_and_boolean_equality" &&
                            evidence.at("test_target").get<std::string>() == "TestRuleEngine" &&
                            evidence.at("implementation").get<std::string>() ==
                                "core/src/rule_engine.cpp::RuleEngine",
                            "storage report identifies the test and implementation that exercise it");
                expect_true(report.at("target_rule").at("id").get<std::string>() ==
                                head_count_rule->id &&
                            report.at("target_rule").at("parameter").get<std::string>() ==
                                head_count_rule->parameter &&
                            report.at("target_rule").at("operator").get<std::string>() ==
                                head_count_rule->condition &&
                            report.at("target_rule").at("threshold").get<double>() ==
                                head_count_rule->limit_value,
                            "storage report target matches the loaded repository rule");

                const auto& cases = report.at("cases");
                expect_true(cases.is_array() && cases.size() == 2,
                            "storage report contains two explicit discriminator cases");
                if (cases.is_array() && cases.size() == 2) {
                    const double expected_inputs[] = {11.0, 12.0};
                    for (std::size_t index = 0; index < cases.size(); ++index) {
                        const auto& scenario = cases.at(index);
                        const double input_value = scenario.at("input_value").get<double>();
                        expect_true(input_value == expected_inputs[index],
                                    "storage report case input is the expected threshold boundary");

                        const StandardEvaluation evaluation = RuleEngine::evaluate_standard(
                            rules, standard, edition,
                            {{head_count_rule->parameter, input_value}});
                        const auto evaluated_rule = std::find_if(
                            evaluation.evaluations.begin(), evaluation.evaluations.end(),
                            [&](const RuleEvaluation& item) {
                                return item.rule.id == head_count_rule->id;
                            });
                        expect_true(evaluated_rule != evaluation.evaluations.end() &&
                                    evaluated_rule->evaluated,
                                    "storage discriminator rule is evaluated by the native engine");
                        if (evaluated_rule != evaluation.evaluations.end()) {
                            expect_true(evaluated_rule->is_compliant ==
                                            scenario.at("target_rule_compliant").get<bool>(),
                                        "storage report compliance matches native rule evaluation");
                        }
                        expect_true(evaluation.rules_evaluated ==
                                        scenario.at("rules_evaluated").get<int>() &&
                                    evaluation.rules_passed ==
                                        scenario.at("rules_passed").get<int>() &&
                                    evaluation.rules_failed ==
                                        scenario.at("rules_failed").get<int>() &&
                                    evaluation.rules_not_applicable ==
                                        scenario.at("rules_not_applicable").get<int>() &&
                                    evaluation.all_compliant ==
                                        scenario.at("all_rules_compliant").get<bool>(),
                                    "storage report aggregate counts match native evaluation");
                    }
                }
            } catch (const nlohmann::json::exception& exception) {
                expect_true(false, std::string("storage report schema is valid: ") + exception.what());
            }
        }
    }

    const auto boolean_rule = std::find_if(rules.begin(), rules.end(), [](const Rule& rule) {
        return rule.id == "NFPA13-STORAGE-R13";
    });
    expect_true(boolean_rule != rules.end(), "storage boolean rule exists");
    if (boolean_rule != rules.end()) {
        const RuleEvaluation true_value = RuleEngine::evaluate_rule(*boolean_rule, 1.0);
        const RuleEvaluation false_value = RuleEngine::evaluate_rule(*boolean_rule, 0.0);
        expect_true(true_value.evaluated && true_value.is_compliant,
                    "boolean equality rule accepts true encoded as one");
        expect_true(false_value.evaluated && !false_value.is_compliant,
                    "boolean equality rule rejects false encoded as zero");

        Rule invalid_threshold_rule = *boolean_rule;
        invalid_threshold_rule.limit_value = std::numeric_limits<double>::infinity();
        const RuleEvaluation invalid_threshold = RuleEngine::evaluate_rule(
            invalid_threshold_rule, 1.0);
        expect_true(!invalid_threshold.evaluated,
                    "non-finite rule thresholds are not treated as evaluable");
    }
}

} // namespace

int main() {
    std::cout << "--- Rule Engine Tests (NFPA 13 seeded rules) ---\n";
    test_load_rules();
    test_evaluate_standard();
    test_missing_parameter_not_failed();
    test_non_finite_actual_value_is_not_reported_as_a_pass();
    test_malformed_json_rejected();
    test_repository_rule_sets_load_with_their_declared_schema();
    test_invalid_rule_schema_fails_without_partial_output();
    test_storage_rule_discriminator_and_boolean_equality();
    if (failures) { std::cerr << failures << " rule engine test(s) FAILED.\n"; return 1; }
    std::cout << "All rule engine tests passed.\n";
    return 0;
}
