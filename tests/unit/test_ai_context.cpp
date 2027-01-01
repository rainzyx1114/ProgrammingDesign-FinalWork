#include <nlohmann/json.hpp>

#include "ai_context_builder.h"
#include "ai_retrieval.h"
#include "test_harness.h"

namespace {

TTrace synthTrace()
{
    TTrace t;
    t.language = "cpp";
    t.backend = "gdb";
    t.stdoutFull = "hello\n";

    auto frame = [](int x, int line) {
        TFrame f;
        f.frameId = "f0";
        f.function = "main";
        f.line = line;
        f.locals.push_back({"x", "int", TValue::scalar(vk::Int, std::to_string(x))});
        return f;
    };
    auto vec = [](int n) {
        TObject o;
        o.id = "o1";
        o.typeName = "std::vector<int>";
        o.kind = ck::Array;
        for (int i = 0; i < n; ++i)
            o.elements.push_back({std::to_string(i), "", TValue::scalar(vk::Int, std::to_string(i * 10))});
        return o;
    };

    TStep s0;
    s0.stepIndex = 0;
    s0.event = ev::Line;
    s0.line = 1;
    s0.function = "main";
    s0.frames.push_back(frame(3, 1));
    s0.objects.push_back(vec(1));
    s0.addedIds = {"o1"};
    t.steps.push_back(s0);

    TStep s1;
    s1.stepIndex = 1;
    s1.event = ev::Line;
    s1.line = 2;
    s1.function = "main";
    s1.frames.push_back(frame(5, 2));
    s1.objects.push_back(vec(2));
    s1.changedIds = {"o1"};
    t.steps.push_back(s1);

    TStep s2;
    s2.stepIndex = 2;
    s2.event = ev::Exception;
    s2.line = 5;
    s2.function = "main";
    s2.frames.push_back(frame(5, 5));
    s2.objects.push_back(vec(2));
    s2.diagnostic = "runtime_error";
    t.steps.push_back(s2);

    TDiagnostic d;
    d.kind = TDiagnostic::RuntimeError;
    d.line = 5;
    d.message = "boom";
    t.diagnostics.push_back(d);
    return t;
}

std::string chineseBytes(size_t bytes)
{
    std::string s;
    while (s.size() + 3 <= bytes) s += "中";
    return s;
}

}  // namespace

