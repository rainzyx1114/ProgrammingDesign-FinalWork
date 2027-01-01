#ifndef PROCESS_RUNNER_H
#define PROCESS_RUNNER_H

// Spawns a child process from an argv vector without going through a shell,
// captures stdout/stderr, and enforces a wall-clock timeout with a hard kill.
//
// Deliberately not QProcess (backends must stay Qt-free for the CLI test target)
// and not popen (no timeout, no kill, shell injection risk).

#include <string>
#include <vector>
#include <cstddef>
#include <atomic>

struct ProcessSpec {
    std::vector<std::string> argv;  // argv[0] is the executable
    std::string workDir;
    int timeoutMs = 15000;
    size_t maxOutputBytes = 16 * 1024 * 1024;
    std::string stdinText;

    // Prepended to the child's PATH. A MinGW-built inferior needs its compiler's
    // runtime DLLs, which are usually not on the GUI process's own PATH.
    std::vector<std::string> prependPath;

    // Optional external stop request, polled while waiting. Lets a UI "stop"
    // button kill a long-running child instead of merely ignoring its result.
    const std::atomic<bool>* cancelFlag = nullptr;
};

struct ProcessResult {
    int exitCode = -1;
    bool timedOut = false;
    bool cancelled = false;
    bool spawnFailed = false;
    bool outputCapHit = false;
    std::string stdoutText;
    std::string stderrText;
    std::string errorMessage;

    bool ok() const { return !spawnFailed && !timedOut && !cancelled && exitCode == 0; }
};

ProcessResult runProcess(const ProcessSpec& spec);

// True if the executable can be spawned and reports a version. Used by the
// toolchain availability probe.
bool probeExecutable(const std::string& path, const std::string& versionArg = "--version");

#endif  // PROCESS_RUNNER_H