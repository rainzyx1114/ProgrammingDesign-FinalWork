#ifndef TRACE_JSON_H
#define TRACE_JSON_H

// JSON <-> trace_model conversion, plus the sentinel-prefixed NDJSON wire
// protocol shared by tracers/python_tracer.py and tracers/ds_trace.py.
//
// Wire format: one record per line, prefixed with "@@DS@@ ". Anything without
// the prefix is the traced program's own stdout. This matters because GDB batch
// mode interleaves inferior printf output with its own chatter on the same
// stream (verified empirically), and because a killed/timed-out run must still
// yield every step emitted before the kill.

#include <string>
#include <nlohmann/json.hpp>
#include "trace_model.h"

namespace trace_json {

using Json = nlohmann::json;

Json valueToJson(const TValue& v);
Json elementToJson(const TElement& e);
Json edgeToJson(const TEdge& e);
Json objectToJson(const TObject& o);
Json variableToJson(const TVariable& v);
Json frameToJson(const TFrame& f);
Json stepToJson(const TStep& s);
Json diagnosticToJson(const TDiagnostic& d);
Json memberInfoToJson(const MemberInfo& m);
Json classViewToJson(const ClassView& c);
Json traceToJson(const TTrace& t);

TValue valueFromJson(const Json& j);
TElement elementFromJson(const Json& j);
TEdge edgeFromJson(const Json& j);
TObject objectFromJson(const Json& j);
TVariable variableFromJson(const Json& j);
TFrame frameFromJson(const Json& j);
TStep stepFromJson(const Json& j);
TDiagnostic diagnosticFromJson(const Json& j);
MemberInfo memberInfoFromJson(const Json& j);
ClassView classViewFromJson(const Json& j);
TTrace traceFromJson(const Json& j);

// Parses a whole recorded trace file (golden replay).
TTrace parseTraceFile(const std::string& text);
std::string serializeTrace(const TTrace& t);

}  // namespace trace_json

// Incremental collector for tracer stdout. Enforces per-line and total caps so a
// runaway program cannot exhaust memory.
class NdjsonCollector {
public:
    static constexpr const char* kSentinel = "@@DS@@ ";
    static constexpr size_t kMaxLineBytes = 1024 * 1024;        // 1 MB
    static constexpr size_t kMaxTotalBytes = 16 * 1024 * 1024;  // 16 MB

    void feedLine(const std::string& line);
    void feed(const std::string& blob);

    const TTrace& trace() const { return m_trace; }
    TTrace& mutableTrace() { return m_trace; }

    bool lineCapHit() const { return m_lineCapHit; }
    bool totalCapHit() const { return m_totalCapHit; }
    size_t recordCount() const { return m_records; }
    const std::vector<std::string>& parseErrors() const { return m_parseErrors; }

private:
    void handleRecord(const std::string& payload);

    TTrace m_trace;
    size_t m_totalBytes = 0;
    size_t m_records = 0;
    bool m_lineCapHit = false;
    bool m_totalCapHit = false;
    bool m_ended = false;
    std::vector<std::string> m_parseErrors;
};

#endif  // TRACE_JSON_H