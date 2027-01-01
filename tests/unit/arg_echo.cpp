// Controllable child for test_process_runner: exercises argv quoting, exit
// codes, stderr, timeouts, cancellation, output caps, stdin and PATH.
//
// On Windows argv is re-parsed from the wide command line (CommandLineToArgvW)
// and converted to UTF-8, so the quoting round-trip oracle does not depend on
// the CRT's ANSI argv encoding. stdio is set to binary so byte counts and
// stdin echoes are exact (no CRLF translation).

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <io.h>
#include <fcntl.h>
#else
#include <time.h>
#include <unistd.h>
#endif

namespace {

std::vector<std::string> realArgs(int argc, char** argv)
{
#ifdef _WIN32
    (void)argc;
    (void)argv;
    int n = 0;
    LPWSTR* w = CommandLineToArgvW(GetCommandLineW(), &n);
    std::vector<std::string> out;
    if (!w) return out;
    for (int i = 0; i < n; ++i) {
        const int len = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, nullptr, 0, nullptr, nullptr);
        std::string s(static_cast<size_t>(len > 0 ? len - 1 : 0), '\0');
        if (len > 0)
            WideCharToMultiByte(CP_UTF8, 0, w[i], -1, s.data(), len, nullptr, nullptr);
        out.push_back(std::move(s));
    }
    LocalFree(w);
    return out;
#else
    return std::vector<std::string>(argv, argv + argc);
#endif
}

bool hasFlag(const std::vector<std::string>& args, const char* flag)
{
    for (size_t i = 1; i < args.size(); ++i)
        if (args[i] == flag) return true;
    return false;
}

std::string flagValue(const std::vector<std::string>& args, const char* flag)
{
    for (size_t i = 1; i + 1 < args.size(); ++i)
        if (args[i] == flag) return args[i + 1];
    return "";
}

long flagLong(const std::vector<std::string>& args, const char* flag)
{
    return std::strtol(flagValue(args, flag).c_str(), nullptr, 10);
}

void flood(FILE* f, long n)
{
    const std::string chunk(8192, 'x');
    while (n > 0) {
        const size_t k = n < static_cast<long>(chunk.size()) ? static_cast<size_t>(n) : chunk.size();
        std::fwrite(chunk.data(), 1, k, f);
        n -= static_cast<long>(k);
    }
    std::fflush(f);
}

}  // namespace

int main(int argc, char** argv)
{
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stderr), _O_BINARY);
#endif
    const std::vector<std::string> args = realArgs(argc, argv);

    if (hasFlag(args, "--print-path")) {
        const char* p = std::getenv("PATH");
        std::printf("%s\n", p ? p : "");
        return 0;
    }
    if (hasFlag(args, "--pwd")) {
#ifdef _WIN32
        char buf[MAX_PATH];
        const DWORD n = GetCurrentDirectoryA(MAX_PATH, buf);
        std::printf("%s\n", n ? buf : "");
#else
        char buf[4096];
        std::printf("%s\n", getcwd(buf, sizeof(buf)) ? buf : "");
#endif
        return 0;
    }
    if (hasFlag(args, "--cat")) {
        char buf[8192];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof(buf), stdin)) > 0)
            std::fwrite(buf, 1, n, stdout);
        std::fflush(stdout);
        return 0;
    }
    if (hasFlag(args, "--flood")) {
        flood(stdout, flagLong(args, "--flood"));
        return 0;
    }
    if (hasFlag(args, "--flood-err")) {
        flood(stderr, flagLong(args, "--flood-err"));
        return 0;
    }
    if (hasFlag(args, "--stderr")) {
        std::fputs(flagValue(args, "--stderr").c_str(), stderr);
        std::fputc('\n', stderr);
        return 0;
    }
    if (hasFlag(args, "--sleep")) {
        std::printf("before\n");
        std::fflush(stdout);
        const long ms = flagLong(args, "--sleep");
#ifdef _WIN32
        Sleep(static_cast<DWORD>(ms));
#else
        struct timespec ts;
        ts.tv_sec = ms / 1000;
        ts.tv_nsec = (ms % 1000) * 1000000L;
        nanosleep(&ts, nullptr);
#endif
        std::printf("after\n");
        return 0;
    }

    // Default: argv[1..] as a JSON array — the quoting round-trip oracle.
    nlohmann::json j = nlohmann::json::array();
    for (size_t i = 1; i < args.size(); ++i) j.push_back(args[i]);
    std::printf("%s\n", j.dump().c_str());

    if (hasFlag(args, "--exit")) return static_cast<int>(flagLong(args, "--exit"));
    return 0;
}