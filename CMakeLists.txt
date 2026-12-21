cmake_minimum_required(VERSION 3.21)

# Toolchain must be selected before the first project() call or CMake ignores it.
if(DEFINED ENV{VCPKG_ROOT} AND NOT DEFINED CMAKE_TOOLCHAIN_FILE)
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE STRING "")
    # Classic mode: dependencies come from vcpkg/installed/<triplet>.
    set(VCPKG_MANIFEST_MODE OFF CACHE BOOL "" FORCE)

    # Static CRT: dependencies must come from the static triplet.
    if(NOT DEFINED VCPKG_TARGET_TRIPLET)
        set(VCPKG_TARGET_TRIPLET "x64-windows-static" CACHE STRING "")
    endif()
endif()

project(HandScaleDrawFix VERSION 1.0.1 LANGUAGES CXX)

option(BUILD_PLUGIN_TESTS "Build host-side state-logic tests (no SKSE runtime needed)" ON)

# Single source of truth for the version number: the project() line above.
# configure_file bakes it into C++ and the DLL file properties.
enable_language(RC)
set(GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
configure_file(cmake/Version.h.in "${GENERATED_DIR}/Version.h" @ONLY)
configure_file(cmake/Version.rc.in "${GENERATED_DIR}/Version.rc" @ONLY)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")

# Must be set before add_subdirectory so CommonLibSSE-NG sees them.
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_VR OFF CACHE BOOL "" FORCE)

add_subdirectory(extern/CommonLibSSE-NG CommonLibSSE)

add_library(${PROJECT_NAME} SHARED
    src/PluginEntry.cpp
    src/Main.cpp
    "${GENERATED_DIR}/Version.rc"
)

target_include_directories(${PROJECT_NAME} PRIVATE src "${GENERATED_DIR}")
target_link_libraries(${PROJECT_NAME} PRIVATE CommonLibSSE::CommonLibSSE)

if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE
        /W4 /permissive- /utf-8 /Zc:preprocessor
        "/FI${CMAKE_CURRENT_SOURCE_DIR}/src/BuildCompat.h"
    )
endif()

if(BUILD_PLUGIN_TESTS)
    enable_testing()
    add_executable(HandScaleDrawFixTests tests/StateLogicTests.cpp)
    target_include_directories(HandScaleDrawFixTests PRIVATE src)
    target_compile_features(HandScaleDrawFixTests PRIVATE cxx_std_23)
    if(MSVC)
        target_compile_options(HandScaleDrawFixTests PRIVATE /W4 /permissive- /utf-8)
    endif()
    add_test(NAME state_logic COMMAND HandScaleDrawFixTests)
endif()
