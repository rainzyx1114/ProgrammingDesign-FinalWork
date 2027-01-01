#include <QString>
#include <QTemporaryDir>

#include <chrono>
#include <filesystem>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "backend_support.h"
#include "test_harness.h"
#include "trace_json.h"

namespace fs = std::filesystem;

namespace {

std::string rec(const std::string& json) { return std::string("@@DS@@ ") + json; }

// libstdc++'s last_write_time setter opens directories with GENERIC_WRITE,
// which Windows denies; FILE_WRITE_ATTRIBUTES + BACKUP_SEMANTICS works.
void setDirHoursAgo(const fs::path& p, int hours)
{
#ifdef _WIN32
    HANDLE h = CreateFileW(p.wstring().c_str(), FILE_WRITE_ATTRIBUTES,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    u.QuadPart -= static_cast<ULONGLONG>(hours) * 3600ULL * 10000000ULL;
    ft.dwLowDateTime = u.LowPart;
    ft.dwHighDateTime = u.HighPart;
    SetFileTime(h, nullptr, nullptr, &ft);
    CloseHandle(h);
#else
    std::error_code ec;
    fs::last_write_time(p, fs::file_time_type::clock::now() - std::chrono::hours(hours), ec);
#endif
}

}  // namespace

void testBackendSupport()
{
    // --- path helpers -----------------------------------------------------------
    {
        CHECK_EQ(pathJoin("", "b"), std::string("b"));
        CHECK_EQ(pathJoin("a", ""), std::string("a"));
        CHECK(!pathJoin("a", "b").empty());

        QTemporaryDir dir;
        CHECK(dir.isValid());
        const std::string p = pathJoin(dir.path().toStdString(), "f.txt");
        std::string err;
        CHECK(writeTextFile(p, "内容\n", &err));
        std::string out;
        CHECK(readTextFile(p, &out, &err));
        CHECK_EQ(out, std::string("内容\n"));
        CHECK(!readTextFile(p + ".missing", &out, &err));
        CHECK(contains(err, "无法读取文件"));
        // writeTextFile does not create parent directories.
        CHECK(!writeTextFile(pathJoin(dir.path().toStdString(), "no/such/dir/f.txt"), "x", &err));
        CHECK(contains(err, "无法写入文件"));
    }

    // --- workspace creation + prune keeps 12 --------------------------------------
    {
        QTemporaryDir dir;
        CHECK(dir.isValid());
        const fs::path runsRoot = fs::path(dir.path().toStdString()) / "build" / "runs";
        fs::create_directories(runsRoot);
        for (int i = 0; i < 15; ++i) {
            const fs::path d = runsRoot / ("r" + std::to_string(i));
            fs::create_directories(d);
            setDirHoursAgo(d, 20 - i);
        }

        RunRequest req;
        req.tools.repoRoot = dir.path().toStdString();
        req.language = "cpp";
        req.source = "int main(){}";
        const RunWorkspace ws = createRunWorkspace(req);
        CHECK(ws.valid);
        CHECK(ws.error.empty());
        CHECK(contains(ws.sourcePath, "main.cpp"));
        std::string text;
        CHECK(readTextFile(ws.sourcePath, &text, nullptr));
        CHECK_EQ(text, std::string("int main(){}"));

        size_t count = 0;
        for (const auto& e : fs::directory_iterator(runsRoot))
            if (e.is_directory()) ++count;
        CHECK_EQ(count, 13u);  // 15 - 3 oldest pruned + 1 new
        CHECK(!fs::exists(runsRoot / "r0"));
        CHECK(!fs::exists(runsRoot / "r1"));
        CHECK(!fs::exists(runsRoot / "r2"));
        CHECK(fs::exists(runsRoot / "r14"));

        discardRunWorkspace(ws);
        CHECK(!fs::exists(fs::path(ws.dir)));
    }
    {
        QTemporaryDir dir;
        RunRequest req;
        req.tools.repoRoot = dir.path().toStdString();
        req.language = "python";
        req.source = "x = 1\n";
        const RunWorkspace ws = createRunWorkspace(req);
        CHECK(ws.valid);
        CHECK(contains(ws.sourcePath, "main.py"));
    }
    {
        // Explicit workDir bypasses the runs root entirely.
        QTemporaryDir dir;
        RunRequest req;
        req.workDir = pathJoin(dir.path().toStdString(), "explicit");
        req.language = "cpp";
        req.source = "x";
        const RunWorkspace ws = createRunWorkspace(req);
        CHECK(ws.valid);
        CHECK_EQ(ws.dir, req.workDir);
    }
    {
        // repoRoot pointing at a regular file: honest error, no crash.
        QTemporaryDir dir;
        const std::string filePath = pathJoin(dir.path().toStdString(), "afile");
        CHECK(writeTextFile(filePath, "x", nullptr));
        RunRequest req;
        req.tools.repoRoot = filePath;
        req.source = "x";
        const RunWorkspace ws = createRunWorkspace(req);
        CHECK(!ws.valid);
        CHECK(contains(ws.error, "无法创建运行目录"));
        discardRunWorkspace(ws);  // no-op on invalid workspace
    }

    // --- collectTracerOutput ---------------------------------------------------------
    {
        ProcessResult res;
        res.exitCode = 0;
        res.stdoutText = "gdb chatter\n" +
                         rec(R"({"type":"meta","language":"python","backend":"python_tracer"})") + "\n" +
                         rec(R"({"type":"step","line":1,"stdoutDelta":"hi\n"})") + "\n" +
                         rec(R"({"type":"end","stdoutFull":"hi\n"})") + "\n";
        TTrace trace;
        collectTracerOutput(res, trace);
        CHECK_EQ(trace.language, std::string("python"));
        CHECK_EQ(trace.backend, std::string("python_tracer"));
        CHECK_EQ(trace.steps.size(), 1u);
        CHECK_EQ(trace.stdoutFull, std::string("hi\n"));
        CHECK(trace.diagnostics.empty());
    }
    {
        // Pre-set language/backend are not overwritten by the meta record.
        ProcessResult res;
        res.exitCode = 0;
        res.stdoutText = rec(R"({"type":"meta","language":"python","backend":"python_tracer"})") + "\n";
        TTrace trace;
        trace.language = "cpp";
        trace.backend = "gdb";
        collectTracerOutput(res, trace);
        CHECK_EQ(trace.language, std::string("cpp"));
        CHECK_EQ(trace.backend, std::string("gdb"));
    }
    {
        ProcessResult res;
        res.spawnFailed = true;
        res.errorMessage = "CreateProcessW failed (error 2) for: x";
        res.exitCode = -1;
        TTrace trace;
        collectTracerOutput(res, trace);
        CHECK_EQ(trace.diagnostics.size(), 1u);  // early return: no exit-code diagnostic
        CHECK_EQ(trace.diagnostics[0].kindName(), std::string("backend_unavailable"));
        CHECK(contains(trace.diagnostics[0].message, "无法启动子进程"));
    }
    {
        ProcessResult res;
        res.timedOut = true;
        res.exitCode = 1;
        res.stdoutText = rec(R"({"type":"step","line":1})") + "\n" +
                         rec(R"({"type":"step","line":2})") + "\n";
        TTrace trace;
        collectTracerOutput(res, trace);
        CHECK_EQ(trace.steps.size(), 2u);  // steps before the kill survive
        CHECK_EQ(trace.diagnostics.size(), 1u);
        CHECK_EQ(trace.diagnostics[0].kindName(), std::string("timeout"));
    }
    {
        ProcessResult res;
        res.exitCode = 3;
        res.stderrText = std::string(3000, 'e');
        TTrace trace;
        collectTracerOutput(res, trace);
        CHECK_EQ(trace.diagnostics.size(), 1u);
        CHECK_EQ(trace.diagnostics[0].kindName(), std::string("runtime_error"));
        CHECK(contains(trace.diagnostics[0].message, "退出码 3"));
        CHECK(contains(trace.diagnostics[0].message, "(已截断)"));
        CHECK(trace.diagnostics[0].message.size() < 2200u);
    }
    {
        // A RuntimeError already reported by the tracer is not duplicated.
        ProcessResult res;
        res.exitCode = 3;
        TTrace trace;
        TDiagnostic prior;
        prior.kind = TDiagnostic::RuntimeError;
        prior.message = "already reported";
        trace.diagnostics.push_back(prior);
        collectTracerOutput(res, trace);
        CHECK_EQ(trace.diagnostics.size(), 1u);
    }
    {
        ProcessResult res;
        res.exitCode = 0;
        res.outputCapHit = true;
        TTrace trace;
        collectTracerOutput(res, trace);
        CHECK_EQ(trace.diagnostics.size(), 1u);
        CHECK_EQ(trace.diagnostics[0].kindName(), std::string("step_limit"));
        CHECK(contains(trace.diagnostics[0].message, "16 MB"));
    }
    {
        // Collector total cap (17 x 1MB chatter): the collector reports the cap
        // itself, and collectTracerOutput adds its user-facing step_limit.
        ProcessResult res;
        res.exitCode = 0;
        const std::string megabyte(NdjsonCollector::kMaxLineBytes, 'x');
        for (int i = 0; i < 17; ++i) res.stdoutText += megabyte + "\n";
        TTrace trace;
        collectTracerOutput(res, trace);
        CHECK_EQ(trace.diagnostics.size(), 2u);
        bool sawCollector = false, sawBackend = false;
        for (const auto& d : trace.diagnostics) {
            if (contains(d.message, "16 MB cap")) sawCollector = true;
            if (d.kindName() == "step_limit" && contains(d.message, "追踪输出超过上限"))
                sawBackend = true;
        }
        CHECK(sawCollector);
        CHECK(sawBackend);
    }

    // --- parseCompilerError -----------------------------------------------------------
    {
        TDiagnostic d;
        CHECK(parseCompilerError(
            "D:\\x\\main.cpp:7:12: error: 'x' was not declared in this scope", &d));
        CHECK_EQ(d.kindName(), std::string("compile_error"));
        CHECK_EQ(d.line, 7);
        CHECK_EQ(d.message, std::string("'x' was not declared in this scope"));
    }
    {
        TDiagnostic d;
        CHECK(parseCompilerError("main.cpp:7: fatal error: vector: No such file or directory", &d));
        CHECK_EQ(d.line, 7);
        CHECK(contains(d.message, "No such file"));
    }
    {
        TDiagnostic d;
        CHECK(parseCompilerError("main.cpp:9: error: no column here", &d));
        CHECK_EQ(d.line, 9);
    }
    {
        TDiagnostic d;
        CHECK(parseCompilerError("main.cpp:9:3: error: bad\r\nmore text", &d));
        CHECK_EQ(d.message, std::string("bad"));
    }
    {
        TDiagnostic d;
        CHECK(!parseCompilerError("just some text without diagnostics", &d));
        CHECK(!parseCompilerError("D:\\x\\main.cpp", &d));  // drive colon is not a line number
    }
}