#include "process_runner.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

std::string trimTrailingNewlines(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    return s;
}

#ifdef _WIN32

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

// Windows command-line quoting: backslashes are literal unless they precede a
// double quote, in which case they must be doubled and the quote escaped.
std::string quoteWinArg(const std::string& arg) {
    if (!arg.empty() && arg.find_first_of(" \t\n\v\"") == std::string::npos) return arg;
    std::string out = "\"";
    for (size_t i = 0;; ++i) {
        size_t slashes = 0;
        while (i < arg.size() && arg[i] == '\\') { ++i; ++slashes; }
        if (i == arg.size()) {
            out.append(slashes * 2, '\\');
            break;
        }
        if (arg[i] == '"') {
            out.append(slashes * 2 + 1, '\\');
            out.push_back('"');
        } else {
            out.append(slashes, '\\');
            out.push_back(arg[i]);
        }
    }
    out.push_back('"');
    return out;
}

std::wstring buildCommandLine(const std::vector<std::string>& argv) {
    std::string joined;
    for (size_t i = 0; i < argv.size(); ++i) {
        if (i) joined += ' ';
        joined += quoteWinArg(argv[i]);
    }
    return utf8ToWide(joined);
}

// Copies the parent environment with PATH prefixed by spec.prependPath.
// Returns an empty buffer when nothing needs changing (inherit the parent env).
std::wstring buildEnvironment(const std::vector<std::string>& prependPath) {
    if (prependPath.empty()) return std::wstring();

    std::wstring prefix;
    for (const auto& dir : prependPath) {
        if (dir.empty()) continue;
        if (!prefix.empty()) prefix += L';';
        prefix += utf8ToWide(dir);
    }
    if (prefix.empty()) return std::wstring();

    std::wstring block;
    LPWCH env = GetEnvironmentStringsW();
    if (!env) return std::wstring();
    bool pathSeen = false;
    for (const wchar_t* p = env; *p;) {
        std::wstring entry(p);
        p += entry.size() + 1;
        if (entry.compare(0, 5, L"PATH=") == 0) {
            entry = L"PATH=" + prefix + L";" + entry.substr(5);
            pathSeen = true;
        }
        block += entry;
        block.push_back(L'\0');
    }
    FreeEnvironmentStringsW(env);
    if (!pathSeen) {
        block += L"PATH=" + prefix;
        block.push_back(L'\0');
    }
    block.push_back(L'\0');
    return block;
}

ProcessResult runWindows(const ProcessSpec& spec) {
    ProcessResult r;
    if (spec.argv.empty()) {
        r.spawnFailed = true;
        r.errorMessage = "empty argv";
        return r;
    }

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE outRead = nullptr, outWrite = nullptr;
    HANDLE errRead = nullptr, errWrite = nullptr;
    HANDLE inRead = nullptr, inWrite = nullptr;
    if (!CreatePipe(&outRead, &outWrite, &sa, 0) ||
        !CreatePipe(&errRead, &errWrite, &sa, 0) ||
        !CreatePipe(&inRead, &inWrite, &sa, 0)) {
        r.spawnFailed = true;
        r.errorMessage = "CreatePipe failed";
        return r;
    }
    SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(errRead, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(inWrite, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = outWrite;
    si.hStdError = errWrite;
    si.hStdInput = inRead;

    std::wstring cmdline = buildCommandLine(spec.argv);
    std::wstring wdir = utf8ToWide(spec.workDir);
    std::wstring env = buildEnvironment(spec.prependPath);
    PROCESS_INFORMATION pi{};
    BOOL created = CreateProcessW(nullptr, cmdline.data(), nullptr, nullptr, TRUE,
                                  CREATE_NO_WINDOW | (env.empty() ? 0 : CREATE_UNICODE_ENVIRONMENT),
                                  env.empty() ? nullptr : env.data(),
                                  wdir.empty() ? nullptr : wdir.c_str(), &si, &pi);
    // The parent must not hold the child's pipe ends, or reads never see EOF.
    CloseHandle(outWrite);
    CloseHandle(errWrite);
    CloseHandle(inRead);

    if (!created) {
        r.spawnFailed = true;
        r.errorMessage = "CreateProcessW failed (error " +
                         std::to_string(GetLastError()) + ") for: " + spec.argv[0];
        CloseHandle(outRead);
        CloseHandle(errRead);
        CloseHandle(inWrite);
        return r;
    }

    // Kill-on-close job object so grandchildren die with the child.
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
        jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
        AssignProcessToJobObject(job, pi.hProcess);
    }

    std::atomic<bool> capHit{false};
    auto drain = [&](HANDLE h, std::string& dst) {
        char buf[8192];
        DWORD n = 0;
        while (ReadFile(h, buf, sizeof(buf), &n, nullptr) && n > 0) {
            if (dst.size() < spec.maxOutputBytes) {
                size_t room = spec.maxOutputBytes - dst.size();
                dst.append(buf, n < room ? n : static_cast<DWORD>(room));
                if (n > room) capHit = true;
            } else {
                capHit = true;
            }
        }
    };
    std::thread outThread(drain, outRead, std::ref(r.stdoutText));
    std::thread errThread(drain, errRead, std::ref(r.stderrText));

    if (!spec.stdinText.empty()) {
        std::thread writer([&]() {
            DWORD written = 0;
            WriteFile(inWrite, spec.stdinText.data(),
                      static_cast<DWORD>(spec.stdinText.size()), &written, nullptr);
            CloseHandle(inWrite);
        });
        writer.detach();
    } else {
        CloseHandle(inWrite);
    }

    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds(spec.timeoutMs);
    for (;;) {
        DWORD wait = WaitForSingleObject(pi.hProcess, 50);
        if (wait == WAIT_OBJECT_0) break;
        if (spec.cancelFlag && spec.cancelFlag->load()) {
            r.cancelled = true;
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 3000);
            break;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            r.timedOut = true;
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 3000);
            break;
        }
    }
    if (job) CloseHandle(job);

    outThread.join();
    errThread.join();
    CloseHandle(outRead);
    CloseHandle(errRead);

    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    r.exitCode = static_cast<int>(code);
    r.outputCapHit = capHit.load();
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return r;
}

