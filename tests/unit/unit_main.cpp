#include <QCoreApplication>

#include "test_harness.h"

int g_checks = 0;
int g_failures = 0;

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);

    testStructureInfer();
    testLayouts();
    testNdjson();
    testAdapter();
    testNotebook();
    testMarkdown();
    testAiContext();
    testProcessRunner();
    testBackendSupport();
    testSceneProjection();

    std::printf("unit: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}