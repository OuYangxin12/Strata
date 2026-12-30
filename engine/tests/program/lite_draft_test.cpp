#include "strata/program/draft_selection.hpp"

#include <cstdio>

namespace draft = strata::program::draft;
using strata::spec::DraftController;
using strata::spec::DraftPolicy;
using strata::spec::TreePlan16;

// A loaded fallback MTP must not cap DFlash2 at the previous MTP chain length.
static bool check_model() {
    const float probabilities[] = {0.9f, 0.8f, 0.4f};
    strata::spec::WindowRuleIn rule{};
    rule.use_mtp = rule.draft_on = rule.spec_cost = true;
    rule.chain_rows = 2;
    rule.cap = 4;
    rule.draft_conf = 0.5;
    rule.dprob = probabilities;
    if (draft::model_width(rule, 0) != 2) return false;
    rule.df2_active = true;
    if (draft::model_width(rule, 0) != 3) return false;
    rule.first_window = true;
    if (draft::model_width(rule, 0) != 1 || draft::model_width(rule, 5) != 5) return false;
    return draft::model_width({}, 0) == 1;
}

// Only deterministic proposals use first-token agreement. Raw SAM matches
// reserved for a tree cannot replace its base window.
static bool check_lookup() {
    using Ready = DraftController::Readiness;
    const int32_t ids[] = {7, 8, 9};
    const int32_t other = 2;
    DraftPolicy policy(8), frozen(8);
    const DraftController::Lookup lookup{ids, 3, 4, 1, false};
    if (draft::offer_suffix(policy, frozen, lookup, {2, Ready::ready, &other}, 4, false, 0).eligible)
        return false;
    if (draft::offer_suffix(policy, frozen, lookup, {2, Ready::ready, ids}, 4, true, 0).eligible)
        return false;
    auto baseline = frozen;
    const auto expected = baseline.choose(4, 3, 4, 0);
    const auto sampled = draft::offer_suffix(policy, frozen, lookup, {2, Ready::probabilistic, &other}, 4, false, 7);
    return sampled.eligible && sampled.pick.t == expected.t && sampled.pick.lookup == expected.lookup &&
           sampled.pick.pad == 0 && draft::offer_suffix(policy, frozen, lookup, {2, Ready::ready, ids}, 4, false, 0).eligible;
}

// Grafting can reorder or remove a prefix before its turn. A stale node index
// would attach the next continuation to the wrong parent.
static bool check_grafts() {
    TreePlan16 tree{};
    tree.T = 5;
    for (int i = 1; i < tree.T; ++i) {
        tree.tok[i] = i;
        tree.depth[i] = 1;
        tree.reach[i] = 0.5f;
    }
    tree.reach[4] = 0.05f;
    std::vector<int> visited;
    const int added = draft::graft_prefixes(tree, false, [&](int node, const draft::TreePrefix& path) {
        visited.push_back(node);
        if (node == 3) {
            tree.tok[1] = 2;
            tree.tok[2] = 42;
        }
        return path.tokens[0] == tree.tok[node];
    });
    if (added != 2 || visited != std::vector<int>{3, 1}) return false;

    tree.T = 17;
    for (int i = 1; i < tree.T; ++i) {
        tree.tok[i] = i;
        tree.depth[i] = 1;
        tree.reach[i] = 0.5f;
    }
    for (bool sam : {false, true}) {
        int tried = 0;
        draft::graft_prefixes(tree, sam, [&](int, const auto&) { ++tried; return false; });
        if (tried != (sam ? 8 : 12)) return false;
        if (draft::graft_prefixes(tree, sam, [](int, const auto&) { return true; }) != (sam ? 4 : 3))
            return false;
    }
    return true;
}

// A linear tree is staged as contiguous drafts only when all its rows fit.
static bool check_staging() {
    TreePlan16 tree{};
    tree.T = 3;
    tree.parent[0] = -1;
    tree.parent[2] = 1;
    tree.tok[1] = 8;
    tree.tok[2] = 9;
    tree.reach[1] = 0.75f;
    tree.reach[2] = 0.25f;
    std::vector<int32_t> ids(2), suffix(1);
    std::vector<float> probabilities(2);
    if (!draft::stage_linear_tree(tree, 3, ids, probabilities, &suffix)) return false;
    if (ids[0] != 8 || ids[1] != 9 || suffix[0] != 8 || probabilities[1] != 0.25f) return false;
    tree.tok[1] = 5;
    ids.resize(1);
    if (draft::stage_linear_tree(tree, 3, ids, probabilities, nullptr) || ids[0] != 8) return false;
    ids.resize(2);
    tree.parent[2] = 0;
    return !draft::stage_linear_tree(tree, 3, ids, probabilities, &suffix) && suffix[0] == 8;
}

int main() {
    if (!check_model()) return std::fprintf(stderr, "active model width failed\n"), 1;
    if (!check_lookup()) return std::fprintf(stderr, "lookup eligibility failed\n"), 1;
    if (!check_grafts()) return std::fprintf(stderr, "tree graft path failed\n"), 1;
    if (!check_staging()) return std::fprintf(stderr, "linear tree staging failed\n"), 1;
    return 0;
}
