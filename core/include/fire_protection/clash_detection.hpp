#ifndef FIRE_PROTECTION_CLASH_DETECTION_HPP
#define FIRE_PROTECTION_CLASH_DETECTION_HPP

#include "fire_protection/c_api.h"
#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace fire_protection {
namespace clash {

// Axis-aligned bounding box in project coordinates (feet).
struct BoundingBox {
    double min_x, min_y, min_z;
    double max_x, max_y, max_z;

    // Intersection test expanded by 'tolerance_ft' on every axis.
    bool intersects(const BoundingBox& other, double tolerance_ft = 0.0) const {
        return (min_x - tolerance_ft <= other.max_x) && (max_x + tolerance_ft >= other.min_x) &&
               (min_y - tolerance_ft <= other.max_y) && (max_y + tolerance_ft >= other.min_y) &&
               (min_z - tolerance_ft <= other.max_z) && (max_z + tolerance_ft >= other.min_z);
    }

    // Overlap extents per axis (0 when the boxes do not overlap on that axis).
    double overlap_x(const BoundingBox& o) const { return std::max(0.0, std::min(max_x, o.max_x) - std::max(min_x, o.min_x)); }
    double overlap_y(const BoundingBox& o) const { return std::max(0.0, std::min(max_y, o.max_y) - std::max(min_y, o.min_y)); }
    double overlap_z(const BoundingBox& o) const { return std::max(0.0, std::min(max_z, o.max_z) - std::max(min_z, o.min_z)); }

    // True geometric interference volume in cubic feet (product of overlap extents).
    double interference_volume_cuft(const BoundingBox& o) const {
        return overlap_x(o) * overlap_y(o) * overlap_z(o);
    }
};

struct MepElement {
    std::string id;
    std::string discipline;   // "HVAC", "STRUCTURAL", "ELECTRICAL", "FIRE", ...
    BoundingBox bbox;
};

struct ClashResult {
    std::string fire_element_id;
    std::string mep_element_id;
    std::string mep_discipline;
    double interference_volume_cuft{0.0};   // TRUE overlap volume [cu ft]
    bool is_hard_clash{false};              // true when tolerance-0 overlap volume > 0
};

// Optional per-call statistics (useful for benchmarking the acceleration structure).
struct ClashStats {
    long long candidate_pairs_tested{0};   // Broad-phase AABB tests actually performed.
    long long broad_phase_hits{0};         // Pairs that passed the broad-phase test.
    std::size_t fire_elements{0};
    std::size_t mep_elements{0};
};

class FP_API ClashEngine {
public:
    // Detect clashes between fire elements and MEP elements.
    // A bounding volume hierarchy (BVH) is built over 'mep_elements' for O(log N)
    // broad-phase queries; only broad-phase survivors get an exact AABB test.
    //
    // same_discipline: when false (default) only cross-discipline pairs are reported;
    //                  when true, all overlapping pairs are reported regardless of
    //                  discipline (useful for FIRE-vs-FIRE coordination checks).
    static std::vector<ClashResult> detect_clashes(
        const std::vector<MepElement>& fire_elements,
        const std::vector<MepElement>& mep_elements,
        double clearance_tolerance_ft = 0.1,
        bool same_discipline = false,
        ClashStats* stats = nullptr);
};

} // namespace clash
} // namespace fire_protection

#endif // FIRE_PROTECTION_CLASH_DETECTION_HPP