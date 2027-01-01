#include <QCoreApplication>
#include <QString>
#include <QTemporaryDir>

#include <atomic>
#include <chrono>
#include <thread>

#include <nlohmann/json.hpp>

#include "process_runner.h"
#include "test_harness.h"

namespace {

std::string argEchoPath()
{
#ifdef _WIN32
    const QString name = QStringLiteral("/arg_echo.exe");
#else
    const QString name = QStringLiteral("/arg_echo");
#endif
    return (QCoreApplication::applicationDirPath() + name).toStdString();
}

std::string trimmed(std::string s)
{
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    return s;
}

ProcessSpec echoSpec(std::vector<std::string> args)
{
    ProcessSpec spec;
    spec.argv = {argEchoPath()};
    spec.argv.insert(spec.argv.end(), args.begin(), args.end());
    spec.timeoutMs = 10000;
    return spec;
}

}  // namespace

void testProcessRunner()
{
    // --- spawn failure paths ---------------------------------------------------
    {
        ProcessSpec spec;  // empty argv
        const ProcessResult r = runProcess(spec);
        CHECK(r.spawnFailed);
        CHECK_EQ(r.errorMessage, std::string("empty argv"));
        CHECK(!r.ok());
    }
    {
        ProcessSpec spec;
        spec.argv = {argEchoPath() + ".nonexistent"};
        spec.timeoutMs = 5000;
        const ProcessResult r = runProcess(spec);
        CHECK(!r.ok());
#ifdef _WIN32
        CHECK(r.spawnFailed);
        CHECK(contains(r.errorMessage, "CreateProcessW failed"));
#else
        // execvp failure surfaces as exit 127, not spawnFailed.
        CHECK_EQ(r.exitCode, 127);
#endif
    }

    // --- argv quoting round-trip -------------------------------------------------
    {
        const std::vector<std::string> payload = {"a b",   "a\"b",  "a\\\"b", "trail\\",
                                                  "",      "中文",  "a\tb",   "a\nb"};
        const ProcessResult r = runProcess(echoSpec(payload));
        CHECK(r.ok());
        const auto j = nlohmann::json::parse(r.stdoutText, nullptr, false);
        CHECK(!j.is_discarded());
        if (!j.is_discarded())
            CHECK_EQ(j.get<std::vector<std::string>>(), payload);
    }

    // --- exit code / stderr ------------------------------------------------------
    {
        const ProcessResult r = runProcess(echoSpec({"--exit", "7"}));
        CHECK_EQ(r.exitCode, 7);
        CHECK(!r.spawnFailed);
        CHECK(!r.ok());
    }
    {
        const ProcessResult r = runProcess(echoSpec({"--stderr", "警告 text"}));
        CHECK(r.ok());
        CHECK(contains(r.stderrText, "警告 text"));
        CHECK(trimmed(r.stdoutText).empty());
    }

    // --- timeout ------------------------------------------------------------------
    {
        ProcessSpec spec = echoSpec({"--sleep", "30000"});
        spec.timeoutMs = 300;
        const auto t0 = std::chrono::steady_clock::now();
        const ProcessResult r = runProcess(spec);
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::steady_clock::now() - t0).count();
        CHECK(r.timedOut);
        CHECK(!r.ok());
        CHECK(elapsed < 5000);
        CHECK(contains(r.stdoutText, "before"));
        CHECK(!contains(r.stdoutText, "after"));
    }

    // --- cancellation ---------------------------------------------------------------
    {
        ProcessSpec spec = echoSpec({"--sleep", "30000"});
        spec.timeoutMs = 30000;
        std::atomic<bool> stop{false};
        spec.cancelFlag = &stop;
        std::thread stopper([&stop] {
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
            stop.store(true);
        });
        const ProcessResult r = runProcess(spec);
        stopper.join();
        CHECK(r.cancelled);
        CHECK(!r.timedOut);
        CHECK(!r.ok());
    }

    // --- output caps -----------------------------------------------------------------
    {
        ProcessSpec spec = echoSpec({"--flood", "200000"});
        spec.maxOutputBytes = 64000;
        const ProcessResult r = runProcess(spec);
        CHECK(r.outputCapHit);
        CHECK_EQ(r.stdoutText.size(), 64000u);
        CHECK_EQ(r.exitCode, 0);  // child still completes; excess is drained, not blocked
    }
    {
        ProcessSpec spec = echoSpec({"--flood-err", "200000"});
        spec.maxOutputBytes = 64000;
        const ProcessResult r = runProcess(spec);
        CHECK(r.outputCapHit);
        CHECK_EQ(r.stderrText.size(), 64000u);
        CHECK(r.stdoutText.empty());  // caps are per-stream
    }

    // --- stdin ------------------------------------------------------------------------
    {
        ProcessSpec spec = echoSpec({"--cat"});
        spec.stdinText = "你好 stdin\nline2\n";
        const ProcessResult r = runProcess(spec);
        CHECK(r.ok());
        CHECK_EQ(r.stdoutText, spec.stdinText);
    }
    {
        ProcessSpec spec = echoSpec({"--cat"});  // empty stdin: child must see EOF
        const ProcessResult r = runProcess(spec);
        CHECK(r.ok());
        CHECK(r.stdoutText.empty());
    }

    // --- environment / workDir -----------------------------------------------------------
    {
        ProcessSpec spec = echoSpec({"--print-path"});
        spec.prependPath = {"X:/fake-dir"};
        const ProcessResult r = runProcess(spec);
        CHECK(r.ok());
#ifdef _WIN32
        CHECK(r.stdoutText.rfind("X:/fake-dir;", 0) == 0);
#else
        CHECK(r.stdoutText.rfind("X:/fake-dir:", 0) == 0);
#endif
    }
    {
        QTemporaryDir dir;
        CHECK(dir.isValid());
        ProcessSpec spec = echoSpec({"--pwd"});
        spec.workDir = dir.path().toStdString();
        const ProcessResult r = runProcess(spec);
        CHECK(r.ok());
        std::string cwd = trimmed(r.stdoutText);
        for (auto& ch : cwd)
            if (ch == '\\') ch = '/';
        CHECK_EQ(cwd, dir.path().toStdString());
    }

    // --- probeExecutable -------------------------------------------------------------------
    {
        CHECK(probeExecutable(argEchoPath()));  // default "--version" still prints argv JSON
        CHECK(!probeExecutable(""));
        CHECK(!probeExecutable(argEchoPath() + ".nonexistent"));
    }
}