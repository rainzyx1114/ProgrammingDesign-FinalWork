#ifndef TRACE_MODEL_H
#define TRACE_MODEL_H

// Language-agnostic structured trace contract (v2).
//
// Emitted by all three backends (GDB/C++, Python tracer, built-in interpreter)
// and consumed by the graphics panel. Deliberately free of Qt and of any JSON
// library so the CLI test target can use it directly; JSON conversion lives in
// trace_json.h, legacy visualization_data.h conversion in trace_adapter.h.
//
// visualization_data.h is left untouched: the existing stack/heap/class tables
// remain the base view, fed by trace_adapter. This model is the additional
// structured layer that carries container elements and reference edges, which
// the string-flattened legacy structs cannot express.

#include <string>
#include <vector>

#include "visualization_data.h"

namespace vk {
constexpr const char* Int = "int";
constexpr const char* Float = "float";
constexpr const char* Bool = "bool";
constexpr const char* String = "string";
constexpr const char* None = "none";
constexpr const char* Ref = "ref";
constexpr const char* Container = "container";
constexpr const char* Unknown = "unknown";
}  // namespace vk

namespace ck {
constexpr const char* Array = "array";
constexpr const char* List = "list";
constexpr const char* LinkedList = "linkedlist";
constexpr const char* Stack = "stack";
constexpr const char* Queue = "queue";
constexpr const char* Deque = "deque";
// A fixed-capacity ring buffer. Never inferred: a partly filled array of slots
// is indistinguishable from a plain array, so this kind is reached by 改判.
constexpr const char* CircularQueue = "circularqueue";
constexpr const char* Tree = "tree";
constexpr const char* Heap = "heap";
constexpr const char* Graph = "graph";
constexpr const char* HashMap = "hashmap";
constexpr const char* Map = "map";
constexpr const char* Set = "set";
constexpr const char* Object = "object";
constexpr const char* Unknown = "unknown";
}  // namespace ck

namespace ek {
constexpr const char* Next = "next";
constexpr const char* Prev = "prev";
constexpr const char* Left = "left";
constexpr const char* Right = "right";
constexpr const char* Adj = "adj";
constexpr const char* Ref = "ref";
constexpr const char* Entry = "entry";
constexpr const char* Parent = "parent";
}  // namespace ek

namespace role {
constexpr const char* Head = "head";
constexpr const char* Tail = "tail";
constexpr const char* Top = "top";
constexpr const char* Front = "front";
constexpr const char* Rear = "rear";
constexpr const char* Root = "root";
constexpr const char* Bucket = "bucket";
constexpr const char* Current = "current";
}  // namespace role

namespace ev {
constexpr const char* Line = "line";
constexpr const char* Call = "call";
constexpr const char* Return = "return";
constexpr const char* Exception = "exception";
constexpr const char* ProgramEnd = "program_end";
constexpr const char* VarDecl = "var_decl";
constexpr const char* Assignment = "assignment";
constexpr const char* ScopeExit = "scope_exit";
}  // namespace ev

// A scalar, or a reference to a TObject by logical id.
struct TValue {
    std::string id;       // logical id of the referenced object when kind==ref/container
    std::string kind;     // vk::*
    std::string display;  // human-readable text, also used for the legacy tables
    std::string refId;    // target object id when kind==ref

    TValue() : kind(vk::Unknown) {}
    TValue(std::string k, std::string text) : kind(std::move(k)), display(std::move(text)) {}

    bool isRef() const { return kind == vk::Ref || kind == vk::Container; }
    std::string targetId() const { return !refId.empty() ? refId : id; }

    static TValue scalar(std::string kind, std::string text) {
        TValue v(std::move(kind), std::move(text));
        return v;
    }
    static TValue ref(std::string objId, std::string text) {
        TValue v(vk::Ref, std::move(text));
        v.refId = std::move(objId);
        return v;
    }
    static TValue container(std::string objId, std::string text) {
        TValue v(vk::Container, std::move(text));
        v.refId = std::move(objId);
        return v;
    }
};

// One slot of a container: an index, a map key, or a named struct field.
struct TElement {
    std::string key;   // "0", "alpha", "next", ...
    std::string role;  // role::* or empty
    TValue value;
};

// A directed reference between two logical objects.
struct TEdge {
    std::string fromId;
    std::string toId;
    std::string label;
    std::string kind;  // ek::*
};

// One logical object or container. `kind`/`explanation`/`confidence` are filled
// by the C++ structure-inference post-pass, not by the tracers.
struct TObject {
    std::string id;        // stable "o<N>", never a raw address
    std::string typeName;  // real source type, e.g. "std::vector<int>" / "Node"
    std::vector<TElement> elements;
    std::vector<TEdge> edges;
    std::string kindHint;  // tracer-supplied hint, may be empty
    bool truncated = false;
    int totalSize = 0;  // full size when elements were truncated

    std::string kind;  // ck::*, assigned by inference
    std::string explanation;
    double confidence = 0.0;
    std::vector<std::string> alternatives;

    const TElement* find(const std::string& key) const {
        for (const auto& e : elements)
            if (e.key == key) return &e;
        return nullptr;
    }
};

struct TVariable {
    std::string name;
    std::string type;
    TValue value;
};

struct TFrame {
    std::string frameId;  // "f<depth>", depth 0 == innermost
    std::string function;
    int line = 0;
    std::vector<TVariable> locals;
};

struct TStep {
    int stepIndex = 0;
    std::string event;  // ev::*
    int line = 0;
    std::string function;
    std::vector<TFrame> frames;   // innermost first
    std::vector<TObject> objects; // all reachable objects, roots via TValue.refId

    // Diff against the previous step, drives incremental scene animation.
    std::vector<std::string> addedIds;
    std::vector<std::string> removedIds;
    std::vector<std::string> changedIds;

    std::string stdoutDelta;
    std::string diagnostic;

    const TObject* findObject(const std::string& id) const {
        for (const auto& o : objects)
            if (o.id == id) return &o;
        return nullptr;
    }
};

struct TDiagnostic {
    enum Kind {
        CompileError,
        RuntimeError,
        Timeout,
        StepLimit,
        BackendUnavailable
    };
    Kind kind = RuntimeError;
    int line = -1;
    std::string message;

    std::string kindName() const {
        switch (kind) {
            case CompileError: return "compile_error";
            case RuntimeError: return "runtime_error";
            case Timeout: return "timeout";
            case StepLimit: return "step_limit";
            case BackendUnavailable: return "backend_unavailable";
        }
        return "unknown";
    }
};

struct TTrace {
    std::string language;  // "cpp" | "python"
    std::string backend;   // "gdb" | "python_tracer" | "interpreter" | "golden"
    std::vector<TStep> steps;
    std::vector<TDiagnostic> diagnostics;
    std::string stdoutFull;

    // Class definitions for the legacy class panel. Only the interpreter fills
    // this; serialized only when non-empty so recorded traces stay byte-stable.
    std::vector<ClassView> classViews;

    bool ok() const { return diagnostics.empty(); }
    bool empty() const { return steps.empty(); }
};

#endif  // TRACE_MODEL_H