cmake_minimum_required(VERSION 3.21)
project(ds_viz VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC_SEARCH_PATHS
    "${CMAKE_CURRENT_SOURCE_DIR}/ui"
    "${CMAKE_CURRENT_SOURCE_DIR}/knowledgebook")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

find_package(Qt6 REQUIRED COMPONENTS Widgets Concurrent Core)

# The analysis core is Qt-free on purpose: the same sources build the GUI and the
# CLI test target, so backends can be exercised without a display.
file(GLOB CORE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/code_analysis/src/*.cpp")
list(REMOVE_ITEM CORE_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/code_analysis/src/test_runner.cpp")
file(GLOB BACKEND_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/code_analysis/src/backends/*.cpp")

add_library(ds_core STATIC ${CORE_SOURCES} ${BACKEND_SOURCES})
target_include_directories(ds_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/code_analysis/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party")
if(WIN32)
    target_link_libraries(ds_core PUBLIC winhttp)
endif()

add_executable(ds_viz
    ui/main.cpp
    ui/theme.cpp
    ui/theme.h
    ui/mainwindow.cpp
    ui/mainwindow.h
    ui/mainwindow.ui
    ui/codeeditor.cpp
    ui/codeeditor.h
    ui/code_highlighter.cpp
    ui/code_highlighter.h
    ui/toolchain_dialog.cpp
    ui/toolchain_dialog.h
    ui/panels/memory_tables_panel.cpp
    ui/panels/memory_tables_panel.h
    ui/panels/ai_sidebar.cpp
    ui/panels/ai_sidebar.h
    ui/graphics/layouts.cpp
    ui/graphics/layouts.h
    ui/graphics/ds_items.cpp
    ui/graphics/ds_items.h
    ui/graphics/scene_builder.cpp
    ui/graphics/scene_builder.h
    ui/graphics/scene_projection.cpp
    ui/graphics/scene_projection.h
    ui/graphics/ds_scene_widget.cpp
    ui/graphics/ds_scene_widget.h
    ui/res.qrc
    knowledgebook/knowledgebookwidget.cpp
    knowledgebook/knowledgebookwidget.h
    knowledgebook/knowledgebookwidget.ui
    knowledgebook/markdownparser.cpp
    knowledgebook/markdownparser.h
    knowledgebook/notebook_index.cpp
    knowledgebook/notebook_index.h)

target_include_directories(ds_viz PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/ui"
    "${CMAKE_CURRENT_SOURCE_DIR}/knowledgebook")
target_link_libraries(ds_viz PRIVATE ds_core Qt6::Widgets Qt6::Concurrent)

if(WIN32)
    set_target_properties(ds_viz PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

# Offline AI evaluation replay: no network, no API key.
enable_testing()
add_executable(ai_eval tests/ai_eval/run_ai_eval.cpp)
target_link_libraries(ai_eval PRIVATE ds_core)
add_test(NAME ai_eval COMMAND ai_eval "${CMAKE_CURRENT_SOURCE_DIR}/tests/ai_eval/cases")

# Unit tests: inference, layout geometry, NDJSON protocol, legacy adapter,
# notebook front matter, markdown rendering, grounded AI context. The layouts
# and the two Qt-Core-only knowledgebook sources are linked directly so the
# tests run without a display or a toolchain.
add_executable(ds_tests
    tests/unit/unit_main.cpp
    tests/unit/test_structure_infer.cpp
    tests/unit/test_layouts.cpp
    tests/unit/test_ndjson.cpp
    tests/unit/test_adapter.cpp
    tests/unit/test_notebook.cpp
    tests/unit/test_markdown.cpp
    tests/unit/test_ai_context.cpp
    tests/unit/test_process_runner.cpp
    tests/unit/test_backend_support.cpp
    tests/unit/test_scene_projection.cpp
    ui/graphics/layouts.cpp
    ui/graphics/scene_projection.cpp
    knowledgebook/notebook_index.cpp
    knowledgebook/markdownparser.cpp)
target_include_directories(ds_tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/ui/graphics"
    "${CMAKE_CURRENT_SOURCE_DIR}/knowledgebook")
target_link_libraries(ds_tests PRIVATE ds_core Qt6::Core)
add_test(NAME unit COMMAND ds_tests)

# Controllable child process for the process-runner unit tests (Qt-free).
add_executable(arg_echo tests/unit/arg_echo.cpp)
target_include_directories(arg_echo PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/third_party")
if(WIN32)
    target_link_libraries(arg_echo PRIVATE shell32)
endif()
add_dependencies(ds_tests arg_echo)

# Qt-free trace CLI: drives the backends for boundary tests and golden recording.
add_executable(ds_run tools/ds_run.cpp)
target_link_libraries(ds_run PRIVATE ds_core)

# Qt-free toolchain probe + config bridge for web/serve.py: reports backend
# availability and masked AI settings, and persists config.local.json. The API
# key is never printed; serve.py forwards it to DeepSeek server-side only.
add_executable(ds_probe tools/ds_probe.cpp)
target_link_libraries(ds_probe PRIVATE ds_core)

# Ground-truth geometry exporter for the web JS port's parity tests. Compiles the
# Qt-free layouts directly, like ds_tests, so no display is needed.
add_executable(layout_dump
    tools/layout_dump.cpp
    ui/graphics/layouts.cpp
    ui/graphics/scene_projection.cpp)
target_include_directories(layout_dump PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/ui/graphics")
target_link_libraries(layout_dump PRIVATE ds_core)

# Web JS port parity: same fixtures through layout_dump (C++) and web/js (Node).
find_program(NODE_EXE node)
if(NODE_EXE)
    add_test(NAME web_parity
        COMMAND "${NODE_EXE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/web/parity.mjs"
                --layout-dump "$<TARGET_FILE:layout_dump>"
                --fixtures "${CMAKE_CURRENT_SOURCE_DIR}/tests/web/fixtures"
                --golden "${CMAKE_CURRENT_SOURCE_DIR}/tests/golden")
    set_tests_properties(web_parity PROPERTIES TIMEOUT 120)
endif()

# Ground-truth exporter for the full-parity ports: markdown rendering, notebook
# index/search, grounded AI context + retrieval, syntax highlighting spans and
# interpreter class views. Links the real production sources, not copies.
add_executable(parity_dump
    tools/parity_dump.cpp
    ui/code_highlighter.cpp
    ui/code_highlighter.h
    knowledgebook/markdownparser.cpp
    knowledgebook/markdownparser.h
    knowledgebook/notebook_index.cpp
    knowledgebook/notebook_index.h)
target_include_directories(parity_dump PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/ui"
    "${CMAKE_CURRENT_SOURCE_DIR}/knowledgebook")
target_link_libraries(parity_dump PRIVATE ds_core Qt6::Core Qt6::Gui)

# Full-parity JS port checks (markdown/notebook/retrieval/aicontext/highlight/
# classviews) against parity_dump.
if(NODE_EXE)
    add_test(NAME web_parity_full
        COMMAND "${NODE_EXE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/web/parity_full.mjs"
                --parity-dump "$<TARGET_FILE:parity_dump>"
                --ds-run "$<TARGET_FILE:ds_run>"
                --fixtures "${CMAKE_CURRENT_SOURCE_DIR}/tests/web/fixtures_full"
                --golden "${CMAKE_CURRENT_SOURCE_DIR}/tests/golden")
    set_tests_properties(web_parity_full PROPERTIES TIMEOUT 180
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# Legacy interpreter CLI, kept buildable against the same core.
add_executable(test_runner code_analysis/src/test_runner.cpp)
target_link_libraries(test_runner PRIVATE ds_core)

# End-to-end tracer boundary tests + known-answer examples + golden replay.
# Skipped with a reason inside the driver when g++/gdb/Python are missing.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME tracer
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/tracer/run_tracer_tests.py"
                --ds-run "$<TARGET_FILE:ds_run>")
    set_tests_properties(tracer PROPERTIES TIMEOUT 600)

    # CLI usage/IO error paths + golden byte-replay; toolchain-free and fast.
    add_test(NAME cli
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/cli/test_cli_errors.py"
                --ds-run "$<TARGET_FILE:ds_run>")
    set_tests_properties(cli PROPERTIES TIMEOUT 120)

    # Pure-Python unit tests for the shared tracer serialization layer.
    add_test(NAME pyunit
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/tracer/test_ds_common.py")
    set_tests_properties(pyunit PROPERTIES TIMEOUT 120)

    # Local web server robustness: containment, validation, caps, real runs,
    # knowledgebook CRUD, masked config/probe and the server-side AI proxy.
    add_test(NAME web_server
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/web/test_serve.py"
                --ds-run "$<TARGET_FILE:ds_run>" --ds-probe "$<TARGET_FILE:ds_probe>")
    set_tests_properties(web_server PROPERTIES TIMEOUT 240)
endif()