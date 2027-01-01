#include "trace_json.h"

#include <sstream>

using Json = nlohmann::json;

namespace trace_json {

namespace {
std::string str(const Json& j, const char* key, const std::string& def = "") {
    if (!j.is_object()) return def;
    auto it = j.find(key);
    if (it == j.end() || it->is_null()) return def;
    if (it->is_string()) return it->get<std::string>();
    return it->dump();
}
int num(const Json& j, const char* key, int def = 0) {
    if (!j.is_object()) return def;
    auto it = j.find(key);
    if (it == j.end() || !it->is_number()) return def;
    return it->get<int>();
}
bool flag(const Json& j, const char* key, bool def = false) {
    if (!j.is_object()) return def;
    auto it = j.find(key);
    if (it == j.end() || !it->is_boolean()) return def;
    return it->get<bool>();
}
double real(const Json& j, const char* key, double def = 0.0) {
    if (!j.is_object()) return def;
    auto it = j.find(key);
    if (it == j.end() || !it->is_number()) return def;
    return it->get<double>();
}
std::vector<std::string> strList(const Json& j, const char* key) {
    std::vector<std::string> out;
    if (!j.is_object()) return out;
    auto it = j.find(key);
    if (it == j.end() || !it->is_array()) return out;
    for (const auto& e : *it)
        if (e.is_string()) out.push_back(e.get<std::string>());
    return out;
}
template <typename T, typename Fn>
std::vector<T> arr(const Json& j, const char* key, Fn fn) {
    std::vector<T> out;
    if (!j.is_object()) return out;
    auto it = j.find(key);
    if (it == j.end() || !it->is_array()) return out;
    for (const auto& e : *it) out.push_back(fn(e));
    return out;
}
template <typename T, typename Fn>
Json toJsonArr(const std::vector<T>& v, Fn fn) {
    Json a = Json::array();
    for (const auto& e : v) a.push_back(fn(e));
    return a;
}
}  // namespace

Json valueToJson(const TValue& v) {
    return Json{{"id", v.id}, {"kind", v.kind}, {"display", v.display}, {"refId", v.refId}};
}
Json elementToJson(const TElement& e) {
    return Json{{"key", e.key}, {"role", e.role}, {"value", valueToJson(e.value)}};
}
Json edgeToJson(const TEdge& e) {
    return Json{{"fromId", e.fromId}, {"toId", e.toId}, {"label", e.label}, {"kind", e.kind}};
}
Json objectToJson(const TObject& o) {
    return Json{{"id", o.id},
                {"typeName", o.typeName},
                {"elements", toJsonArr(o.elements, elementToJson)},
                {"edges", toJsonArr(o.edges, edgeToJson)},
                {"kindHint", o.kindHint},
                {"truncated", o.truncated},
                {"totalSize", o.totalSize},
                {"kind", o.kind},
                {"explanation", o.explanation},
                {"confidence", o.confidence},
                {"alternatives", o.alternatives}};
}
Json variableToJson(const TVariable& v) {
    return Json{{"name", v.name}, {"type", v.type}, {"value", valueToJson(v.value)}};
}
Json frameToJson(const TFrame& f) {
    return Json{{"frameId", f.frameId},
                {"function", f.function},
                {"line", f.line},
                {"locals", toJsonArr(f.locals, variableToJson)}};
}
Json stepToJson(const TStep& s) {
    return Json{{"stepIndex", s.stepIndex},
                {"event", s.event},
                {"line", s.line},
                {"function", s.function},
                {"frames", toJsonArr(s.frames, frameToJson)},
                {"objects", toJsonArr(s.objects, objectToJson)},
                {"addedIds", s.addedIds},
                {"removedIds", s.removedIds},
                {"changedIds", s.changedIds},
                {"stdoutDelta", s.stdoutDelta},
                {"diagnostic", s.diagnostic}};
}
Json diagnosticToJson(const TDiagnostic& d) {
    return Json{{"kind", d.kindName()}, {"line", d.line}, {"message", d.message}};
}
Json memberInfoToJson(const MemberInfo& m) {
    return Json{{"name", m.name},
                {"type", m.type},
                {"value", m.value},
                {"isMethod", m.isMethod},
                {"accessLevel", m.accessLevel}};
}
Json classViewToJson(const ClassView& c) {
    return Json{{"classname", c.classname},
                {"baseClass", c.baseClass},
                {"members", toJsonArr(c.members, memberInfoToJson)},
                {"methods", toJsonArr(c.methods, memberInfoToJson)},
                {"inheritance_depth", c.inheritance_depth},
                {"derived_classes", c.derived_classes},
                {"vtable", c.vtable}};
}
Json traceToJson(const TTrace& t) {
    Json j{{"language", t.language},
           {"backend", t.backend},
           {"steps", toJsonArr(t.steps, stepToJson)},
           {"diagnostics", toJsonArr(t.diagnostics, diagnosticToJson)},
           {"stdoutFull", t.stdoutFull}};
    // Additive optional field: omitted when empty so golden recordings keep
    // their exact bytes.
    if (!t.classViews.empty()) j["classViews"] = toJsonArr(t.classViews, classViewToJson);
    return j;
}

TValue valueFromJson(const Json& j) {
    TValue v;
    v.id = str(j, "id");
    v.kind = str(j, "kind", vk::Unknown);
    v.display = str(j, "display");
    v.refId = str(j, "refId");
    return v;
}
TElement elementFromJson(const Json& j) {
    TElement e;
    e.key = str(j, "key");
    e.role = str(j, "role");
    if (j.is_object() && j.contains("value")) e.value = valueFromJson(j["value"]);
    return e;
}
TEdge edgeFromJson(const Json& j) {
    TEdge e;
    e.fromId = str(j, "fromId");
    e.toId = str(j, "toId");
    e.label = str(j, "label");
    e.kind = str(j, "kind", ek::Ref);
    return e;
}
TObject objectFromJson(const Json& j) {
    TObject o;
    o.id = str(j, "id");
    o.typeName = str(j, "typeName");
    o.elements = arr<TElement>(j, "elements", elementFromJson);
    o.edges = arr<TEdge>(j, "edges", edgeFromJson);
    o.kindHint = str(j, "kindHint");
    o.truncated = flag(j, "truncated");
    o.totalSize = num(j, "totalSize");
    o.kind = str(j, "kind");
    o.explanation = str(j, "explanation");
    o.confidence = real(j, "confidence");
    o.alternatives = strList(j, "alternatives");
    return o;
}
TVariable variableFromJson(const Json& j) {
    TVariable v;
    v.name = str(j, "name");
    v.type = str(j, "type");
    if (j.is_object() && j.contains("value")) v.value = valueFromJson(j["value"]);
    return v;
}
TFrame frameFromJson(const Json& j) {
    TFrame f;
    f.frameId = str(j, "frameId");
    f.function = str(j, "function");
    f.line = num(j, "line");
    f.locals = arr<TVariable>(j, "locals", variableFromJson);
    return f;
}
TStep stepFromJson(const Json& j) {
    TStep s;
    s.stepIndex = num(j, "stepIndex");
    s.event = str(j, "event", ev::Line);
    s.line = num(j, "line");
    s.function = str(j, "function");
    s.frames = arr<TFrame>(j, "frames", frameFromJson);
    s.objects = arr<TObject>(j, "objects", objectFromJson);
    s.addedIds = strList(j, "addedIds");
    s.removedIds = strList(j, "removedIds");
    s.changedIds = strList(j, "changedIds");
    s.stdoutDelta = str(j, "stdoutDelta");
    s.diagnostic = str(j, "diagnostic");
    return s;
}
TDiagnostic diagnosticFromJson(const Json& j) {
    TDiagnostic d;
    const std::string k = str(j, "kind", "runtime_error");
    if (k == "compile_error") d.kind = TDiagnostic::CompileError;
    else if (k == "timeout") d.kind = TDiagnostic::Timeout;
    else if (k == "step_limit") d.kind = TDiagnostic::StepLimit;
    else if (k == "backend_unavailable") d.kind = TDiagnostic::BackendUnavailable;
    else d.kind = TDiagnostic::RuntimeError;
    d.line = num(j, "line", -1);
    d.message = str(j, "message");
    return d;
}
MemberInfo memberInfoFromJson(const Json& j) {
    MemberInfo m;
    m.name = str(j, "name");
    m.type = str(j, "type");
    m.value = str(j, "value");
    m.isMethod = flag(j, "isMethod");
    m.accessLevel = str(j, "accessLevel");
    return m;
}
ClassView classViewFromJson(const Json& j) {
    ClassView c;
    c.classname = str(j, "classname");
    c.baseClass = str(j, "baseClass");
    c.members = arr<MemberInfo>(j, "members", memberInfoFromJson);
    c.methods = arr<MemberInfo>(j, "methods", memberInfoFromJson);
    c.inheritance_depth = num(j, "inheritance_depth");
    c.derived_classes = strList(j, "derived_classes");
    if (j.is_object()) {
        auto it = j.find("vtable");
        if (it != j.end() && it->is_object())
            for (auto vit = it->begin(); vit != it->end(); ++vit)
                if (vit.value().is_string()) c.vtable[vit.key()] = vit.value().get<std::string>();
    }
    return c;
}
TTrace traceFromJson(const Json& j) {
    TTrace t;
    t.language = str(j, "language");
    t.backend = str(j, "backend");
    t.steps = arr<TStep>(j, "steps", stepFromJson);
    t.diagnostics = arr<TDiagnostic>(j, "diagnostics", diagnosticFromJson);
    t.stdoutFull = str(j, "stdoutFull");
    t.classViews = arr<ClassView>(j, "classViews", classViewFromJson);
    return t;
}

TTrace parseTraceFile(const std::string& text) {
    Json j = Json::parse(text, nullptr, false);
    const char* problem = nullptr;
    if (j.is_discarded()) problem = "golden trace file is not valid JSON";
    else if (!j.is_object()) problem = "golden trace file is not a JSON object";
    if (problem) {
        TTrace t;
        TDiagnostic d;
        d.kind = TDiagnostic::RuntimeError;
        d.message = problem;
        t.diagnostics.push_back(d);
        return t;
    }
    return traceFromJson(j);
}

std::string serializeTrace(const TTrace& t) {
    return traceToJson(t).dump(2);
}

}  // namespace trace_json

