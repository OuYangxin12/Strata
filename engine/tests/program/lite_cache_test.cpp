#include "strata/program/adaptive_range.hpp"
#include "strata/program/split_ring.hpp"

#include <cstdio>
#include <limits>

using namespace strata::program;

// A completed DMA batch publishes exactly the swaps it submitted, including a short final batch.
static bool check_batches() {
    AdaptiveCopyRange range;
    for (size_t total : {7u, 0u, 3u, 8u}) {
        for (size_t cap : {size_t{2}, size_t{0}, size_t{1}, std::numeric_limits<size_t>::max()}) {
            range.clear();
            size_t published = 0;
            while (range.more(total)) {
                range.next_batch(total, cap);
                const size_t count = cap && cap < total - published ? cap : total - published;
                if (range.lo != published || range.hi != published + count) return false;
                published += count;
            }
            if (published != total) return false;
        }
    }
    return true;
}

// Prefill takes slots from the tail. Variable-size slots use the actual byte offsets.
static bool check_loans() {
    const uint64_t offsets[] = {0, 8, 24, 28};
    return split_lend_slots(3, 28, offsets, 16, 0) == 0 &&
           split_lend_slots(3, 28, offsets, 16, 4) == 1 &&
           split_lend_slots(3, 28, offsets, 16, 5) == 2 &&
           split_lend_slots(3, 28, offsets, 16, 21) == 3 &&
           split_lend_slots(3, 48, nullptr, 16, 16) == 1 &&
           split_lend_slots(3, 48, nullptr, 16, 17) == 2;
}

int main() {
    if (!check_batches()) return std::fprintf(stderr, "adaptive batch range mismatch\n"), 1;
    if (!check_loans()) return std::fprintf(stderr, "prefill slot count mismatch\n"), 1;
    return 0;
}
