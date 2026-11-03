cmake_minimum_required(VERSION 3.10)

project(deadlock_livelock_observatory VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

file(GLOB_RECURSE SOURCE_FILES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c"
)

add_executable(deadlock_livelock_observatory
    ${SOURCE_FILES}
)

target_include_directories(deadlock_livelock_observatory PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

find_package(Threads REQUIRED)

target_link_libraries(deadlock_livelock_observatory PRIVATE
    Threads::Threads
)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(deadlock_livelock_observatory PRIVATE
        -Wall -Wextra -Wpedantic
    )
elseif(MSVC)
    target_compile_options(deadlock_livelock_observatory PRIVATE /W4)
endif()