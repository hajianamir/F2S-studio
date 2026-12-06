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

void run_benchmark(int fire_count, int mep_count, double grid_size) {
    auto fire_elems = generate_elements(fire_count, "FIRE", grid_size);
    auto mep_elems  = generate_elements(mep_count, "HVAC", grid_size);

    ClashStats warm_stats;
    (void)ClashEngine::detect_clashes(fire_elems, mep_elems, 0.1, false, &warm_stats);

    const auto start = std::chrono::high_resolution_clock::now();
    ClashStats stats;
    auto clashes = ClashEngine::detect_clashes(fire_elems, mep_elems, 0.1, false, &stats);
    const auto end = std::chrono::high_resolution_clock::now();

    const double elapsed_ms = std::chrono::duration<double, std::milli>(end - start).count();
    std::cout << "Elements: Fire=" << fire_count << ", MEP=" << mep_count
              << " | Total: " << (fire_count + mep_count)
              << " | Clashes: " << clashes.size()
              << " | BVH candidate pairs: " << stats.candidate_pairs_tested
              << " | Naive pairs: " << (static_cast<long long>(fire_count) * mep_count)
              << " | Time: " << elapsed_ms << " ms\n";
}

} // namespace

int main() {
    std::cout << "=== ClashEngine BVH Benchmark Run ===\n";
    run_benchmark(100, 95, 100.0);       // ~195 elements
    run_benchmark(5000, 5000, 500.0);    // ~10,000 elements
    run_benchmark(50000, 50000, 1000.0); // ~100,000 elements
    return 0;
}
