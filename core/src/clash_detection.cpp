#include "fire_protection/clash_detection.hpp"

#include <algorithm>
#include <cstddef>
#include <numeric>
#include <vector>

namespace fire_protection {
namespace clash {

namespace {

// A leaf in the BVH refers to a contiguous run of mep-element indices, so the
// element id/discipline/bbox are read from the caller's vector without copying.
struct BvhNode {
    BoundingBox box{};
    int left_child{-1};     // index into the node pool, or -1
    int right_child{-1};    // index into the node pool, or -1
    int first{0};           // first leaf index (into the leaf-order array)
    int count{0};           // number of leaves
    bool is_leaf() const { return left_child == -1 && right_child == -1; }
};

// Longest-axis median-split BVH over mep element indices.
class Bvh {
public:
    // 'indices' are positions into the caller's mep element vector.
    Bvh(const std::vector<MepElement>& elements, std::vector<int> indices)
        : elements_(elements) {
        leaves_ = std::move(indices);
        nodes_.reserve(leaves_.size() * 2 + 1);   // avoid realloc during recursive build
        build(0, static_cast<int>(leaves_.size()));
    }

    // Visit every leaf whose bounds (expanded by tolerance) intersect 'query'.
    template <typename Fn>
    void query(const BoundingBox& query, double tolerance, Fn&& visit) const {
        if (nodes_.empty()) return;
        query_node(0, query, tolerance, visit);
    }

private:
    int build(int first, int count) {
        // Reserve a slot, then compute bounds WITHOUT holding a reference across the
        // recursive calls below (push_back may reallocate nodes_).
        const int node_id = static_cast<int>(nodes_.size());
        nodes_.push_back({});

        BoundingBox box = elements_[leaves_[first]].bbox;
        for (int i = first + 1; i < first + count; ++i) {
            const BoundingBox& b = elements_[leaves_[i]].bbox;
            box.min_x = std::min(box.min_x, b.min_x);
            box.min_y = std::min(box.min_y, b.min_y);
            box.min_z = std::min(box.min_z, b.min_z);
            box.max_x = std::max(box.max_x, b.max_x);
            box.max_y = std::max(box.max_y, b.max_y);
            box.max_z = std::max(box.max_z, b.max_z);
        }
        // Write leaf fields by index (no live reference across recursion).
        nodes_[node_id].box = box;
        nodes_[node_id].first = first;
        nodes_[node_id].count = count;

        if (count <= 2) {
            // Leaf: keep the small run as-is.
            return node_id;
        }

        // Split on the longest axis of the node bounds at the median.
        const double ex = box.max_x - box.min_x;
        const double ey = box.max_y - box.min_y;
        const double ez = box.max_z - box.min_z;
        int axis = 0;
        if (ey >= ex && ey >= ez) axis = 1;
        else if (ez >= ex && ez >= ey) axis = 2;

        const int mid = first + count / 2;
        std::nth_element(leaves_.begin() + first, leaves_.begin() + mid,
                         leaves_.begin() + first + count,
                         [this, axis](int a, int b) {
                             const auto& ba = elements_[a].bbox;
                             const auto& bb = elements_[b].bbox;
                             const double ca = axis == 0 ? (ba.min_x + ba.max_x) :
                                               axis == 1 ? (ba.min_y + ba.max_y) :
                                                           (ba.min_z + ba.max_z);
                             const double cb = axis == 0 ? (bb.min_x + bb.max_x) :
                                               axis == 1 ? (bb.min_y + bb.max_y) :
                                                           (bb.min_z + bb.max_z);
                             return ca < cb;
                         });

        // Recurse FIRST, then index nodes_ fresh to store children (the recursion may
        // have reallocated the node pool, so never hold a reference across these calls).
        const int left = build(first, mid - first);
        const int right = build(mid, first + count - mid);
        nodes_[node_id].left_child = left;
        nodes_[node_id].right_child = right;
        return node_id;
    }

    template <typename Fn>
    void query_node(int node_id, const BoundingBox& query, double tolerance, Fn&& visit) const {
        const BvhNode& node = nodes_[node_id];
        if (!node.box.intersects(query, tolerance)) return;
        if (node.is_leaf()) {
            for (int i = node.first; i < node.first + node.count; ++i) {
                visit(leaves_[i]);
            }
            return;
        }
        query_node(node.left_child, query, tolerance, visit);
        query_node(node.right_child, query, tolerance, visit);
    }

    const std::vector<MepElement>& elements_;
    std::vector<int> leaves_;
    std::vector<BvhNode> nodes_;
};

} // namespace

std::vector<ClashResult> ClashEngine::detect_clashes(
    const std::vector<MepElement>& fire_elements,
    const std::vector<MepElement>& mep_elements,
    double clearance_tolerance_ft,
    bool same_discipline,
    ClashStats* stats) {
    std::vector<ClashResult> clashes;
    if (stats) {
        *stats = ClashStats{};
        stats->fire_elements = fire_elements.size();
        stats->mep_elements = mep_elements.size();
    }
    if (fire_elements.empty() || mep_elements.empty()) return clashes;

    // Build the BVH over the MEP elements.
    std::vector<int> mep_indices(mep_elements.size());
    std::iota(mep_indices.begin(), mep_indices.end(), 0);
    const Bvh bvh(mep_elements, mep_indices);

    for (const auto& fire_elem : fire_elements) {
        // Query box = fire element expanded by the clearance tolerance.
        BoundingBox query = fire_elem.bbox;

        bvh.query(query, clearance_tolerance_ft, [&](int mep_index) {
            if (stats) ++stats->candidate_pairs_tested;
            const auto& mep_elem = mep_elements[mep_index];
            if (!same_discipline && fire_elem.discipline == mep_elem.discipline) return;

            // Broad-phase hit: expanded AABBs overlap. Now the exact test.
            if (stats) ++stats->broad_phase_hits;
            if (query.intersects(mep_elem.bbox, clearance_tolerance_ft)) {
                ClashResult cr;
                cr.fire_element_id = fire_elem.id;
                cr.mep_element_id = mep_elem.id;
                cr.mep_discipline = mep_elem.discipline;
                // TRUE interference volume (tolerance-0 overlap).
                const double volume = fire_elem.bbox.interference_volume_cuft(mep_elem.bbox);
                cr.interference_volume_cuft = volume;
                cr.is_hard_clash = (volume > 0.0);
                clashes.push_back(cr);
            }
        });
    }

    return clashes;
}

} // namespace clash
} // namespace fire_protection