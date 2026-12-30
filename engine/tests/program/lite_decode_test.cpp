#include "strata/program/decode_window.hpp"
#include "strata/core/token_mask.hpp"

#include <cstdio>

namespace decode = strata::program::decode;
namespace linear = strata::spec::linear;

// The ordinary path has only an anchor. Drafts can extend the prefix up to the first mismatch.
static bool check_prefix() {
    int32_t in[5] = {};
    const int32_t out[] = {2, 3, 8, 5, 6};
    decode::stage_prefix(in, 1, 1, nullptr, nullptr, nullptr, 0);
    if (in[0] != 1 || decode::prefix_rows(in, out, 1, false) != 1) return false;
    const int32_t drafts[] = {2, 3};
    const int32_t chain[] = {4, 5};
    decode::stage_prefix(in, 1, 3, nullptr, drafts, chain, 2);
    if (in[3] != 4 || in[4] != 5 || decode::prefix_rows(in, out, 5, false) != 3) return false;
    if (decode::cut_window(in, 5, {1, 4}) != 4 || decode::cut_window(in, 5, {2, 4}) != 2) return false;
    if (decode::cut_window(in, 5, {}) != 5) return false;
    return strata::core::mask_cut_accepted(out, 2, {3}) == 1;
}

// A linear plan is single use and cannot accept targets from another position.
static bool check_linear() {
    const linear::Anchor anchor{0, 0, 42, 1};
    int32_t in[3] = {};
    const int32_t drafts[] = {2, 3};
    const int32_t out[] = {2, 7, 4};
    auto stale = anchor;
    ++stale.position;
    linear::Window staged;
    for (auto live : {anchor, stale}) {
        if (!staged.stage(linear::Mode::mtp, anchor, {linear::Source::mtp, drafts, 2}, 3, {in, 3})) return false;
        const int expected = live.position == anchor.position ? 2 : 0;
        if (decode::linear_rows(staged, live, in, out, 3) != expected) return false;
        if (decode::linear_rows(staged, anchor, in, out, 3) != 0) return false;
    }
    return true;
}

// The chosen branch skips a sibling. Commit uses the original row numbers.
static bool check_tree() {
    strata::spec::TreePlan16 tree{};
    tree.T = 4;
    tree.tok[0] = 1;
    tree.tok[1] = 2;
    tree.tok[2] = 3;
    tree.tok[3] = 4;
    tree.parent[0] = -1;
    tree.parent[3] = 2;
    int32_t in[4] = {};
    int32_t out[] = {3, 99, 4, 5};
    int32_t path[4] = {};
    const int rows = decode::tree_rows(tree, 4, in, out, path);
    return rows == 3 && path[0] == 0 && path[1] == 2 && path[2] == 3 &&
           in[0] == 1 && in[1] == 3 && in[2] == 4 && out[0] == 3 && out[1] == 4 && out[2] == 5;
}

// EOS is emitted. The hold token releases the budget only if reached before that budget expires.
static bool check_commit() {
    const int32_t out[] = {2, 3, 4, 5};
    const auto eos = [](int32_t token) { return token == 4; };
    if (decode::plan_commit(4, false, out, 0, 9, true, {}, eos).rows != 3) return false;
    if (decode::plan_commit(4, false, out, 7, 9, true, {}, eos).rows != 2) return false;
    if (decode::plan_commit(4, false, out, 7, 9, false, {}, eos).rows != 4) return false;
    if (decode::plan_commit(4, false, out, 0, 9, false, {true, 1, 3}, eos).rows != 1) return false;
    if (decode::plan_commit(4, false, out, 0, 9, true, {true, 2, 3}, eos).rows != 3) return false;
    const int64_t prompt[] = {1, 8, 9, 10};
    int32_t in[4] = {};
    decode::stage_prefix(in, 1, 4, prompt, nullptr, nullptr, 0);
    const int rows = decode::prefix_rows(in, out, 4, true);
    const auto merged = decode::plan_commit(rows, true, out, 0, 1, true, {}, eos);
    return in[1] == 8 && in[3] == 10 && merged.rows == 4 && merged.first_output == 3;
}

// Invalid attempts cannot overwrite the preceding window's row assignments.
static bool check_slot_rows() {
    int slots[3] = {};
    int64_t positions[3] = {};
    if (!decode::index_slot_rows(0, 8, 3, slots, positions)) return false;
    if (decode::index_slot_rows(2, 12, 4, slots, positions)) return false;
    if (decode::index_slot_rows(-1, 12, 1, slots, positions)) return false;
    if (decode::index_slot_rows(2, 12, 0, slots, positions)) return false;
    if (!decode::index_slot_rows(2, 15, 2, slots, positions)) return false;
    return slots[0] == 2 && slots[1] == 2 && slots[2] == 0 &&
           positions[0] == 15 && positions[1] == 16 && positions[2] == 10;
}

int main() {
    if (!check_slot_rows()) return std::fprintf(stderr, "slot indexing failed\n"), 1;
    if (!check_prefix()) return std::fprintf(stderr, "prefix selection failed\n"), 1;
    if (!check_linear()) return std::fprintf(stderr, "linear anchor check failed\n"), 1;
    if (!check_tree()) return std::fprintf(stderr, "tree compaction failed\n"), 1;
    if (!check_commit()) return std::fprintf(stderr, "commit limits failed\n"), 1;
    return 0;
}
