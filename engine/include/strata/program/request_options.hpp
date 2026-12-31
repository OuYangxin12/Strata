#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace strata::program {

// Keep offsets into the input line so moving a command cannot invalidate its payload.
struct GenerationCommand {
    bool image;
    bool batch;
    long slot;
    long long budget;
    std::size_t fields;

    // Batch admission produces the first token. Later windows run in the slot.
    long long initial_budget() const { return batch ? 1 : budget; }
};

// Recognize generation only. The caller handles session commands and checks
// slot availability before consuming any pending co-reads.
inline std::optional<GenerationCommand> parse_generation_command(const std::string& line) {
    const bool batch = line.starts_with("BGEN ") || line.starts_with("BGENI ");
    const bool image = line.starts_with("GENI ") || line.starts_with("BGENI ");
    if (!batch && !image && !line.starts_with("GEN ")) return std::nullopt;

    const char* cursor = line.c_str() + 4 + batch + image;
    char* end = nullptr;
    long slot = -1;
    if (batch) {
        slot = std::strtol(cursor, &end, 10);
        cursor = end;
    }
    // Missing budgets parse as zero. Only ordinary prefill-only requests allow zero.
    const long long budget = std::strtoll(cursor, &end, 10);
    return GenerationCommand{image, batch, slot, budget, std::size_t(end - line.c_str())};
}

// One set of overrides per GEN, GENI or batch admission. Unspecified sampling
// options request greedy decoding without penalties.
struct RequestOptions {
    float temperature = 0.0f, top_p = 1.0f;
    int top_k = 20;   // the sampler's own default; the sampled path REQUIRES top_k in 1..64
    unsigned long long seed = 0;
    float min_p = 0.0f, penalty_repeat = 1.0f, penalty_freq = 0.0f, penalty_present = 0.0f;
    int penalty_last_n = 0;
    long long pen_from = -1;   // pen_from=N: this request continues one that began at token N (the last token of the original prompt): the penalty window starts there
    std::string bias_text;
    bool bias_present = false;
    int cvec = 1;   // cvec=0|1: a loaded control vector for this request (on when absent)
    // logprobs=K (0..20): after each "T id" an "LP logprob id:logprob ..." line.
    // -1 (absent) = no LP lines, so a server that never asks sees today's output.
    int logprobs = -1;
    // allowed=a,b,c: with logprobs, print only these token ids (renormalized server-side).
    std::vector<int32_t> allowed;
    // ckpt=0: a one-shot call whose turn no later request extends.  No checkpoint at its last turn boundary
    // (so no split there) nor every --prompt-cache-every tokens, and its session is neither continued nor
    // parked after it.  It still resumes from a checkpoint it matches, and still saves the system-prompt root
    // when that reaches --prompt-cache-root.  Absent = checkpointed as before.
    int ckpt = 1;
    // prefill=1 (with max_new 0): split serving.  Read the prompt as a request would, up to the place where the first
    // verify window starts (the session holds n - 1 tokens, exactly what a next turn that continues it needs), and
    // stop: no token is made.  A SAVE after it is the hand-over to another engine (docs/SPLIT_SERVE.md).
    bool prefill_only = false;
    // pin=N: the first N prompt tokens are a shared read-only prefix (a long document that many short queries
    // follow).  The prompt is read in two parts at N, the checkpoint there is PINNED (retention never evicts it,
    // a parked conversation holding it stays parked) and a later request that resumes from it does not park the
    // branch it leaves: N queries cost one prefix, not N.  Absent = as before.
    int64_t pin = 0;
    bool mask = false;   // mask=1: serve/constrain.py answers MQ before every window (token_mask.hpp)
    // hold=N:ID (the server's thinking budget, GEN only): end the request after N emitted tokens unless token ID
    // (</think>) came first, with the session at exactly what was emitted (serve_hold_remaining); DONE says "hold".
    // Absent = as before.  An older engine skips the key (unknown keys are skipped), and says no "hold" in READY.
    long long hold_n = -1, hold_id = -1;
    // tuning keys (setup's calibration measures settings without restarting the engine): the PCIe share of
    // the missed experts and the draft-probability floor, for this request only
    double pcie_frac = 0.0, spec_min_p = 0.0;
    std::string draft;   // draft=mtp|dflash2 (--draft auto): which drafter this request uses
    bool spec_min_p_set = false;
    double pipe = -1.0;   // --prefill-pipe for this request (setup's calibration of a layer split)
    int aux_cpus = -1;   // aux_cpus=0|1: --aux-cpus for this request (-1 = the start-up value)
    // img_keys=<hex>,<hex>,... (GENI): each picture's key from the server (its normalized bytes' hash),
    // in prompt order.  With them the conversation cache matches a picture by its key and grid, not by its
    // embedding floats, so a picture encoded again with other bits still matches.  Absent: the embeddings' hash.
    std::vector<uint64_t> img_keys;
    bool pcie_set = false;   // the request names its own share (the measured one holds meanwhile)
};

