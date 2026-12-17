cmake_minimum_required(VERSION 3.21)

project(deadlock_livelock_observatory VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if((CMAKE_C_COMPILER_ID STREQUAL "GNU" AND CMAKE_C_COMPILER_VERSION VERSION_LESS 13) OR
(CMAKE_C_COMPILER_ID STREQUAL "Clang" AND CMAKE_C_COMPILER_VERSION VERSION_LESS 19) OR
        MSVC)
    message(FATAL_ERROR "You'll need to build this project with GCC 13+ or Clang 19+, baka!")
endif()

file(GLOB_RECURSE SOURCE_FILES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c"
)

list(REMOVE_ITEM SOURCE_FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/src/main.c"
)

find_package(Threads REQUIRED)

add_library(project_core STATIC
    ${SOURCE_FILES}
)

target_include_directories(project_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(project_core PUBLIC
    Threads::Threads
)

add_executable(deadlock_livelock_observatory
    src/main.c
)

target_link_libraries(deadlock_livelock_observatory PRIVATE
    project_core
)

target_compile_definitions(project_core PRIVATE
    DLO_LOG_DIR="${PROJECT_SOURCE_DIR}/log"
)

file(MAKE_DIRECTORY "${PROJECT_SOURCE_DIR}/log")

function(enable_warnings TARGET_NAME)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${TARGET_NAME} PRIVATE
            -Wall -Wextra -Wpedantic
        )
    elseif(MSVC)
        target_compile_options(${TARGET_NAME} PRIVATE /W4)
    endif()
endfunction()

add_executable(resource_manager_demo
    examples/resource_manager_demo.c
)

target_link_libraries(resource_manager_demo PRIVATE
    project_core
)

enable_warnings(deadlock_livelock_observatory)
enable_warnings(project_core)
enable_warnings(resource_manager_demo)

include(CTest)

if(BUILD_TESTING)
    # Add any new test as a new executable
    add_executable(unit_test_wfg
        tests/unit/test_wfg.c
    )

    add_executable(unit_test_resource
        tests/unit/test_resource.c
    )

    add_executable(integration_test_resource
        tests/integration/test_resource.c
    )

    add_executable(unit_test_resource_manager
        tests/unit/test_resource_manager.c
    )

    add_executable(integration_test_resource_manager
        tests/integration/test_resource_manager.c
    )

    add_executable(unit_test_worker
        tests/unit/test_worker.c
    )

    add_executable(unit_test_recovery
        tests/unit/test_recovery.c
    )

    add_executable(unit_test_detector
        tests/unit/test_detector.c
    )

    add_executable(integration_test_detector
        tests/integration/test_detector.c
    )

    add_executable(unit_test_dlo_lexer
        tests/unit/dlo/test_dlo_lexer.c
    )

    add_executable(unit_test_dlo_vocab
        tests/unit/dlo/test_dlo_vocab.c
    )

    add_executable(unit_test_dlo_scenario
        tests/unit/dlo/test_dlo_scenario.c
    )

    add_executable(unit_test_dlo_parser
            tests/unit/dlo/test_dlo_parser.c
    )

    add_executable(unit_test_dlo_runner
        tests/unit/dlo/test_dlo_runner.c
    )

    target_link_libraries(unit_test_resource_manager PRIVATE
        project_core
    )

    target_link_libraries(integration_test_resource_manager PRIVATE
        project_core
    )

    target_link_libraries(unit_test_wfg PRIVATE
        project_core
    )

    target_link_libraries(unit_test_worker PRIVATE
        project_core
    )

    target_link_libraries(unit_test_resource PRIVATE
        project_core
    )

    target_link_libraries(integration_test_resource PRIVATE
        project_core
    )

    target_link_libraries(unit_test_recovery PRIVATE
        project_core
    )

    target_link_libraries(unit_test_detector PRIVATE
        project_core
    )

    target_link_libraries(integration_test_detector PRIVATE
        project_core
    )

    target_link_libraries(unit_test_dlo_lexer PRIVATE
        project_core
    )

    target_link_libraries(unit_test_dlo_vocab PRIVATE
        project_core
    )

    target_link_libraries(unit_test_dlo_scenario PRIVATE
        project_core
    )

    target_link_libraries(unit_test_dlo_parser PRIVATE
            project_core
    )

    target_link_libraries(unit_test_dlo_runner PRIVATE
        project_core
    )

    enable_warnings(unit_test_wfg)
    enable_warnings(unit_test_resource)
    enable_warnings(integration_test_resource)
    enable_warnings(unit_test_resource_manager)
    enable_warnings(integration_test_resource_manager)
    enable_warnings(unit_test_worker)
    enable_warnings(unit_test_recovery)
    enable_warnings(unit_test_detector)
    enable_warnings(integration_test_detector)
    enable_warnings(unit_test_dlo_lexer)
    enable_warnings(unit_test_dlo_vocab)
    enable_warnings(unit_test_dlo_scenario)
    enable_warnings(unit_test_dlo_parser)
    enable_warnings(unit_test_dlo_runner)

    add_test(
        NAME UnitResourceManagerTests
        COMMAND unit_test_resource_manager
    )

    add_test(
        NAME IntegrationResourceManagerTests
        COMMAND integration_test_resource_manager
    )

    add_test(
        NAME UnitWfgTests
        COMMAND unit_test_wfg
    )

    add_test(
        NAME UnitWorkerTests
        COMMAND unit_test_worker
    )

    add_test(
        NAME UnitResourceTests
        COMMAND unit_test_resource
    )

    add_test(
        NAME IntegrationResourceTests
        COMMAND integration_test_resource
    )

    add_test(
        NAME UnitRecoveryTests
        COMMAND unit_test_recovery
    )

    add_test(
        NAME UnitDetectorTests
        COMMAND unit_test_detector
    )

    add_test(
        NAME IntegrationDetectorTests
        COMMAND integration_test_detector
    )

    add_test(
        NAME UnitDLOLexerTests
        COMMAND unit_test_dlo_lexer
    )

    add_test(
        NAME UnitDLOVocabTests
        COMMAND unit_test_dlo_vocab
    )

    add_test(
        NAME UnitDLOScenarioTests
        COMMAND unit_test_dlo_scenario
    )

    add_test(
        NAME UnitDLORunnerTests
        COMMAND unit_test_dlo_runner
    )
    set_tests_properties(UnitDLORunnerTests PROPERTIES TIMEOUT 60)

    add_test(
            NAME UnitDLOParserTests
            COMMAND unit_test_dlo_parser
    )

endif()

#Experiment: detection latency (run a scenario many times, measure how fast problems are noticed)
add_executable(latency_experiment tools/latency_experiment.c)
target_link_libraries(latency_experiment PRIVATE project_core)

#Experiment: instrumentation overhead (same workload with detector/logging off and on)
add_executable(overhead_experiment tools/overhead_experiment.c)
target_link_libraries(overhead_experiment PRIVATE project_core)

#Experiment: throughput loss and recovery cost (read-only detection, deadlock recovery on/off)
add_executable(recovery_experiment tools/recovery_experiment.c)
target_link_libraries(recovery_experiment PRIVATE project_core)

#Experiment: recovery options (same deadlock, several ways out, compare what each one costs)
add_executable(recovery_options_experiment tools/recovery_options_experiment.c)
target_link_libraries(recovery_options_experiment PRIVATE project_core)
