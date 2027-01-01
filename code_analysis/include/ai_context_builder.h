#ifndef AI_CONTEXT_BUILDER_H
#define AI_CONTEXT_BUILDER_H

// Builds the grounded execution context that is sent to the AI alongside the
// source code. The old prompt sent source only, so the model's "step-by-step"
// walkthrough was invented; everything here comes from the real trace produced
// by GDB / sys.settrace / the interpreter.
//
// Qt-free: the CLI tests and the ai_eval replay build contexts too.
//
// Budget: roughly 12k UTF-8 characters total — source <= 6k (middle elided),
// current step in full, +/-2 neighbour summaries, structure summary, last 10
// stdout lines, diagnostics, and up to two retrieved notebook entries.

#include <string>
#include <utility>
#include <vector>

#include "trace_model.h"

namespace ai_context {

struct Input {
    std::string source;
    std::string language;
    const TTrace* trace = nullptr;
    int currentStep = -1;  // -1: whole-run overview rather than one step
    // Retrieved notebook entries (title, body), best first; each is truncated
    // to ~1.2k characters here.
    std::vector<std::pair<std::string, std::string>> entries;
};

std::string build(const Input& in);

// Rule-based explanation of a single step, used when no API key is configured.
// Always carries an explicit 离线模式 marker so it is never mistaken for AI output.
std::string offlineExplain(const TTrace& trace, int stepIndex);

}  // namespace ai_context

#endif  // AI_CONTEXT_BUILDER_H