#else

ProcessResult runPosix(const ProcessSpec& spec) {
    ProcessResult r;
    if (spec.argv.empty()) {
        r.spawnFailed = true;
        r.errorMessage = "empty argv";
        return r;
    }

    int outFd[2], errFd[2], inFd[2];
    if (pipe(outFd) != 0 || pipe(errFd) != 0 || pipe(inFd) != 0) {
        r.spawnFailed = true;
        r.errorMessage = "pipe failed";
        return r;
    }

    pid_t pid = fork();
    if (pid < 0) {
        r.spawnFailed = true;
        r.errorMessage = "fork failed";
        for (int fd : {outFd[0], outFd[1], errFd[0], errFd[1], inFd[0], inFd[1]}) close(fd);
        return r;
    }
    if (pid == 0) {
        dup2(outFd[1], STDOUT_FILENO);
        dup2(errFd[1], STDERR_FILENO);
        dup2(inFd[0], STDIN_FILENO);
        for (int fd : {outFd[0], outFd[1], errFd[0], errFd[1], inFd[0], inFd[1]}) close(fd);
        if (!spec.workDir.empty() && chdir(spec.workDir.c_str()) != 0) _exit(127);
        if (!spec.prependPath.empty()) {
            std::string path;
            for (const auto& d : spec.prependPath) {
                if (d.empty()) continue;
                if (!path.empty()) path += ':';
                path += d;
            }
            const char* old = getenv("PATH");
            if (old && *old) path += std::string(":") + old;
            setenv("PATH", path.c_str(), 1);
        }
        std::vector<char*> argv;
        for (const auto& a : spec.argv) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        execvp(argv[0], argv.data());
        _exit(127);
    }

    close(outFd[1]);
    close(errFd[1]);
    close(inFd[0]);
    fcntl(outFd[0], F_SETFL, O_NONBLOCK);
    fcntl(errFd[0], F_SETFL, O_NONBLOCK);

    if (!spec.stdinText.empty()) {
        // Best-effort write; a child that never reads stdin must not block us.
        fcntl(inFd[1], F_SETFL, O_NONBLOCK);
        size_t off = 0;
        while (off < spec.stdinText.size()) {
            ssize_t n = write(inFd[1], spec.stdinText.data() + off, spec.stdinText.size() - off);
            if (n <= 0) break;
            off += static_cast<size_t>(n);
        }
    }
    close(inFd[1]);

    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(spec.timeoutMs);
    bool outOpen = true, errOpen = true;
    char buf[8192];
    while (outOpen || errOpen) {
        if (spec.cancelFlag && spec.cancelFlag->load()) {
            r.cancelled = true;
            kill(pid, SIGKILL);
            break;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            r.timedOut = true;
            kill(pid, SIGKILL);
            break;
        }
        struct pollfd pfds[2];
        int nf = 0;
        if (outOpen) { pfds[nf].fd = outFd[0]; pfds[nf].events = POLLIN; ++nf; }
        if (errOpen) { pfds[nf].fd = errFd[0]; pfds[nf].events = POLLIN; ++nf; }
        int pr = poll(pfds, static_cast<nfds_t>(nf), 50);
        if (pr <= 0) continue;
        for (int i = 0; i < nf; ++i) {
            if (!(pfds[i].revents & (POLLIN | POLLHUP))) continue;
            ssize_t n = read(pfds[i].fd, buf, sizeof(buf));
            if (n > 0) {
                std::string& dst = (pfds[i].fd == outFd[0]) ? r.stdoutText : r.stderrText;
                if (dst.size() < spec.maxOutputBytes) {
                    size_t room = spec.maxOutputBytes - dst.size();
                    dst.append(buf, static_cast<size_t>(n) < room ? static_cast<size_t>(n) : room);
                    if (static_cast<size_t>(n) > room) r.outputCapHit = true;
                } else {
                    r.outputCapHit = true;
                }
            } else if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) {
                if (pfds[i].fd == outFd[0]) outOpen = false;
                else errOpen = false;
            }
        }
    }
    close(outFd[0]);
    close(errFd[0]);

    int status = 0;
    if (r.timedOut) {
        waitpid(pid, &status, 0);
        r.exitCode = -1;
    } else {
        waitpid(pid, &status, 0);
        r.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    }
    return r;
}

#endif

}  // namespace

ProcessResult runProcess(const ProcessSpec& spec) {
#ifdef _WIN32
    return runWindows(spec);
#else
    return runPosix(spec);
#endif
}

bool probeExecutable(const std::string& path, const std::string& versionArg) {
    if (path.empty()) return false;
    ProcessSpec spec;
    spec.argv = {path, versionArg};
    spec.timeoutMs = 8000;
    spec.maxOutputBytes = 64 * 1024;
    ProcessResult r = runProcess(spec);
    return !r.spawnFailed && !r.timedOut &&
           (!trimTrailingNewlines(r.stdoutText).empty() ||
            !trimTrailingNewlines(r.stderrText).empty());
}