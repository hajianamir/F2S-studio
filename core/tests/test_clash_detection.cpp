#include "fire_protection/clash_detection.hpp"

#include <cmath>
#include <iostream>

using namespace fire_protection::clash;

namespace {

void expect_near(double actual, double expected, const std::string& label, double tol = 1e-6) {
    if (std::abs(actual - expected) > tol) {
        std::cerr << "[FAIL] " << label << ": expected " << expected << ", got " << actual << "\n";
        std::exit(1);
    }
    std::cout << "[PASS] " << label << " = " << actual << "\n";
}

void expect_true(bool cond, const std::string& label) {
    if (!cond) { std::cerr << "[FAIL] " << label << "\n"; std::exit(1); }
    std::cout << "[PASS] " << label << "\n";
}

// Repo regression case: P101 (FIRE) vs D201 (HVAC) overlap = 5 * 0.5 * 0.5 = 1.25 cu ft.
void test_real_interference_volume() {
    MepElement pipe = {"P101", "FIRE", {0, 0, 0, 10, 1, 1}};
    MepElement duct = {"D201", "HVAC", {5, 0.5, 0.5, 15, 3, 3}};
    MepElement beam = {"B301", "STRUCTURAL", {20, 0, 0, 30, 2, 2}};

    ClashStats stats;
    auto clashes = ClashEngine::detect_clashes({pipe}, {duct, beam}, 0.1, false, &stats);
    expect_true(clashes.size() == 1, "exactly one cross-discipline clash");
    expect_true(clashes[0].fire_element_id == "P101", "fire element id");
    expect_true(clashes[0].mep_element_id == "D201", "mep element id");
    // The interference volume must be the TRUE overlap (1.25 cu ft), not a constant.
    expect_near(clashes[0].interference_volume_cuft, 1.25, "true interference volume (cu ft)");
    expect_true(clashes[0].is_hard_clash, "hard clash when volume > 0");
    // The BVH broad phase must actually have been used.
    expect_true(stats.candidate_pairs_tested > 0, "BVH candidate pairs tested > 0");
    expect_true(stats.candidate_pairs_tested <= 2, "BVH prunes the beam (candidates <= 2)");
}

// Interference volume scales with geometry (no constant 0.05).
void test_volume_scales() {
    MepElement pipe = {"P", "FIRE", {0, 0, 0, 1, 1, 1}};
    MepElement big = {"BIG", "HVAC", {0, 0, 0, 1, 1, 1}};      // 1x1x1 = 1.0
    MepElement sliver = {"SLIV", "HVAC", {0, 0, 0, 0.01, 1, 1}}; // 0.01x1x1 = 0.01

    auto r1 = ClashEngine::detect_clashes({pipe}, {big}, 0.0);
    auto r2 = ClashEngine::detect_clashes({pipe}, {sliver}, 0.0);
    expect_true(r1.size() == 1 && r2.size() == 1, "both overlap cases detected");
    expect_near(r1[0].interference_volume_cuft, 1.0, "1x1x1 overlap volume");
    expect_near(r2[0].interference_volume_cuft, 0.01, "sliver overlap volume");
}

// Clearance tolerance catches a soft clash (gap <= tolerance) as non-hard.
void test_clearance_tolerance_soft_clash() {
    // 0.05 ft gap between the fire pipe and a duct.
    MepElement pipe = {"P", "FIRE", {0, 0, 0, 10, 1, 1}};
    MepElement duct = {"D", "HVAC", {10.05, 0, 0, 20, 1, 1}};

    // With a 0.1 ft tolerance the boxes are within clearance -> soft clash (volume 0).
    auto soft = ClashEngine::detect_clashes({pipe}, {duct}, 0.1);
    expect_true(soft.size() == 1, "soft clash detected within tolerance");
    expect_near(soft[0].interference_volume_cuft, 0.0, "soft clash volume = 0");
    expect_true(!soft[0].is_hard_clash, "soft clash is not hard");

    // With zero tolerance there is no clash at all.
    auto none = ClashEngine::detect_clashes({pipe}, {duct}, 0.0);
    expect_true(none.empty(), "no clash with zero tolerance across the gap");
}

// Same-discipline checking is opt-in.
void test_same_discipline_flag() {
    MepElement p1 = {"P1", "FIRE", {0, 0, 0, 5, 1, 1}};
    MepElement p2 = {"P2", "FIRE", {2, 0, 0, 8, 1, 1}};   // overlaps P1

    auto cross_only = ClashEngine::detect_clashes({p1}, {p2}, 0.0, false);
    expect_true(cross_only.empty(), "same discipline skipped by default");

    auto all = ClashEngine::detect_clashes({p1}, {p2}, 0.0, true);
    expect_true(all.size() == 1, "same discipline reported when enabled");
    expect_near(all[0].interference_volume_cuft, 3.0, "FIRE-FIRE overlap volume = 3");
}

} // namespace

int main() {
    std::cout << "--- MEP Clash Detection Tests (BVH + true volumes) ---\n";
    test_real_interference_volume();
    test_volume_scales();
    test_clearance_tolerance_soft_clash();
    test_same_discipline_flag();
    std::cout << "All clash detection tests passed.\n";
    return 0;
}
