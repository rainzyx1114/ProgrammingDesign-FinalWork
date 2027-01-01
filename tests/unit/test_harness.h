#ifndef DS_TEST_HARNESS_H
#define DS_TEST_HARNESS_H

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

extern int g_checks;
extern int g_failures;

inline void reportCheck(bool ok, const char* expr, const char* file, int line)
{
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::printf("FAIL %s:%d  %s\n", file, line, expr);
    }
}

#define CHECK(expr) reportCheck(static_cast<bool>(expr), #expr, __FILE__, __LINE__)
#define CHECK_EQ(a, b) reportCheck((a) == (b), #a " == " #b, __FILE__, __LINE__)
#define CHECK_NEAR(a, b, eps) \
    reportCheck(std::abs((a) - (b)) <= (eps), #a " ~= " #b, __FILE__, __LINE__)

inline bool contains(const std::string& hay, const std::string& needle)
{
    return hay.find(needle) != std::string::npos;
}

inline bool has(const std::vector<std::string>& v, const std::string& s)
{
    for (const auto& e : v)
        if (e == s) return true;
    return false;
}

void testStructureInfer();
void testLayouts();
void testNdjson();
void testAdapter();
void testNotebook();
void testMarkdown();
void testAiContext();
void testProcessRunner();
void testBackendSupport();
void testSceneProjection();

#endif  // DS_TEST_HARNESS_H