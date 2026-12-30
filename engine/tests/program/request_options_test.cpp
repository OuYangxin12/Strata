#include "strata/program/request_options.hpp"

#include <cstdio>
#include <string_view>

using strata::program::parse_request_options;

// A batch admission may carry fields from a newer server before the token IDs.
static bool text_request() {
    auto [r, ids] = parse_request_options(
        " temperature=0.5 top_k=4 seed=99 allowed=7,8 logit_bias=1:2 slot_read=1 future=x  1,2,3", 0.25, 0.5);
    return std::string_view(ids) == "1,2,3" && r.temperature == 0.5f && r.top_k == 4 && r.seed == 99 &&
           r.allowed == std::vector<int32_t>{7, 8} && r.bias_present && r.bias_text == "1:2" &&
           !r.pcie_set && r.pcie_frac == 0.25 && !r.spec_min_p_set && r.spec_min_p == 0.5;
}

// GENI consumes image keys but leaves the filename and IDs together.
static bool image_request() {
    auto [r, tail] = parse_request_options("img_keys=a,10 hold=5:42 img.bin 7,8", 0, 0);
    if (r.img_keys != std::vector<uint64_t>{10, 16} || std::string_view(tail) != "img.bin 7,8" ||
        r.hold_n != 5 || r.hold_id != 42) return false;
    auto [bad, rest] = parse_request_options("img_keys=1,xyz hold=1:x img.bin 9", 0, 0);
    return bad.img_keys.empty() && bad.hold_n == -1 && std::string_view(rest) == "img.bin 9";
}

// Per-request overrides must not leak into the following request.
static bool overrides() {
    auto [r, ids] = parse_request_options("pcie_frac=2 spec_min_p=-1 ckpt=0 pin=-7 prefill=1 42", 0, 1);
    if (!r.pcie_set || r.pcie_frac != 1 || !r.spec_min_p_set || r.spec_min_p != 0 ||
        r.ckpt || r.pin != 0 || !r.prefill_only || std::string_view(ids) != "42") return false;
    auto [next, tail] = parse_request_options("42", 0, 1);
    return next.ckpt && !next.prefill_only && next.pcie_frac == 0 && next.spec_min_p == 1 &&
           next.temperature == 0 && std::string_view(tail) == "42";
}

int main() {
    if (!text_request()) return 1;
    if (!image_request()) return 2;
    if (!overrides()) return 3;
    if (parse_request_options(nullptr, 0, 0).second != nullptr) return 4;
    return 0;
}
