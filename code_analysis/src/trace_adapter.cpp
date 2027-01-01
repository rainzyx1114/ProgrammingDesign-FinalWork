#include "trace_adapter.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <set>

namespace trace_adapter {

namespace {

ObjectView toObjectView(const TObject& o) {
    ObjectView ov;
    ov.objectId = o.id;
    ov.className = o.typeName.empty() ? o.kind : o.typeName;
    for (const auto& e : o.elements) {
        MemberInfo m;
        m.name = e.key;
        m.type = e.value.kind;
        m.value = e.value.display;
        m.isMethod = false;
        m.accessLevel = "public";
        ov.members.push_back(m);
    }
    return ov;
}

TObject toObject(const ObjectView& ov, const std::vector<ObjectView>& allObjects) {
    TObject o;
    o.id = ov.objectId;
    o.typeName = ov.className;
    // The interpreter models arrays as objects whose members are "0","1",...
    const bool numericKeys =
        ov.className == "array" ||
        (!ov.members.empty() &&
         std::all_of(ov.members.begin(), ov.members.end(), [](const MemberInfo& m) {
             return !m.name.empty() &&
                    std::all_of(m.name.begin(), m.name.end(),
                                [](unsigned char c) { return std::isdigit(c) != 0; });
         }));
    if (numericKeys) o.kindHint = ck::Array;

    for (const auto& m : ov.members) {
        TElement e;
        e.key = m.name;
        e.value = parseLegacyValue(m.value, allObjects);
        if (e.value.isRef() && !e.value.targetId().empty())
            o.edges.push_back(TEdge{o.id, e.value.targetId(), e.key, ek::Ref});
        o.elements.push_back(std::move(e));
    }
    if (numericKeys) {
        std::sort(o.elements.begin(), o.elements.end(),
                  [](const TElement& a, const TElement& b) {
                      return std::atoi(a.key.c_str()) < std::atoi(b.key.c_str());
                  });
        o.totalSize = static_cast<int>(o.elements.size());
    }
    return o;
}

std::string renderArrayText(const ObjectView& ov) {
    std::vector<const MemberInfo*> numeric;
    for (const auto& m : ov.members) {
        if (!m.name.empty() &&
            std::all_of(m.name.begin(), m.name.end(),
                        [](unsigned char c) { return std::isdigit(c) != 0; }))
            numeric.push_back(&m);
    }
    std::sort(numeric.begin(), numeric.end(),
              [](const MemberInfo* a, const MemberInfo* b) {
                  return std::atoi(a->name.c_str()) < std::atoi(b->name.c_str());
              });
    std::string out = "[";
    for (size_t i = 0; i < numeric.size(); ++i) {
        if (i) out += ", ";
        out += numeric[i]->value;
    }
    return out + "]";
}

bool looksInteger(const std::string& s) {
    if (s.empty()) return false;
    size_t i = (s[0] == '-' || s[0] == '+') ? 1 : 0;
    if (i >= s.size()) return false;
    for (; i < s.size(); ++i)
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    return true;
}

bool looksFloat(const std::string& s) {
    if (s.empty()) return false;
    char* end = nullptr;
    std::strtod(s.c_str(), &end);
    return end && *end == '\0' && end != s.c_str();
}

}  // namespace

TValue parseLegacyValue(const std::string& text, const std::vector<ObjectView>& objects) {
    if (text == "uninitialized") return TValue(vk::None, text);
    if (text == "object(null)") return TValue(vk::None, "null");
    if (text == "true" || text == "false") return TValue(vk::Bool, text);

    if (text.rfind("ptr->", 0) == 0) {
        const std::string target = text.substr(5);
        // Heap ids are "objN"; pointerTargets ids are "ptrN". Keep both forms.
        return TValue::ref(target, text);
    }

    if (text.size() >= 2 && text.front() == '[' && text.back() == ']') {
        for (const auto& ov : objects) {
            if (renderArrayText(ov) == text) return TValue::container(ov.objectId, text);
        }
        return TValue(vk::Container, text);
    }

    if (text.rfind("object(", 0) == 0 && text.back() == ')') {
        const std::string cls = text.substr(7, text.size() - 8);
        for (const auto& ov : objects) {
            if (ov.className == cls) return TValue::container(ov.objectId, text);
        }
        return TValue(vk::Unknown, text);
    }

    if (looksInteger(text)) return TValue(vk::Int, text);
    if (looksFloat(text)) return TValue(vk::Float, text);
    return TValue(vk::Unknown, text);
}

Stepsnapshot toLegacyStep(const TStep& step) {
    Stepsnapshot snap;
    snap.stepIndex = step.stepIndex;
    snap.event = step.event;
    snap.state.currentLine = step.line;
    snap.state.currentFunction = step.function;

    // v2 frames are innermost-first; the legacy UI iterates in reverse to put
    // the current frame on top, so legacy frames must be outermost-first.
    for (auto it = step.frames.rbegin(); it != step.frames.rend(); ++it) {
        StackFrameView fv;
        fv.functionName = it->function;
        fv.lineNumber = it->line;
        for (const auto& lv : it->locals) {
            fv.variables.emplace_back(lv.name, lv.type, lv.value.display);
        }
        snap.state.stackTrace.frames.push_back(std::move(fv));
    }

    for (const auto& o : step.objects) {
        snap.state.objectsOnHeap.push_back(toObjectView(o));
    }
    return snap;
}

std::vector<Stepsnapshot> toLegacyTrace(const TTrace& trace) {
    std::vector<Stepsnapshot> out;
    out.reserve(trace.steps.size());
    for (const auto& s : trace.steps) out.push_back(toLegacyStep(s));
    return out;
}

TTrace fromLegacyTrace(const std::vector<Stepsnapshot>& steps,
                       const std::string& language,
                       const std::string& backend) {
    TTrace trace;
    trace.language = language;
    trace.backend = backend;

    const TStep* prev = nullptr;
    for (const auto& snap : steps) {
        TStep step;
        step.stepIndex = static_cast<int>(trace.steps.size());
        step.event = snap.event;
        step.line = snap.state.currentLine;
        step.function = snap.state.currentFunction;

        std::vector<ObjectView> allObjects = snap.state.objectsOnHeap;
        for (const auto& fv : snap.state.stackTrace.frames)
            for (const auto& so : fv.objectsOnStack) allObjects.push_back(so);

        for (const auto& ov : allObjects) step.objects.push_back(toObject(ov, allObjects));

        for (auto it = snap.state.stackTrace.frames.rbegin();
             it != snap.state.stackTrace.frames.rend(); ++it) {
            TFrame f;
            f.frameId = "f" + std::to_string(step.frames.size());
            f.function = it->functionName;
            f.line = it->lineNumber;
            for (const auto& v : it->variables) {
                TVariable tv;
                tv.name = v.name;
                tv.type = v.type;
                tv.value = parseLegacyValue(v.value, allObjects);
                f.locals.push_back(std::move(tv));
            }
            step.frames.push_back(std::move(f));
        }

        if (prev) {
            std::set<std::string> prevIds, curIds;
            for (const auto& o : prev->objects) prevIds.insert(o.id);
            for (const auto& o : step.objects) curIds.insert(o.id);
            for (const auto& id : curIds)
                if (!prevIds.count(id)) step.addedIds.push_back(id);
            for (const auto& id : prevIds)
                if (!curIds.count(id)) step.removedIds.push_back(id);
            for (const auto& o : step.objects) {
                const TObject* p = prev->findObject(o.id);
                if (!p) continue;
                if (p->elements.size() != o.elements.size()) {
                    step.changedIds.push_back(o.id);
                    continue;
                }
                for (size_t i = 0; i < o.elements.size(); ++i) {
                    if (p->elements[i].value.display != o.elements[i].value.display ||
                        p->elements[i].key != o.elements[i].key) {
                        step.changedIds.push_back(o.id);
                        break;
                    }
                }
            }
        } else {
            for (const auto& o : step.objects) step.addedIds.push_back(o.id);
        }

        trace.steps.push_back(std::move(step));
        prev = &trace.steps.back();
    }
    return trace;
}

}  // namespace trace_adapter