#include "fire_protection/clash_detection.hpp"

#include <chrono>
#include <iostream>
#include <random>
#include <vector>

using namespace fire_protection::clash;

namespace {

std::vector<MepElement> generate_elements(int count, const std::string& discipline, double grid_size) {
    std::vector<MepElement> elems;
    elems.reserve(static_cast<std::size_t>(count));
    std::mt19937 rng(42);
    std::uniform_real_distribution<double> dist(0.0, grid_size);
    for (int i = 0; i < count; ++i) {
        const double x = dist(rng), y = dist(rng), z = dist(rng);
        elems.push_back({discipline + "_" + std::to_string(i), discipline,
                         {x, y, z, x + 2.0, y + 2.0, z + 2.0}});
    }
    return elems;
}

} // namespace

int main() {
    std::cout << "=== BVH Spatial Tree 100k Benchmark Run ===\n";
    auto fire_elems = generate_elements(50000, "FIRE", 1000.0);
    auto mep_elems  = generate_elements(50000, "HVAC", 1000.0);

    ClashStats warm_stats;
    (void)ClashEngine::detect_clashes(fire_elems, mep_elems, 0.1, false, &warm_stats);

    const auto start = std::chrono::high_resolution_clock::now();
    ClashStats stats;
    auto clashes = ClashEngine::detect_clashes(fire_elems, mep_elems, 0.1, false, &stats);
    const auto end = std::chrono::high_resolution_clock::now();

    const double elapsed_ms = std::chrono::duration<double, std::milli>(end - start).count();
    const long long naive = static_cast<long long>(fire_elems.size()) * mep_elems.size();
    std::cout << "100k Elements (50k FIRE + 50k HVAC)"
              << " | Clashes: " << clashes.size()
              << " | BVH candidate pairs tested: " << stats.candidate_pairs_tested
              << " | Naive brute-force pairs: " << naive
              << " | Time: " << elapsed_ms << " ms\n";
    return 0;
}
