#include <QCoreApplication>
#include <QDir>
#include <QFile>

#include "trace_json.h"
#include "test_harness.h"

namespace {

std::string rec(const std::string& json) { return std::string("@@DS@@ ") + json; }

TTrace sampleTrace()
{
    TTrace t;
    t.language = "cpp";
    t.backend = "gdb";
    t.stdoutFull = "第一行\nsecond\n";

    TStep s0;
    s0.stepIndex = 0;
    s0.event = ev::Line;
    s0.line = 3;
    s0.function = "main";
    TFrame f;
    f.frameId = "f0";
    f.function = "main";
    f.line = 3;
    f.locals.push_back({"x", "int", TValue::scalar(vk::Int, "3")});
    f.locals.push_back({"p", "Node*", TValue::ref("o1", "ptr->o1")});
    s0.frames.push_back(f);
    TObject o;
    o.id = "o1";
    o.typeName = "std::vector<int>";
    o.kindHint = ck::Array;
    o.kind = ck::Array;
    o.confidence = 1.0;
    o.explanation = "类型直接对应";
    o.truncated = true;
    o.totalSize = 100;
    o.elements.push_back({"0", role::Head, TValue::scalar(vk::Int, "10")});
    o.edges.push_back({"o1", "o2", "next", ek::Next});
    s0.objects.push_back(o);
    s0.addedIds = {"o1"};
    s0.stdoutDelta = "第一行\n";
    t.steps.push_back(s0);

    TStep s1 = s0;
    s1.stepIndex = 1;
    s1.line = 4;
    s1.changedIds = {"o1"};
    s1.stdoutDelta = "second\n";
    s1.diagnostic = "注意";
    t.steps.push_back(s1);

    TDiagnostic d;
    d.kind = TDiagnostic::StepLimit;
    d.line = 7;
    d.message = "达到步数上限";
    t.diagnostics.push_back(d);
    return t;
}

}  // namespace

