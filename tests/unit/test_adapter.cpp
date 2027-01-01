#include "trace_adapter.h"
#include "test_harness.h"

namespace {

ObjectView arrayView(const std::string& id, const std::vector<std::pair<std::string, std::string>>& slots)
{
    ObjectView ov;
    ov.objectId = id;
    ov.className = "array";
    for (const auto& s : slots) {
        MemberInfo m;
        m.name = s.first;
        m.type = "int";
        m.value = s.second;
        m.isMethod = false;
        m.accessLevel = "public";
        ov.members.push_back(m);
    }
    return ov;
}

Stepsnapshot snap(int index, int line, std::vector<ObjectView> heap)
{
    Stepsnapshot s;
    s.stepIndex = index;
    s.event = "line";
    s.state.currentLine = line;
    s.state.currentFunction = "main";
    s.state.objectsOnHeap = std::move(heap);
    return s;
}

}  // namespace

void testAdapter()
{
    // --- parseLegacyValue ------------------------------------------------------
    {
        const std::vector<ObjectView> none;
        CHECK_EQ(trace_adapter::parseLegacyValue("42", none).kind, std::string(vk::Int));
        CHECK_EQ(trace_adapter::parseLegacyValue("-3", none).kind, std::string(vk::Int));
        CHECK_EQ(trace_adapter::parseLegacyValue("3.14", none).kind, std::string(vk::Float));
        CHECK_EQ(trace_adapter::parseLegacyValue("true", none).kind, std::string(vk::Bool));
        CHECK_EQ(trace_adapter::parseLegacyValue("uninitialized", none).kind, std::string(vk::None));
        CHECK_EQ(trace_adapter::parseLegacyValue("object(null)", none).kind, std::string(vk::None));
        CHECK_EQ(trace_adapter::parseLegacyValue("hello", none).kind, std::string(vk::Unknown));

        const TValue p = trace_adapter::parseLegacyValue("ptr->obj1", none);
        CHECK(p.isRef());
        CHECK_EQ(p.targetId(), std::string("obj1"));
    }
    {
        const std::vector<ObjectView> objs{arrayView("obj1", {{"0", "1"}, {"1", "2"}})};
        const TValue a = trace_adapter::parseLegacyValue("[1, 2]", objs);
        CHECK(a.isRef());
        CHECK_EQ(a.targetId(), std::string("obj1"));
        const TValue unmatched = trace_adapter::parseLegacyValue("[9, 9]", objs);
        CHECK_EQ(unmatched.kind, std::string(vk::Container));
        CHECK(unmatched.targetId().empty());

        ObjectView foo;
        foo.objectId = "obj2";
        foo.className = "Foo";
        const TValue o = trace_adapter::parseLegacyValue("object(Foo)", {foo});
        CHECK(o.isRef());
        CHECK_EQ(o.targetId(), std::string("obj2"));
        CHECK_EQ(trace_adapter::parseLegacyValue("object(Bar)", {foo}).kind,
                 std::string(vk::Unknown));
    }

    // --- v2 -> legacy -------------------------------------------------------------
    {
        TStep s;
        s.stepIndex = 2;
        s.event = ev::Call;
        s.line = 9;
        s.function = "foo";
        TFrame inner;
        inner.frameId = "f0";
        inner.function = "foo";
        inner.line = 9;
        inner.locals.push_back({"x", "int", TValue::scalar(vk::Int, "5")});
        TFrame outer;
        outer.frameId = "f1";
        outer.function = "main";
        outer.line = 3;
        s.frames = {inner, outer};  // innermost first
        TObject o;
        o.id = "o1";
        o.typeName = "Node";
        o.elements.push_back({"val", "", TValue::scalar(vk::Int, "7")});
        s.objects.push_back(o);

        const Stepsnapshot legacy = trace_adapter::toLegacyStep(s);
        CHECK_EQ(legacy.stepIndex, 2);
        CHECK_EQ(legacy.state.currentLine, 9);
        CHECK_EQ(legacy.state.stackTrace.frames.size(), 2u);
        // Legacy order is outermost-first so the UI's reverse walk shows foo on top.
        CHECK_EQ(legacy.state.stackTrace.frames[0].functionName, std::string("main"));
        CHECK_EQ(legacy.state.stackTrace.frames[1].functionName, std::string("foo"));
        CHECK_EQ(legacy.state.stackTrace.frames[1].variables[0].value, std::string("5"));
        CHECK_EQ(legacy.state.objectsOnHeap.size(), 1u);
        CHECK_EQ(legacy.state.objectsOnHeap[0].members[0].value, std::string("7"));
    }

    // --- legacy -> v2 -------------------------------------------------------------
    {
        // Numeric keys are sorted numerically, not lexically, and hint an array.
        Stepsnapshot s = snap(0, 1, {arrayView("obj1", {{"10", "a"}, {"2", "b"}, {"1", "c"}})});
        const TTrace t = trace_adapter::fromLegacyTrace({s}, "cpp", "interpreter");
        CHECK_EQ(t.language, std::string("cpp"));
        CHECK_EQ(t.backend, std::string("interpreter"));
        CHECK_EQ(t.steps.size(), 1u);
        const TObject& o = t.steps[0].objects[0];
        CHECK_EQ(o.kindHint, std::string(ck::Array));
        CHECK_EQ(o.elements.size(), 3u);
        CHECK_EQ(o.elements[0].key, std::string("1"));
        CHECK_EQ(o.elements[1].key, std::string("2"));
        CHECK_EQ(o.elements[2].key, std::string("10"));
        CHECK_EQ(o.totalSize, 3);
        CHECK_EQ(t.steps[0].addedIds, (std::vector<std::string>{"obj1"}));
    }
    {
        // Pointer members become reference edges.
        ObjectView node;
        node.objectId = "obj1";
        node.className = "Node";
        MemberInfo m;
        m.name = "next";
        m.type = "Node*";
        m.value = "ptr->obj2";
        node.members.push_back(m);
        const TTrace t = trace_adapter::fromLegacyTrace({snap(0, 1, {node})}, "cpp", "interpreter");
        const TObject& o = t.steps[0].objects[0];
        CHECK_EQ(o.edges.size(), 1u);
        CHECK_EQ(o.edges[0].toId, std::string("obj2"));
        CHECK_EQ(o.edges[0].kind, std::string(ek::Ref));
        CHECK(o.elements[0].value.isRef());
    }
    {
        // Diffs: added / changed / removed across steps.
        Stepsnapshot s0 = snap(0, 1, {arrayView("obj1", {{"0", "1"}})});
        Stepsnapshot s1 = snap(1, 2, {arrayView("obj1", {{"0", "2"}}),
                                      arrayView("obj2", {{"0", "9"}})});
        Stepsnapshot s2 = snap(2, 3, {arrayView("obj1", {{"0", "2"}})});
        const TTrace t = trace_adapter::fromLegacyTrace({s0, s1, s2}, "cpp", "interpreter");
        CHECK(has(t.steps[1].addedIds, "obj2"));
        CHECK(has(t.steps[1].changedIds, "obj1"));
        CHECK(has(t.steps[2].removedIds, "obj2"));
        CHECK(t.steps[2].changedIds.empty());
        CHECK_EQ(t.steps[2].stepIndex, 2);
    }
    {
        // Legacy outermost-first frames come back innermost-first.
        Stepsnapshot s = snap(0, 5, {});
        StackFrameView main;
        main.functionName = "main";
        main.lineNumber = 2;
        StackFrameView foo;
        foo.functionName = "foo";
        foo.lineNumber = 5;
        foo.variables.emplace_back("x", "int", "42");
        s.state.stackTrace.frames = {main, foo};
        const TTrace t = trace_adapter::fromLegacyTrace({s}, "cpp", "interpreter");
        CHECK_EQ(t.steps[0].frames.size(), 2u);
        CHECK_EQ(t.steps[0].frames[0].function, std::string("foo"));
        CHECK_EQ(t.steps[0].frames[0].frameId, std::string("f0"));
        CHECK_EQ(t.steps[0].frames[1].function, std::string("main"));
        CHECK_EQ(t.steps[0].frames[0].locals[0].value.kind, std::string(vk::Int));
    }
}