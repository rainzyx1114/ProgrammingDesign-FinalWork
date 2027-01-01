#ifndef STRUCTURE_INFER_H
#define STRUCTURE_INFER_H

// Structure inference: turns raw tracer records into named data structures.
//
// Runs on the C++ side, after any backend, for three reasons: all three backends
// share one implementation (the interpreter's trace never touches Python), it is
// testable from JSON fixtures with no toolchain installed, and a user overriding
// a kind re-layouts without re-tracing.
//
// Two layers:
//   type-driven  -- typeName / tracer kindHint maps straight to a kind.
//   shape-driven -- user structs are recognised by the pointer fields they carry
//                   and the reachability graph those fields form.
//
// Every decision carries an explanation naming its evidence, a confidence, and
// plausible alternatives, so the UI can be honest about what it guessed.

#include <map>
#include <string>
#include <vector>

#include "trace_model.h"

namespace infer {

// One drawable structure. `members` is rooted at rootId and ordered by traversal
// (chain order for lists, pre-order for trees); a container is its own member.
struct Group {
    std::string rootId;
    std::string kind;  // ck::*
    std::string variant;  // sub-shape within a kind: "matrix"/"adjlist"/"chained"
    std::vector<std::string> members;
    std::string explanation;
    double confidence = 0.0;
    std::vector<std::string> alternatives;
};

// User corrections, keyed by object id. A manual choice always wins over both
// inference layers, and only affects layout -- never re-tracing.
using Overrides = std::map<std::string, std::string>;

// Partitions the step's objects into structures, in first-encounter order.
// Pure: depends only on typeName / kindHint / elements / edges and the given
// overrides, never on the kind fields it is about to fill, so it is idempotent.
std::vector<Group> groupStep(const TStep& step, const Overrides& overrides = {});

// Fills kind / explanation / confidence / alternatives on every object, and
// role markers (head/tail/top/front/rear/root) on the relevant elements.
void annotateStep(TStep& step, const Overrides& overrides = {});
void annotateTrace(TTrace& trace);

// Low confidence means the UI should say "guess" rather than state a fact.
constexpr double kConfidenceThreshold = 0.7;

}  // namespace infer

#endif  // STRUCTURE_INFER_H