void testAiContext()
{
    const TTrace trace = synthTrace();

    // --- grounded context -------------------------------------------------------
    {
        ai_context::Input in;
        in.source = "int x = 3;\nx = 5;\n";
        in.language = "cpp";
        in.trace = &trace;
        in.currentStep = 1;
        const std::string ctx = ai_context::build(in);
        CHECK(contains(ctx, "语言: cpp"));
        CHECK(contains(ctx, "=== 源代码 ==="));
        CHECK(contains(ctx, "后端: gdb"));
        CHECK(contains(ctx, "【前序】"));
        CHECK(contains(ctx, "【当前步】"));
        CHECK(contains(ctx, "【后续】"));
        CHECK(contains(ctx, "=== 数据结构摘要 ==="));
        CHECK(contains(ctx, "=== 程序输出（最近 10 行）==="));
        CHECK(contains(ctx, "=== 诊断信息 ==="));
        CHECK(contains(ctx, "runtime_error 第5行: boom"));
        CHECK(ctx.size() < 14000);
    }
    {
        ai_context::Input in;
        in.trace = &trace;
        in.currentStep = -1;  // whole-run overview
        const std::string ctx = ai_context::build(in);
        CHECK(contains(ctx, "【首步】"));
        CHECK(contains(ctx, "【末步】"));
        CHECK(contains(ctx, "数据结构摘要（程序结束时）"));
    }
    {
        ai_context::Input in;
        in.trace = &trace;
        in.currentStep = 0;
        in.entries = {{"标题A", "内容A"}, {"标题B", "内容B"}, {"标题C", "内容C"}};
        const std::string ctx = ai_context::build(in);
        CHECK(contains(ctx, "=== 知识库/错题本条目：标题A ==="));
        CHECK(contains(ctx, "=== 知识库/错题本条目：标题B ==="));
        CHECK(!contains(ctx, "标题C"));  // at most two entries
    }

    // Regression: byte-budget truncation of Chinese text must stay on UTF-8
    // character boundaries, or nlohmann's strict serializer throws type_error.316.
    {
        ai_context::Input in;
        in.source = chineseBytes(20000);
        in.language = "cpp";
        in.trace = &trace;
        in.currentStep = 1;
        in.entries = {{"中文条目", chineseBytes(3000)}};
        const std::string ctx = ai_context::build(in);
        CHECK(ctx.size() < 14000);
        bool dumped = true;
        try {
            const nlohmann::json j{{"context", ctx}};
            (void)j.dump();
        } catch (const nlohmann::json::exception&) {
            dumped = false;
        }
        CHECK(dumped);
    }

    // --- offline explanation -------------------------------------------------------
    {
        const std::string s1 = ai_context::offlineExplain(trace, 1);
        CHECK(contains(s1, "【离线模式】"));
        CHECK(contains(s1, "变化：x 由 3 变为 5"));
        CHECK(contains(s1, "对象 o1 内容更新"));
        CHECK(contains(s1, "runtime_error（第 5 行）"));

        const std::string s0 = ai_context::offlineExplain(trace, 0);
        CHECK(contains(s0, "新增对象 o1"));

        const std::string bad = ai_context::offlineExplain(trace, 99);
        CHECK(contains(bad, "没有可讲解的执行步"));
        const std::string neg = ai_context::offlineExplain(trace, -1);
        CHECK(contains(neg, "没有可讲解的执行步"));
    }

    // --- retrieval ------------------------------------------------------------------
    {
        const auto tokens = ai_retrieval::tokenize("Hello WORLD 链表");
        CHECK(has(tokens, "hello"));
        CHECK(has(tokens, "world"));
        CHECK(has(tokens, "链表"));
    }
    {
        const std::vector<ai_retrieval::Doc> docs = {
            {"空指针解引用", "段错误 指针 解引用 null 崩溃"},
            {"KeyError", "字典 键 不存在 KeyError 异常"},
            {"RecursionError", "递归 深度 超过 限制 栈溢出"},
        };
        const auto hits = ai_retrieval::rank(docs, "segfault 空指针 段错误", 2);
        CHECK(!hits.empty());
        if (!hits.empty()) {
            CHECK_EQ(hits[0].index, 0u);
            CHECK(hits[0].score > 0.0);
        }
        const auto keyHits = ai_retrieval::rank(docs, "KeyError 字典", 2);
        CHECK(!keyHits.empty() && keyHits[0].index == 1u);

        // Deterministic, bounded, and no zero-score noise.
        const auto again = ai_retrieval::rank(docs, "segfault 空指针 段错误", 2);
        CHECK_EQ(again.size(), hits.size());
        for (size_t i = 0; i < again.size() && i < hits.size(); ++i) {
            CHECK_EQ(again[i].index, hits[i].index);
            CHECK_EQ(again[i].score, hits[i].score);
        }
        CHECK(ai_retrieval::rank(docs, "segfault 空指针 段错误", 1).size() <= 1u);
        CHECK(ai_retrieval::rank(docs, "", 2).empty());
        CHECK(ai_retrieval::rank({}, "指针", 2).empty());
        for (const auto& h : ai_retrieval::rank(docs, "递归", 3)) CHECK(h.score > 0.0);
    }

    // --- grounded context degenerate inputs ---------------------------------------
    {
        ai_context::Input in;
        in.source = "int x = 1;\n";
        in.language = "cpp";
        in.trace = nullptr;
        const std::string ctx = ai_context::build(in);
        CHECK(contains(ctx, "语言: cpp"));
        CHECK(contains(ctx, "=== 源代码 ==="));
        CHECK(!contains(ctx, "后端:"));
    }
    {
        // No steps: no step sections, but diagnostics still surface. A diagnostic
        // with line <= 0 omits the "第N行" locator instead of printing 第0行.
        TTrace empty;
        TDiagnostic d0;
        d0.kind = TDiagnostic::RuntimeError;
        d0.line = 0;
        d0.message = "zero";
        TDiagnostic dn;
        dn.kind = TDiagnostic::Timeout;
        dn.line = -1;
        dn.message = "neg";
        empty.diagnostics = {d0, dn};
        ai_context::Input in;
        in.trace = &empty;
        in.currentStep = 0;
        const std::string ctx = ai_context::build(in);
        CHECK(!contains(ctx, "【当前步】"));
        CHECK(!contains(ctx, "【首步】"));
        CHECK(contains(ctx, "=== 诊断信息 ==="));
        CHECK(contains(ctx, "runtime_error"));
        CHECK(!contains(ctx, "第0行"));
        CHECK(!contains(ctx, "第-1行"));
    }
    {
        // currentStep at or past the end falls back to the whole-run overview.
        for (int cur : {3, 8}) {
            ai_context::Input in;
            in.trace = &trace;
            in.currentStep = cur;
            const std::string ctx = ai_context::build(in);
            CHECK(contains(ctx, "【首步】"));
            CHECK(contains(ctx, "【末步】"));
        }
    }
    {
        TTrace t2 = synthTrace();
        t2.diagnostics[0].line = 0;
        const std::string s = ai_context::offlineExplain(t2, 1);
        CHECK(contains(s, "runtime_error"));
        CHECK(!contains(s, "（第 0 行）"));
        const TTrace noSteps;
        CHECK(contains(ai_context::offlineExplain(noSteps, 0), "没有可讲解的执行步"));
    }
    {
        ai_context::Input in;
        in.source = chineseBytes(20000);
        in.language = "cpp";
        in.trace = &trace;
        in.currentStep = 1;
        CHECK(contains(ai_context::build(in), "中间省略"));
    }

    // --- retrieval degenerate inputs ------------------------------------------------
    {
        const std::vector<ai_retrieval::Doc> docs = {{"空指针", "段错误 指针 解引用"}};
        CHECK(ai_retrieval::rank(docs, "指针", 0).empty());
        CHECK(ai_retrieval::rank(docs, "指针", -1).empty());
    }
    {
        // Invalid and truncated UTF-8 is skipped, never crashes the tokenizer.
        const auto toks = ai_retrieval::tokenize(std::string("\xff\xfe abc"));
        CHECK(has(toks, "abc"));
        (void)ai_retrieval::tokenize(std::string("\xe4\xb8"));  // truncated 3-byte seq
        const std::vector<ai_retrieval::Doc> bad = {{"标题", std::string("\xff abc 指针")}};
        CHECK(!ai_retrieval::rank(bad, "abc", 2).empty());
    }
    {
        // Empty titles contribute nothing; a wholly empty doc is skipped.
        const std::vector<ai_retrieval::Doc> et = {{"", "指针 解引用"}, {"", ""}};
        const auto eh = ai_retrieval::rank(et, "指针", 5);
        CHECK_EQ(eh.size(), 1u);
        if (!eh.empty()) CHECK_EQ(eh[0].index, 0u);
    }
    {
        const std::vector<ai_retrieval::Doc> cj = {{"链表反转", "链表 反转 指针"}, {"栈", "栈 溢出"}};
        const auto ch = ai_retrieval::rank(cj, "链表", 2);
        CHECK(!ch.empty() && ch[0].index == 0u);
    }
}