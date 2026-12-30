// An adaptive round copies experts into GPU slots in batches. Publish only [lo, hi)
// after the corresponding copy event completes, then advance to the next batch.
#pragma once

#include <algorithm>
#include <cstddef>

namespace strata::program {

struct AdaptiveCopyRange {
    size_t lo = 0, hi = 0;   ///< the batch being copied in / just landed

    void clear() { lo = hi = 0; }

    /// A zero cap copies all remaining swaps. Compare before adding to avoid overflow.
    void next_batch(size_t total, size_t batch) {
        lo = std::min(hi, total);
        hi = total;
        if (batch > 0 && batch < total - lo) hi = lo + batch;
    }

    bool more(size_t total) const { return hi < total; }
};

}  // namespace strata::program
