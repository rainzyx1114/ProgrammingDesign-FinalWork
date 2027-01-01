#ifndef TRACE_ADAPTER_H
#define TRACE_ADAPTER_H

// Bridges the structured v2 contract (trace_model.h) and the original
// string-flattened contract (visualization_data.h).
//
// Forward: lets the GDB and Python backends feed the existing stack/heap/class
// table panels unchanged.
// Reverse: lets the built-in interpreter backend feed the new graphics panel.
// The interpreter only ever produced flattened strings, so the reverse path
// reconstructs references by parsing those strings and matching them against
// the recorded objects. That is best-effort by nature; the two primary
// backends emit structured references natively and do not use this path.

#include <string>
#include <vector>

#include "trace_model.h"
#include "visualization_data.h"

namespace trace_adapter {

// --- forward: v2 -> legacy -------------------------------------------------
Stepsnapshot toLegacyStep(const TStep& step);
std::vector<Stepsnapshot> toLegacyTrace(const TTrace& trace);

// --- reverse: legacy -> v2 -------------------------------------------------
// `language`/`backend` are stamped onto the result. Frames are converted from
// the legacy outermost-first order to the v2 innermost-first order.
TTrace fromLegacyTrace(const std::vector<Stepsnapshot>& steps,
                       const std::string& language,
                       const std::string& backend);

// Parses the interpreter's flattened value text into a structured TValue.
// Recognises "ptr->objN", "[a, b, ...]" arrays and "object(ClassName)".
TValue parseLegacyValue(const std::string& text,
                        const std::vector<ObjectView>& objects);

}  // namespace trace_adapter

#endif  // TRACE_ADAPTER_H