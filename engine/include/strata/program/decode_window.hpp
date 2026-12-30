#pragma once

#include "strata/core/serve_stop_bound.hpp"
#include "strata/spec/linear_draft_plan.hpp"
#include "strata/spec/ubtree.hpp"

#include <algorithm>
#include <cstdint>
#include <cstddef>
#include <vector>

namespace strata::program::decode {

// The first row is always the live token. A merged prompt supplies the
// remaining base rows directly. Lookup continuations follow the base rows.
inline void stage_prefix(int32_t* inputs, int32_t anchor, int base_rows, const int64_t* prompt,
                         const int32_t* drafts, const int32_t* chain, int chain_rows) {
    inputs[0] = anchor;
    for (int i = 1; i < base_rows; ++i)
        inputs[i] = prompt ? static_cast<int32_t>(prompt[i]) : drafts[i - 1];
    if (chain_rows > 0) std::copy_n(chain, chain_rows, inputs + base_rows);
}

// Only candidates can end this window. Row zero was emitted in the previous one.
inline int cut_window(const int32_t* inputs, int rows, const std::vector<int32_t>& cuts) {
    if (cuts.empty()) return rows;
    for (int i = 1; i < rows; ++i)
        if (std::find(cuts.begin(), cuts.end(), inputs[i]) != cuts.end()) return i + 1;
    return rows;
}

// Row zero supplies the anchor. Each matching draft adds one more input row.
// A merged first window contains prompt tokens, so all its inputs are valid.
inline int prefix_rows(const int32_t* inputs, const int32_t* outputs, int rows, bool merged) {
    if (merged || rows <= 1) return rows;
    int keep = 1;
    while (keep < rows && inputs[keep] == outputs[keep - 1]) ++keep;
    return keep;
}

// Compact the greedy path for downstream token processing. State commit and
// attention diagnostics still need the original verifier row indices in path.
inline int tree_rows(const spec::TreePlan16& tree, int rows, int32_t* inputs, int32_t* outputs, int32_t* path) {
    int32_t emitted[spec::TreePlan16::kMaxT] = {};
    const int keep = 1 + spec::walk_tree16_greedy(tree, rows, outputs, path, emitted);
    for (int i = 0; i < keep; ++i) {
        outputs[i] = emitted[i];
        inputs[i] = tree.tok[path[i]];
    }
    return keep;
}

// Consume the staged proposal once. Zero signals a stale anchor or a row-count mismatch.
inline int linear_rows(spec::linear::Window& staged, spec::linear::Anchor live,
                       const int32_t* inputs, const int32_t* outputs, int rows) {
    return staged.greedy(live, {inputs, outputs, rows}, [](int) { return true; });
}

// A direct slot consumes consecutive positions. Reject invalid plans before
// writing either fixed-size verifier array.
template<std::size_t Capacity>
bool index_slot_rows(int slot, int64_t base, int rows, int (&slots)[Capacity], int64_t (&positions)[Capacity]) {
    if (slot < 0 || rows <= 0 || static_cast<std::size_t>(rows) > Capacity) return false;
    for (int i = 0; i < rows; ++i) {
        slots[i] = slot;
        positions[i] = base + i;
    }
    return true;
}

struct Commit {
    int rows;
    int first_output;
};

// Bound the accepted prefix after mask cuts and logprob collection. A merged
// prompt advances the cache through the entire prefix but emits only its last row.
template<class IsEos>
Commit plan_commit(int accepted, bool merged, const int32_t* outputs, int64_t produced, int64_t max_new,
                   bool stop_bound, core::SlotHold hold, IsEos is_eos) {
    if (merged) return {accepted, accepted - 1};
    if (stop_bound || hold.on) {
        const auto remaining = core::serve_hold_remaining(accepted, produced, max_new,
                                                          hold.on ? hold.n : -1, hold.id, outputs);
        accepted = core::serve_stop_bound(accepted, remaining, outputs, is_eos);
    }
    return {accepted, 0};
}

}  // namespace strata::program::decode