void NdjsonCollector::feedLine(const std::string& line) {
    if (m_totalCapHit) return;
    m_totalBytes += line.size() + 1;
    if (m_totalBytes > kMaxTotalBytes) {
        m_totalCapHit = true;
        TDiagnostic d;
        d.kind = TDiagnostic::RuntimeError;
        d.message = "tracer output exceeded 16 MB cap; trace truncated";
        m_trace.diagnostics.push_back(d);
        return;
    }

    const std::string sentinel(kSentinel);
    if (line.compare(0, sentinel.size(), sentinel) != 0) {
        // Debugger/compiler chatter. Program stdout arrives as stdoutDelta on
        // step records: both tracers capture it explicitly (the Python tracer
        // tees sys.stdout, the GDB driver redirects the inferior to a file).
        return;
    }
    if (line.size() > kMaxLineBytes) {
        m_lineCapHit = true;
        m_parseErrors.push_back("record exceeded 1 MB line cap, skipped");
        return;
    }
    handleRecord(line.substr(sentinel.size()));
}

void NdjsonCollector::feed(const std::string& blob) {
    std::istringstream in(blob);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        feedLine(line);
    }
}

void NdjsonCollector::handleRecord(const std::string& payload) {
    Json j = Json::parse(payload, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        m_parseErrors.push_back("malformed NDJSON record skipped");
        return;
    }
    ++m_records;
    // j.value() throws type_error on a non-string value; a malformed record
    // must degrade to defaults, never crash the collector.
    const auto typeIt = j.find("type");
    const std::string type =
        (typeIt != j.end() && typeIt->is_string()) ? typeIt->get<std::string>() : "step";

    if (type == "meta") {
        const auto lang = j.find("language");
        if (lang != j.end() && lang->is_string()) m_trace.language = lang->get<std::string>();
        const auto backend = j.find("backend");
        if (backend != j.end() && backend->is_string()) m_trace.backend = backend->get<std::string>();
    } else if (type == "step") {
        if (m_ended) return;
        TStep s = trace_json::stepFromJson(j);
        s.stepIndex = static_cast<int>(m_trace.steps.size());
        m_trace.stdoutFull += s.stdoutDelta;
        m_trace.steps.push_back(std::move(s));
    } else if (type == "diagnostic") {
        m_trace.diagnostics.push_back(trace_json::diagnosticFromJson(j));
    } else if (type == "end") {
        m_ended = true;
        if (j.contains("stdoutFull") && j["stdoutFull"].is_string())
            m_trace.stdoutFull = j["stdoutFull"].get<std::string>();
    } else {
        m_parseErrors.push_back("unknown record type: " + type);
    }
}