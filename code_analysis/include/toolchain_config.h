#ifndef TOOLCHAIN_CONFIG_H
#define TOOLCHAIN_CONFIG_H

// Locates the external toolchain (g++, gdb, python) and holds AI settings.
//
// Discovery order: config.local.json (gitignored) -> environment variables
// DS_GXX / DS_GDB / DS_PYTHON / DS_API_KEY -> PATH probe -> known install dirs.
// Nothing here is required for the built-in interpreter or golden replay, so a
// machine with no toolchain still gets a working demo.

#include <string>
#include <vector>

struct ToolchainConfig {
    std::string gxx;
    std::string gdb;
    std::string python;
    std::string repoRoot;
    std::string tracerDir;

    std::string apiKey;
    std::string apiEndpoint = "https://api.deepseek.com/v1/chat/completions";
    std::string apiModel = "deepseek-chat";

    // Walks up from startDir looking for the repo marker (code_analysis/ + README.md).
    static std::string findRepoRoot(const std::string& startDir);

    static ToolchainConfig load(const std::string& repoRoot);
    bool saveLocal() const;  // writes config.local.json, never committed

    std::string configPath() const;
};

struct BackendAvailability {
    bool gdbCpp = false;
    bool pythonTracer = false;
    bool interpreter = true;  // always available, it is compiled in
    bool golden = true;       // always available, reads recorded JSON
    std::string gdbWhy;
    std::string pythonWhy;
};

BackendAvailability probeAvailability(const ToolchainConfig& cfg);

#endif  // TOOLCHAIN_CONFIG_H