void testNdjson()
{
    // --- sentinel routing ----------------------------------------------------
    {
        NdjsonCollector c;
        c.feedLine("gdb chatter that is not a record");
        c.feedLine(rec(R"({"type":"meta","language":"python","backend":"python_tracer"})"));
        c.feedLine(rec(R"({"type":"step","line":1,"stdoutDelta":"hi\n"})"));
        c.feedLine(rec(R"({"type":"step","line":2,"stdoutDelta":"there\n"})"));
        CHECK_EQ(c.recordCount(), 3u);
        CHECK(c.parseErrors().empty());
        CHECK_EQ(c.trace().language, std::string("python"));
        CHECK_EQ(c.trace().backend, std::string("python_tracer"));
        CHECK_EQ(c.trace().steps.size(), 2u);
        CHECK_EQ(c.trace().stdoutFull, std::string("hi\nthere\n"));
        CHECK(!c.lineCapHit());
        CHECK(!c.totalCapHit());
    }

    // Steps are renumbered by arrival, and an "end" record closes the stream.
    {
        NdjsonCollector c;
        c.feedLine(rec(R"({"type":"step","stepIndex":99,"line":1})"));
        c.feedLine(rec(R"({"type":"step","stepIndex":42,"line":2})"));
        c.feedLine(rec(R"({"type":"end","stdoutFull":"final output"})"));
        c.feedLine(rec(R"({"type":"step","line":3})"));  // after end: ignored
        CHECK_EQ(c.trace().steps.size(), 2u);
        CHECK_EQ(c.trace().steps[0].stepIndex, 0);
        CHECK_EQ(c.trace().steps[1].stepIndex, 1);
        CHECK_EQ(c.trace().stdoutFull, std::string("final output"));
    }

    // A killed run still yields every step emitted before the kill.
    {
        NdjsonCollector c;
        c.feedLine(rec(R"({"type":"step","line":1})"));
        c.feedLine(rec(R"({"type":"step","line":2})"));
        // no end record
        CHECK_EQ(c.trace().steps.size(), 2u);
        CHECK(c.trace().diagnostics.empty());
    }

    // Malformed and unknown records are counted, not fatal.
    {
        NdjsonCollector c;
        c.feedLine(rec("{not json"));
        c.feedLine(rec(R"({"type":"bogus"})"));
        c.feedLine(rec(R"({"type":"diagnostic","kind":"step_limit","line":5,"message":"cap"})"));
        CHECK_EQ(c.recordCount(), 2u);  // malformed payload never becomes a record
        CHECK_EQ(c.parseErrors().size(), 2u);
        CHECK_EQ(c.trace().diagnostics.size(), 1u);
        CHECK_EQ(c.trace().diagnostics[0].kindName(), std::string("step_limit"));
        CHECK_EQ(c.trace().diagnostics[0].line, 5);
    }

    // Non-string meta/type fields degrade to defaults instead of throwing
    // nlohmann::type_error (crash regression).
    {
        NdjsonCollector c;
        c.feedLine(rec(R"({"type":"meta","language":"python","backend":"python_tracer"})"));
        c.feedLine(rec(R"({"type":"meta","language":123,"backend":true})"));
        c.feedLine(rec(R"({"type":42})"));  // non-string type falls back to "step"
        c.feedLine(rec(R"({"type":"meta","language":null})"));
        c.feedLine(rec(R"({"type":"step","line":1})"));
        CHECK_EQ(c.trace().language, std::string("python"));
        CHECK_EQ(c.trace().backend, std::string("python_tracer"));
        CHECK_EQ(c.trace().steps.size(), 2u);
        CHECK(c.parseErrors().empty());
    }

    // CRLF blobs split cleanly.
    {
        NdjsonCollector c;
        c.feed("chatter\r\n" + rec(R"({"type":"step","line":1})") + "\r\n" +
               rec(R"({"type":"step","line":2})") + "\r\n");
        CHECK_EQ(c.trace().steps.size(), 2u);
        CHECK(c.parseErrors().empty());
    }

    // --- caps ------------------------------------------------------------------
    {
        NdjsonCollector c;
        c.feedLine(std::string(NdjsonCollector::kSentinel) +
                   std::string(NdjsonCollector::kMaxLineBytes + 10, 'x'));
        CHECK(c.lineCapHit());
        CHECK_EQ(c.recordCount(), 0u);
        CHECK_EQ(c.parseErrors().size(), 1u);
        // Smaller records after an oversized one still get through.
        c.feedLine(rec(R"({"type":"step","line":1})"));
        CHECK_EQ(c.trace().steps.size(), 1u);
    }
    {
        NdjsonCollector c;
        const std::string megabyte(NdjsonCollector::kMaxLineBytes, 'x');  // plain chatter
        for (int i = 0; i < 17; ++i) c.feedLine(megabyte);
        CHECK(c.totalCapHit());
        CHECK_EQ(c.trace().diagnostics.size(), 1u);
        CHECK(contains(c.trace().diagnostics[0].message, "16 MB"));
        const size_t before = c.recordCount();
        c.feedLine(rec(R"({"type":"step","line":1})"));
        CHECK_EQ(c.recordCount(), before);  // everything after the cap is dropped
    }

    // --- JSON roundtrip -----------------------------------------------------------
    {
        const TTrace t = sampleTrace();
        const std::string text = trace_json::serializeTrace(t);
        const TTrace back = trace_json::parseTraceFile(text);
        CHECK_EQ(back.language, t.language);
        CHECK_EQ(back.backend, t.backend);
        CHECK_EQ(back.stdoutFull, t.stdoutFull);
        CHECK_EQ(back.steps.size(), t.steps.size());
        CHECK_EQ(back.diagnostics.size(), 1u);
        CHECK_EQ(back.diagnostics[0].kindName(), std::string("step_limit"));
        CHECK_EQ(back.diagnostics[0].message, t.diagnostics[0].message);
        const TStep& s = back.steps[0];
        CHECK_EQ(s.line, 3);
        CHECK_EQ(s.frames.size(), 1u);
        CHECK_EQ(s.frames[0].locals.size(), 2u);
        CHECK(s.frames[0].locals[1].value.isRef());
        CHECK_EQ(s.frames[0].locals[1].value.targetId(), std::string("o1"));
        CHECK_EQ(s.objects.size(), 1u);
        const TObject& o = s.objects[0];
        CHECK_EQ(o.typeName, t.steps[0].objects[0].typeName);
        CHECK_EQ(o.kind, std::string(ck::Array));
        CHECK(o.truncated);
        CHECK_EQ(o.totalSize, 100);
        CHECK_EQ(o.elements[0].role, std::string(role::Head));
        CHECK_EQ(o.edges.size(), 1u);
        CHECK_EQ(o.edges[0].kind, std::string(ek::Next));
        CHECK_EQ(s.addedIds, (std::vector<std::string>{"o1"}));
        CHECK_EQ(back.steps[1].diagnostic, std::string("注意"));
    }
    {
        const TTrace t = trace_json::parseTraceFile("{this is not valid JSON");
        CHECK_EQ(t.diagnostics.size(), 1u);
        CHECK(contains(t.diagnostics[0].message, "not valid JSON"));
        CHECK(t.steps.empty());
    }
    // Valid JSON that is not an object gets an honest diagnostic, not an
    // empty trace masquerading as a recording with no steps.
    for (const char* text : {"[1,2]", "\"x\"", "null", "42"}) {
        const TTrace t = trace_json::parseTraceFile(text);
        CHECK_EQ(t.diagnostics.size(), 1u);
        CHECK(contains(t.diagnostics[0].message, "not a JSON object"));
        CHECK(t.steps.empty());
    }

    // --- coercion helpers degrade, never throw --------------------------------
    {
        NdjsonCollector c;
        // str() dumps non-string scalars/objects as text; num() ignores strings.
        c.feedLine(rec(R"({"type":"step","function":123,"line":"7","diagnostic":{"a":1}})"));
        CHECK_EQ(c.trace().steps.size(), 1u);
        const TStep& s = c.trace().steps[0];
        CHECK_EQ(s.function, std::string("123"));
        CHECK_EQ(s.line, 0);
        CHECK_EQ(s.diagnostic, std::string(R"({"a":1})"));
        CHECK(c.parseErrors().empty());
    }
    {
        // Missing "value" on a local/element yields a default Unknown value.
        NdjsonCollector c;
        c.feedLine(rec(R"({"type":"step","frames":[{"frameId":"f0","function":"main","line":1,)"
                       R"("locals":[{"name":"x","type":"int"}]}],)"
                       R"("objects":[{"id":"o1","typeName":"T","elements":[{"key":"0","role":""}]}]})"));
        CHECK_EQ(c.trace().steps.size(), 1u);
        const TStep& s = c.trace().steps[0];
        CHECK_EQ(s.frames.size(), 1u);
        CHECK_EQ(s.frames[0].locals.size(), 1u);
        CHECK_EQ(s.frames[0].locals[0].value.kind, std::string(vk::Unknown));
        CHECK(s.frames[0].locals[0].value.display.empty());
        CHECK_EQ(s.objects[0].elements[0].value.kind, std::string(vk::Unknown));
    }
    {
        // Unknown value/object/edge kinds pass through as strings; a missing or
        // null edge kind falls back to ref, a non-string scalar is dumped as text.
        NdjsonCollector c;
        c.feedLine(rec(R"({"type":"step","objects":[{"id":"o1","typeName":"T","kind":"weird",)"
                       R"("elements":[{"key":"0","role":"","value":{"kind":"banana","display":"x"}}],)"
                       R"("edges":[{"fromId":"o1","toId":"o2","label":"e","kind":"bogus"},)"
                       R"({"fromId":"o1","toId":"o3","label":"f"},)"
                       R"({"fromId":"o1","toId":"o4","label":"g","kind":null},)"
                       R"({"fromId":"o1","toId":"o5","label":"h","kind":5}]}]})"));
        const TObject& o = c.trace().steps[0].objects[0];
        CHECK_EQ(o.kind, std::string("weird"));
        CHECK_EQ(o.elements[0].value.kind, std::string("banana"));
        CHECK_EQ(o.edges[0].kind, std::string("bogus"));
        CHECK_EQ(o.edges[1].kind, std::string(ek::Ref));
        CHECK_EQ(o.edges[2].kind, std::string(ek::Ref));
        CHECK_EQ(o.edges[3].kind, std::string("5"));
    }
    {
        // flag()/num() reject wrong types: truncated stays false, totalSize 0.
        NdjsonCollector c;
        c.feedLine(rec(R"({"type":"step","objects":[{"id":"o1","typeName":"T","truncated":"yes","totalSize":"9"}]})"));
        const TObject& o = c.trace().steps[0].objects[0];
        CHECK(!o.truncated);
        CHECK_EQ(o.totalSize, 0);
    }
    {
        // Non-object sentinel payloads are skipped, not counted as records.
        NdjsonCollector c;
        c.feedLine(rec("[1,2]"));
        c.feedLine(rec("42"));
        c.feedLine(rec("\"x\""));
        c.feedLine(rec("null"));
        CHECK_EQ(c.recordCount(), 0u);
        CHECK_EQ(c.parseErrors().size(), 4u);
        CHECK(c.trace().steps.empty());
    }
    {
        // Unknown diagnostic kind falls back to runtime_error; missing line is -1.
        NdjsonCollector c;
        c.feedLine(rec(R"({"type":"diagnostic","kind":"nonsense","line":3,"message":"m"})"));
        c.feedLine(rec(R"({"type":"diagnostic","kind":"timeout","message":"t"})"));
        CHECK_EQ(c.trace().diagnostics.size(), 2u);
        CHECK_EQ(c.trace().diagnostics[0].kindName(), std::string("runtime_error"));
        CHECK_EQ(c.trace().diagnostics[0].line, 3);
        CHECK_EQ(c.trace().diagnostics[1].kindName(), std::string("timeout"));
        CHECK_EQ(c.trace().diagnostics[1].line, -1);
    }

    // --- golden roundtrip is stable -------------------------------------------
    {
        QDir dir(QCoreApplication::applicationDirPath());
        QString goldenDir;
        for (int i = 0; i < 8; ++i) {
            if (dir.exists(QStringLiteral("tests/golden"))) {
                goldenDir = dir.absoluteFilePath(QStringLiteral("tests/golden"));
                break;
            }
            if (!dir.cdUp()) break;
        }
        if (!goldenDir.isEmpty()) {
            for (const char* name : {"interp_sum.interpreter.json", "list_append.python.json"}) {
                QFile f(goldenDir + QLatin1String("/") + QLatin1String(name));
                if (!f.open(QIODevice::ReadOnly)) continue;
                const std::string text = f.readAll().toStdString();
                f.close();
                const TTrace t = trace_json::parseTraceFile(text);
                CHECK(t.diagnostics.empty());
                CHECK(!t.steps.empty());
                const std::string s1 = trace_json::serializeTrace(t);
                const TTrace t2 = trace_json::parseTraceFile(s1);
                CHECK_EQ(trace_json::serializeTrace(t2), s1);
            }
        }
    }

    // --- classViews additive contract ------------------------------------------
    {
        TTrace t;
        t.language = "cpp";
        t.backend = "interpreter";
        const std::string base = trace_json::serializeTrace(t);
        CHECK(base.find("classViews") == std::string::npos);

        ClassView c;
        c.classname = "Node";
        c.inheritance_depth = 0;
        MemberInfo m;
        m.name = "val"; m.type = "int"; m.isMethod = false; m.accessLevel = "public";
        c.members.push_back(m);
        MemberInfo fn;
        fn.name = "get"; fn.type = "int"; fn.isMethod = true; fn.accessLevel = "public";
        c.methods.push_back(fn);
        c.derived_classes = {"Leaf"};
        c.vtable["get"] = "Node::get";
        t.classViews.push_back(c);
        const std::string with = trace_json::serializeTrace(t);
        CHECK(with.find("classViews") != std::string::npos);
        const TTrace back = trace_json::parseTraceFile(with);
        CHECK_EQ(back.classViews.size(), 1u);
        CHECK_EQ(back.classViews[0].classname, std::string("Node"));
        CHECK_EQ(back.classViews[0].members.size(), 1u);
        CHECK(!back.classViews[0].members[0].isMethod);
        CHECK_EQ(back.classViews[0].methods.size(), 1u);
        CHECK(back.classViews[0].methods[0].isMethod);
        CHECK_EQ(back.classViews[0].derived_classes.size(), 1u);
        CHECK_EQ(back.classViews[0].vtable.at("get"), std::string("Node::get"));
        CHECK_EQ(trace_json::serializeTrace(back), with);

        // Missing key parses to empty; malformed entries degrade, never throw.
        const TTrace none = trace_json::parseTraceFile(base);
        CHECK(none.classViews.empty());
        const TTrace bad = trace_json::parseTraceFile(
            R"({"classViews":[{"classname":7,"members":"x","vtable":{"a":1,"b":"ok"},"inheritance_depth":"2"}]})");
        CHECK_EQ(bad.classViews.size(), 1u);
        CHECK_EQ(bad.classViews[0].classname, std::string("7"));
        CHECK(bad.classViews[0].members.empty());
        CHECK_EQ(bad.classViews[0].inheritance_depth, 0);
        CHECK_EQ(bad.classViews[0].vtable.size(), 1u);
        CHECK_EQ(bad.classViews[0].vtable.at("b"), std::string("ok"));
    }
}