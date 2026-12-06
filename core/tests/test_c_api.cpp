#include "fire_protection/c_api.h"

// Regression suite for the versioned C ABI. These tests exist because the
// previous interop layer was both fabricated (canned results) and unsafe
// (an ill-formed UTF-8 byte in the input killed the process with
// STATUS_STACK_BUFFER_OVERRUN / 0xC0000409 instead of returning an error).

#include <cstring>
#include <iostream>
#include <string>

namespace {

int failures = 0;

void expect_true(bool cond, const std::string& label) {
    if (!cond) { std::cerr << "[FAIL] " << label << "\n"; ++failures; return; }
    std::cout << "[PASS] " << label << "\n";
}
void expect_contains(const std::string& haystack, const std::string& needle,
                     const std::string& label) {
    if (haystack.find(needle) == std::string::npos) {
        std::cerr << "[FAIL] " << label << ": '" << needle << "' not in: "
                  << haystack.substr(0, 200) << "\n";
        ++failures;
        return;
    }
    std::cout << "[PASS] " << label << "\n";
}

// RAII wrapper so a forgotten fp_free_string shows up as a leak, not a mystery.
struct FpString {
    const char* p{nullptr};
    explicit FpString(const char* raw) : p(raw) {}
    ~FpString() { fp_free_string(p); }
    std::string str() const { return p ? std::string(p) : std::string(); }
};

void test_abi_version_contract() {
    expect_true(fp_abi_version() == FP_ABI_VERSION,
                "loaded library reports the header's ABI version");
    const std::string v = fp_abi_version_string();
    expect_true(!v.empty(), "version string is non-empty");
    expect_contains(v, "abi2", "version string names the ABI revision");
}

void test_abi_mismatch_is_rejected() {
    FpString r(fp_solve_hydraulic_network_json(
        "{\"abi_version\":99,\"nodes\":[],\"pipes\":[]}"));
    const std::string s = r.str();
    expect_contains(s, "\"success\":false", "mismatched abi_version fails");
    expect_contains(s, "ABI version mismatch", "mismatch names the reason");
}

void test_hydraulics_reads_actual_input() {
    // The old stub returned canned numbers for ANY input. Two different networks
    // must now produce two different total flows.
    const char* one = "{\"nodes\":[{\"id\":\"SRC\",\"is_source\":true},"
                      "{\"id\":\"N1\",\"k_factor\":5.6,\"min_pressure_psi\":7}],"
                      "\"pipes\":[{\"id\":\"P1\",\"start\":\"SRC\",\"end\":\"N1\","
                      "\"diameter_inch\":2.067,\"length_ft\":50}]}";
    const char* two = "{\"nodes\":[{\"id\":\"SRC\",\"is_source\":true},"
                      "{\"id\":\"N1\",\"k_factor\":5.6,\"min_pressure_psi\":7},"
                      "{\"id\":\"N2\",\"k_factor\":5.6,\"min_pressure_psi\":7}],"
                      "\"pipes\":[{\"id\":\"P1\",\"start\":\"SRC\",\"end\":\"N1\","
                      "\"diameter_inch\":2.067,\"length_ft\":50},"
                      "{\"id\":\"P2\",\"start\":\"N1\",\"end\":\"N2\","
                      "\"diameter_inch\":1.38,\"length_ft\":12}]}";
    FpString a(fp_solve_hydraulic_network_json(one));
    FpString b(fp_solve_hydraulic_network_json(two));
    const std::string sa = a.str(), sb = b.str();
    expect_contains(sa, "\"success\":true", "single-sprinkler solve succeeds");
    expect_contains(sb, "\"success\":true", "two-sprinkler solve succeeds");
    expect_true(sa != sb, "different networks yield different results (input is honoured)");
}

void test_numeric_precision_is_preserved() {
    // The old serialiser used 6 significant digits (1234.56789 -> "1234.57").
    FpString r(fp_calculate_battery_capacity_json(
        "{\"standby_current_a\":0.200,\"standby_hours\":24,\"alarm_current_a\":1.0,"
        "\"alarm_minutes\":5,\"safety_margin\":1.20}"));
    const std::string s = r.str();
    expect_contains(s, "5.86", "battery capacity present");
    // 4.8 Ah must not be rounded to 4.8xxxx with lost digits.
    expect_contains(s, "4.8000", "standby Ah emitted with full precision");
}

void test_malformed_utf8_does_not_kill_the_process() {
    // This is the regression that matters most: an invalid UTF-8 byte used to
    // produce a parse error whose message contained the raw invalid bytes, and
    // re-serialising that message threw INSIDE the catch handler, which escaped
    // every guard and fail-fasted the whole process (0xC0000409).
    std::string bad = "{\"circuit_id\":\"x";
    bad.push_back(static_cast<char>(0xED));
    bad.push_back(static_cast<char>(0xA0));
    bad.push_back(static_cast<char>(0xBD));
    bad += "y\",\"nominal_voltage\":24,\"wire_resistance_per_1000ft\":3.07}";
    FpString r(fp_calculate_nac_voltage_drop_json(bad.c_str()));
    const std::string s = r.str();
    expect_true(!s.empty(), "malformed UTF-8 returns a document instead of crashing");
    expect_contains(s, "\"success\":false", "malformed UTF-8 reports failure");
}

void test_valid_utf8_round_trips() {
    std::string j = "{\"circuit_id\":\"caf";
    j.push_back(static_cast<char>(0xC3));
    j.push_back(static_cast<char>(0xA9));
    j += "\",\"nominal_voltage\":24,\"wire_resistance_per_1000ft\":3.07}";
    FpString r(fp_calculate_nac_voltage_drop_json(j.c_str()));
    const std::string s = r.str();
    expect_contains(s, "\"success\":true", "valid UTF-8 accepted");
    expect_contains(s, "caf", "valid UTF-8 preserved in output");
}

void test_null_and_malformed_inputs_are_safe() {
    FpString a(fp_solve_hydraulic_network_json(nullptr));
    expect_contains(a.str(), "Null input JSON", "null input reported");

    FpString b(fp_solve_hydraulic_network_json("{ not json "));
    expect_contains(b.str(), "\"success\":false", "malformed JSON reported");

    FpString c(fp_solve_hydraulic_network_json("{}\n"));
    expect_contains(c.str(), "Missing 'nodes'", "missing nodes array reported");

    FpString d(fp_solve_hydraulic_network_json("{\"nodes\":\"nope\",\"pipes\":[]}"));
    expect_contains(d.str(), "\"success\":false", "wrong-typed nodes reported");

    fp_free_string(nullptr);   // must be a no-op, not a crash
    std::cout << "[PASS] fp_free_string(nullptr) is a no-op\n";
}

void test_pump_operating_point_endpoint() {
    const char* input =
        "{\"rated_flow_gpm\":1500,\"rated_pressure_psi\":100,"
        "\"shutoff_pressure_ratio\":1.20,\"pressure_ratio_at_150_percent\":0.72,"
        "\"nodes\":[{\"id\":\"SRC\",\"is_source\":true},"
        "{\"id\":\"N1\",\"elevation_ft\":10,\"k_factor\":5.6,\"min_pressure_psi\":7}],"
        "\"pipes\":[{\"id\":\"P1\",\"start\":\"SRC\",\"end\":\"N1\","
        "\"diameter_inch\":2.067,\"length_ft\":50}]}";
    FpString r(fp_calculate_pump_operating_point_json(input));
    const std::string s = r.str();
    expect_contains(s, "\"success\":true", "pump operating point converged");
    expect_contains(s, "nfpa20_envelope", "NFPA 20 envelope is reported");
    expect_contains(s, "\"is_compliant\":true", "1.20/0.72 curve complies");
    expect_contains(s, "operating_flow_gpm", "operating flow reported");
}

void test_pump_endpoint_rejects_invalid_curve() {
    const char* input =
        "{\"rated_flow_gpm\":1500,\"rated_pressure_psi\":100,"
        "\"shutoff_pressure_ratio\":0.8,\"pressure_ratio_at_150_percent\":0.72,"
        "\"nodes\":[{\"id\":\"SRC\",\"is_source\":true}],"
        "\"pipes\":[]}";
    FpString r(fp_calculate_pump_operating_point_json(input));
    expect_contains(r.str(), "\"success\":false",
                    "a rising (non-physical) pump curve is rejected");
}

} // namespace

int main() {
    std::cout << "--- C ABI Contract Tests (v2) ---\n";
    test_abi_version_contract();
    test_abi_mismatch_is_rejected();
    test_hydraulics_reads_actual_input();
    test_numeric_precision_is_preserved();
    test_malformed_utf8_does_not_kill_the_process();
    test_valid_utf8_round_trips();
    test_null_and_malformed_inputs_are_safe();
    test_pump_operating_point_endpoint();
    test_pump_endpoint_rejects_invalid_curve();
    if (failures) { std::cerr << failures << " C ABI test(s) FAILED.\n"; return 1; }
    std::cout << "All C ABI tests passed.\n";
    return 0;
}
