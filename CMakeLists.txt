cmake_minimum_required(VERSION 3.21)
project(MyDot VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED YES)
set(CMAKE_CXX_EXTENSIONS NO)
if(MSVC)
    add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:/utf-8>" "$<$<COMPILE_LANGUAGE:CXX>:/W4>")
    add_compile_definitions(NOMINMAX)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

add_library(mydot_core STATIC src/render.cpp src/overlay.cpp)
target_include_directories(mydot_core PUBLIC include)

include(CTest)
if(BUILD_TESTING)
    add_executable(mydot_tests tests/core.cpp)
    target_link_libraries(mydot_tests PRIVATE mydot_core)
    add_test(NAME renderer COMMAND mydot_tests)
    add_executable(mydot_overlay_tests tests/overlay.cpp)
    target_link_libraries(mydot_overlay_tests PRIVATE mydot_core)
    add_test(NAME overlay COMMAND mydot_overlay_tests)
    add_executable(mydot_benchmark tests/benchmark.cpp)
    target_link_libraries(mydot_benchmark PRIVATE mydot_core)
endif()

set(AE_SDK_ROOT "$ENV{AE_SDK_ROOT}" CACHE PATH "After Effects SDK Examples directory")
if(AE_SDK_ROOT)
    if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR "The plug-in requires Windows x64 and MSVC")
    endif()
    enable_language(RC)
    if(EXISTS "${AE_SDK_ROOT}/Examples/Headers/AE_Effect.h")
        set(AE_SDK_ROOT "${AE_SDK_ROOT}/Examples")
    endif()
    set(pipl_tool "${AE_SDK_ROOT}/Resources/PiPLtool.exe")
    if(NOT EXISTS "${AE_SDK_ROOT}/Headers/AE_Effect.h" OR NOT EXISTS "${pipl_tool}")
        message(FATAL_ERROR "Set AE_SDK_ROOT to the SDK folder containing Headers and Resources")
    endif()
    set(pipl "${CMAKE_CURRENT_BINARY_DIR}/MyDot.rc")
    add_custom_command(OUTPUT "${pipl}"
        COMMAND "${CMAKE_COMMAND}" "-DCOMPILER=${CMAKE_CXX_COMPILER}"
            "-DSDK=${AE_SDK_ROOT}" "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/plugin/MyDot.r"
            "-DOUTPUT=${pipl}" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/PiPL.cmake"
        DEPENDS plugin/MyDot.r plugin/MyDotVersion.h cmake/PiPL.cmake "${pipl_tool}"
                "${AE_SDK_ROOT}/Resources/AE_General.r" "${AE_SDK_ROOT}/Headers/AE_EffectVers.h"
        VERBATIM)
    add_library(MyDot MODULE plugin/MyDot.cpp plugin/OverlayUI.cpp "${pipl}")
    target_include_directories(MyDot SYSTEM PRIVATE "${AE_SDK_ROOT}/Headers"
        "${AE_SDK_ROOT}/Headers/SP" "${AE_SDK_ROOT}/Util")
    target_link_libraries(MyDot PRIVATE mydot_core)
    option(MYDOT_PANEL_PROBE "Instrument viewer callbacks in an isolated test build" OFF)
    if(MYDOT_PANEL_PROBE)
        target_compile_definitions(MyDot PRIVATE MYDOT_PANEL_PROBE)
        target_include_directories(MyDot PRIVATE tests/host)
    endif()
    set_target_properties(MyDot PROPERTIES OUTPUT_NAME "MY Dot" PREFIX "" SUFFIX ".aex")
endif()