// Consume key=value fields after the token budget. Unknown fields are ignored.
// The remaining pointer borrows the command line and starts at the token list
// or, for an image request, the embedding filename.
inline std::pair<RequestOptions, const char*> parse_request_options(
        const char* cursor, double pcie_frac, double spec_min_p) {
    RequestOptions options;
    options.pcie_frac = pcie_frac;
    options.spec_min_p = spec_min_p;
    while (cursor) {
        while (*cursor == ' ') ++cursor;
        const char* start = cursor;
        while (*cursor && *cursor != ' ') ++cursor;
        if (cursor == start) break;
        const std::string tok(start, (size_t) (cursor - start));
        const size_t eq = tok.find('=');
        if (eq == std::string::npos) {
            cursor = start;
            break;
        }
        const std::string key = tok.substr(0, eq);
        const char* value = tok.c_str() + eq + 1;
        const float fv = std::strtof(value, nullptr);
        if (key == "logit_bias") { options.bias_text = tok.substr(eq + 1); options.bias_present = true; }
        else if (key == "pen_from") options.pen_from = std::atoll(value);
        else if (key == "cvec") options.cvec = std::atoi(value);
        else if (key == "ckpt") options.ckpt = std::atoi(value) != 0;
        else if (key == "prefill") options.prefill_only = std::atoi(value) != 0;
        else if (key == "pin") options.pin = std::max<long long>(0, std::atoll(value));
        else if (key == "hold") {
            char* he = nullptr;
            const long long hn = std::strtoll(value, &he, 10);
            if (he != nullptr && *he == ':' && hn > 0) {
                char* ie = nullptr;
                const long long hid = std::strtoll(he + 1, &ie, 10);
                if (ie != he + 1 && *ie == '\0' && hid >= 0) { options.hold_n = hn; options.hold_id = hid; }
            }
        }
        else if (key == "temperature") options.temperature = fv;
        else if (key == "top_p") options.top_p = fv;
        else if (key == "top_k") options.top_k = std::atoi(value);
        else if (key == "logprobs") options.logprobs = std::atoi(value);
        else if (key == "allowed") {
            const std::string csv = tok.substr(eq + 1);
            size_t p = 0;
            while (p < csv.size()) {
                const size_t c = csv.find(",", p);
                const std::string one = csv.substr(p, c == std::string::npos ? std::string::npos : c - p);
                if (!one.empty()) options.allowed.push_back((int32_t) std::atoi(one.c_str()));
                if (c == std::string::npos) break;
                p = c + 1;
            }
        }
        else if (key == "min_p") options.min_p = fv;
        else if (key == "penalty_last_n") options.penalty_last_n = std::atoi(value);
        else if (key == "penalty_repeat") options.penalty_repeat = fv;
        else if (key == "penalty_freq") options.penalty_freq = fv;
        else if (key == "penalty_present") options.penalty_present = fv;
        else if (key == "seed") options.seed = std::strtoull(value, nullptr, 10);
        else if (key == "pcie_frac") { options.pcie_frac = std::clamp((double) fv, 0.0, 1.0); options.pcie_set = true; }
        else if (key == "spec_min_p") { options.spec_min_p = std::clamp((double) fv, 0.0, 1.0); options.spec_min_p_set = true; }
        else if (key == "draft") options.draft = tok.substr(eq + 1);
        else if (key == "mask") options.mask = std::atoi(value) != 0;
        else if (key == "pipe") options.pipe = std::max(0.0, (double) fv);
        else if (key == "aux_cpus") options.aux_cpus = std::atoi(value) != 0 ? 1 : 0;
        else if (key == "img_keys") {
            options.img_keys.clear();
            const char* q = value;
            while (*q != '\0') {
                char* qe = nullptr;
                const unsigned long long v = std::strtoull(q, &qe, 16);
                if (qe == q) { options.img_keys.clear(); break; }
                options.img_keys.push_back((uint64_t) v);
                q = *qe == ',' ? qe + 1 : qe;
                if (*qe != ',' && *qe != '\0') { options.img_keys.clear(); break; }
            }
        }
    }
    return {std::move(options), cursor};
}

}  // namespace strata::program
