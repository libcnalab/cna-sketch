# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.25)

project(cna-sketch VERSION 0.1.0 DESCRIPTION "3D modelling by drawing, on CNA and CNAUI" LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
# Programs that link libcna.so are linked with -z nocopyreloc, which needs position independent code.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(SKETCH_BUILD_APP "Build the application (needs CNA and CNAUI)" ON)
option(SKETCH_BUILD_TESTS "Build the tests" ON)
option(SKETCH_SANITIZE "Build with AddressSanitizer and UBSan" OFF)
set(SKETCH_CNAUI_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../cna-ui-cna-view" CACHE PATH "CNAUI checkout with CnaView (branch cna-view)")
set(SKETCH_GOOGLETEST_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../cna/vendor/googletest" CACHE PATH "googletest checkout, used when none is installed")

add_library(sketch_flags INTERFACE)
target_compile_options(sketch_flags INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor -Woverloaded-virtual)
if(SKETCH_SANITIZE)
    target_compile_options(sketch_flags INTERFACE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(sketch_flags INTERFACE -fsanitize=address,undefined)
endif()

find_package(ZLIB REQUIRED)
find_package(nlohmann_json 3.11 REQUIRED)
find_package(Freetype REQUIRED)

# --- core: geometry, the model, its history and its files; knows neither CNA nor a user interface --------------------
file(GLOB core_sources CONFIGURE_DEPENDS src/core/*.cpp)
add_library(sketch_core STATIC ${core_sources})
target_include_directories(sketch_core PUBLIC src)
target_include_directories(sketch_core SYSTEM PRIVATE third_party/stb)
target_link_libraries(sketch_core PRIVATE ZLIB::ZLIB Freetype::Freetype nlohmann_json::nlohmann_json sketch_flags)

# --- tools: what the user does with the model, camera and inference; tested without a window -------------------------
file(GLOB tool_sources CONFIGURE_DEPENDS src/tools/*.cpp)
add_library(sketch_tools STATIC ${tool_sources})
target_link_libraries(sketch_tools PUBLIC sketch_core PRIVATE sketch_flags)

add_executable(make_example EXCLUDE_FROM_ALL tools/make_example.cpp)
target_link_libraries(make_example PRIVATE sketch_core sketch_flags)
add_executable(export_model EXCLUDE_FROM_ALL tools/export_model.cpp)
target_link_libraries(export_model PRIVATE sketch_core sketch_flags)
add_executable(measure_speed EXCLUDE_FROM_ALL tools/measure_speed.cpp)
target_link_libraries(measure_speed PRIVATE sketch_tools sketch_flags)
add_executable(show_library EXCLUDE_FROM_ALL tools/show_library.cpp)
target_link_libraries(show_library PRIVATE sketch_core sketch_flags)

if(SKETCH_BUILD_APP)
    if(NOT EXISTS "${SKETCH_CNAUI_ROOT}/modules/cna-adapter/include/CNAUI/cna/CnaView.hpp")
        message(FATAL_ERROR "CNA Sketch: ${SKETCH_CNAUI_ROOT} is no checkout of CNAUI with CnaView (branch cna-view). Set SKETCH_CNAUI_ROOT, or SKETCH_BUILD_APP=OFF for the libraries alone.")
    endif()
    # The view is drawn with shaders of its own, which CNA's software renderer does not run.
    if(WIN32 OR APPLE)
        set(CNA_GRAPHICS_RENDERER OPENGL33 CACHE STRING "Default CNA renderer")
        set(CNA_GRAPHICS_RENDERERS "OPENGL33;OPENGLES3" CACHE STRING "Linked CNA renderers")
    else()
        set(CNA_GRAPHICS_RENDERER OPENGLES3 CACHE STRING "Default CNA renderer")
        set(CNA_GRAPHICS_RENDERERS "OPENGLES3;SOFTWARE" CACHE STRING "Linked CNA renderers")
    endif()
    set(CNAUI_BUILD_TESTS OFF CACHE BOOL "Build CNAUI's tests")
    set(CNAUI_BUILD_EXAMPLES OFF CACHE BOOL "Build CNAUI's examples")
    add_subdirectory("${SKETCH_CNAUI_ROOT}" cna-ui EXCLUDE_FROM_ALL)

    # --- render: the model as CNA draws it; no CNAUI ---------------------------------------------------------------
    file(GLOB render_sources CONFIGURE_DEPENDS src/render/*.cpp)
    add_library(sketch_render STATIC ${render_sources})
    target_link_libraries(sketch_render PUBLIC sketch_tools PRIVATE CNA sketch_flags)

    # --- app: windows, menus and panels --------------------------------------------------------------------------
    file(GLOB app_sources CONFIGURE_DEPENDS src/app/*.cpp)
    add_executable(cna-sketch ${app_sources})
    target_compile_definitions(cna-sketch PRIVATE SKETCH_VERSION="${PROJECT_VERSION}")
    target_link_libraries(cna-sketch PRIVATE sketch_render cnaui::cnaui sketch_flags)
    cna_deploy_runtime(cna-sketch)
endif()

if(SKETCH_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
