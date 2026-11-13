cmake_minimum_required(VERSION 3.10)

project(deadlock_livelock_observatory VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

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
            tests/unit/test_detector.c
    )

    add_executable(integration_test_resource
        tests/integration/test_resource.c
            tests/integration/test_detector.c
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

    add_executable(unit_test_detector
        tests/unit/test_detector.c
    )

    add_executable(integration_test_detector
        tests/integration/test_detector.c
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

    target_link_libraries(unit_test_detector PRIVATE
        project_core
    )

    target_link_libraries(integration_test_detector PRIVATE
        project_core
    )


    enable_warnings(unit_test_wfg)
    enable_warnings(unit_test_resource)
    enable_warnings(integration_test_resource)
    enable_warnings(unit_test_resource_manager)
    enable_warnings(integration_test_resource_manager)
    enable_warnings(unit_test_worker)
    enable_warnings(unit_test_detector)
    enable_warnings(integration_test_detector)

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
        NAME UnitDetectorTests
        COMMAND unit_test_detector
    )

    add_test(
        NAME IntegrationDetectorTests
        COMMAND integration_test_detector
    )

endif()
