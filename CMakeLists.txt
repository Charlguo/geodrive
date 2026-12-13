cmake_minimum_required(VERSION 3.24)
project(geodrive VERSION 0.1.0 LANGUAGES C CXX)

if(NOT WIN32)
    message(FATAL_ERROR "geodrive is Windows-only. Build it with Visual Studio 2022: cmake --preset windows")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(GEODRIVE_BUILD_TESTS "Build unit tests" ON)
option(GEODRIVE_BUILD_APP "Build the game (needs a windowing system)" ON)

include(FetchContent)
set(FETCHCONTENT_QUIET ON)

# ---------------------------------------------------------------------------
# Third-party dependencies (pinned versions, downloaded at configure time)
# ---------------------------------------------------------------------------
FetchContent_Declare(glm
    URL https://github.com/g-truc/glm/archive/refs/tags/1.0.1.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
set(GLM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(glm)

# Header-only / vendored code.
add_library(glad STATIC third_party/glad/src/gl.c)
target_include_directories(glad PUBLIC third_party/glad/include)

add_library(stb INTERFACE)
target_include_directories(stb INTERFACE third_party/stb)

# ---------------------------------------------------------------------------
# Common warnings
# ---------------------------------------------------------------------------
add_library(geodrive_warnings INTERFACE)
if(MSVC)
    target_compile_options(geodrive_warnings INTERFACE /W4 /permissive- /utf-8)
    target_compile_definitions(geodrive_warnings INTERFACE NOMINMAX _USE_MATH_DEFINES)
else()
    target_compile_options(geodrive_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)
endif()

# ---------------------------------------------------------------------------
# Core: engine-independent simulation code. No OpenGL, no OS calls, no I/O.
# ---------------------------------------------------------------------------
add_library(geodrive_core STATIC
    src/core/geo.cpp
    src/core/heightfield.cpp
    src/core/terrain_mesh.cpp
    src/core/vehicle.cpp
)
target_include_directories(geodrive_core PUBLIC src)
target_link_libraries(geodrive_core PUBLIC glm::glm PRIVATE geodrive_warnings)
target_compile_definitions(geodrive_core PUBLIC GLM_FORCE_XYZW_ONLY GLM_ENABLE_EXPERIMENTAL)

# ---------------------------------------------------------------------------
# Platform: HTTP (WinHTTP) and file system. Windows API calls live only here.
# ---------------------------------------------------------------------------
find_package(Threads REQUIRED)
add_library(geodrive_platform STATIC
    src/platform/http_winhttp.cpp
    src/platform/paths.cpp
    src/platform/tile_cache.cpp
)
target_include_directories(geodrive_platform PUBLIC src)
target_link_libraries(geodrive_platform PUBLIC Threads::Threads PRIVATE geodrive_warnings winhttp)

# ---------------------------------------------------------------------------
# The game
# ---------------------------------------------------------------------------
if(GEODRIVE_BUILD_APP)
    FetchContent_Declare(glfw
        URL https://github.com/glfw/glfw/releases/download/3.4/glfw-3.4.zip
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(glfw)

    FetchContent_Declare(imgui
        URL https://github.com/ocornut/imgui/archive/refs/tags/v1.91.8.zip
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(imgui)
    add_library(imgui STATIC
        ${imgui_SOURCE_DIR}/imgui.cpp
        ${imgui_SOURCE_DIR}/imgui_draw.cpp
        ${imgui_SOURCE_DIR}/imgui_tables.cpp
        ${imgui_SOURCE_DIR}/imgui_widgets.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
    )
    target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
    target_link_libraries(imgui PUBLIC glfw)

    add_executable(geodrive
        src/app/main.cpp
        src/app/app.cpp
        src/app/camera.cpp
        src/app/gl_util.cpp
        src/app/renderer.cpp
        src/app/tile_loader.cpp
        src/app/tile_manager.cpp
        src/app/ui.cpp
        src/app/stb_impl.cpp
    )
    target_link_libraries(geodrive PRIVATE
        geodrive_core geodrive_platform glad glfw imgui stb geodrive_warnings)
    target_compile_definitions(geodrive PRIVATE GLFW_INCLUDE_NONE)
    set_source_files_properties(src/app/stb_impl.cpp PROPERTIES COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/W0,-w>")
    if(MSVC)
        set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT geodrive)
    endif()
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(GEODRIVE_BUILD_TESTS)
    FetchContent_Declare(googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.zip
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
    enable_testing()
    add_subdirectory(tests)
endif()
