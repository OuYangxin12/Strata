#pragma once

#include "strata/spec/draft_controller.hpp"
#include "strata/spec/ubtree.hpp"
#include "strata/spec/window_rule.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace strata::program::draft {

// MTP may stay loaded as a fallback. Only the active drafter controls this window.
inline int model_width(spec::WindowRuleIn rule, int merged_rows) {
    rule.start = rule.draft_on ? rule.cap : 1;
    const int width = spec::choose_window(rule);
    return rule.first_window ? std::max(1, merged_rows) : width;
}

// A sampled proposal must be compared using the request's frozen policy and
// configured width, without conditioning the choice on the sampled first token.
inline spec::DraftController::Offer offer_suffix(const spec::DraftPolicy& policy,
                                                 const spec::DraftPolicy& frozen,
                                                 spec::DraftController::Lookup lookup,
                                                 spec::DraftController::Incumbent model,
                                                 int configured_width, bool graft_only, int pad_cap) {
    const bool sampled = model.status == spec::DraftController::Readiness::probabilistic;
    if (sampled) model.width = configured_width;
    return spec::DraftController::offer(sampled ? frozen : policy, lookup, model,
                                        graft_only ? 0 : lookup.length, pad_cap);
}

// A graft can reorder nodes. Remember tokens and resolve them against the live
// tree before each subsequent graft, skipping paths that have been pruned.
struct TreePrefix {
    int32_t tokens[16]{};
    int size = 0;

    int find(const spec::TreePlan16& tree) const {
        int node = 0;
        for (int i = 0; i < size; ++i) {
            int child = node + 1;
            while (child < tree.T && (tree.parent[child] != node || tree.tok[child] != tokens[i])) ++child;
            if (child == tree.T) return -1;
            node = child;
        }
        return node;
    }
};

// Probe saved paths in reverse order. SAM and plain suffix search have different
// budgets for attempted paths and successful grafts.
template<class Graft>
int graft_prefixes(spec::TreePlan16& tree, bool sam, Graft graft) {
    TreePrefix paths[12];
    const int limit = sam ? 8 : 12;
    int count = 0;
    for (int node = 1; node < tree.T && count < limit; ++node) {
        if (tree.depth[node] < 1 || tree.depth[node] > 8) continue;
        if (tree.reach[node] < 0.06f) break;
        auto& path = paths[count++];
        for (int u = node; u > 0 && path.size < 16; u = tree.parent[u])
            path.tokens[path.size++] = tree.tok[u];
        std::reverse(path.tokens, path.tokens + path.size);
    }
    int added = 0;
    while (count && added < (sam ? 4 : 3)) {
        const auto& path = paths[--count];
        const int node = path.find(tree);
        if (node > 0 && graft(node, path)) ++added;
    }
    return added;
}

// Linear prefixes can use the ordinary verifier when all draft rows fit.
// Preserve the suffix buffer as the input source when a lookup won earlier.
inline bool stage_linear_tree(const spec::TreePlan16& tree, int rows, std::vector<int32_t>& drafts,
                              std::vector<float>& probabilities, std::vector<int32_t>* suffix) {
    if (!tree.is_linear_prefix(rows) || rows - 1 > (int) drafts.size() ||
        rows - 1 > (int) probabilities.size()) return false;
    for (int i = 1; i < rows; ++i) {
        drafts[i - 1] = tree.tok[i];
        probabilities[i - 1] = tree.reach[i];
        if (suffix && i - 1 < (int) suffix->size()) (*suffix)[i - 1] = tree.tok[i];
    }
    return true;
}

}  // namespace strata::program::draft
