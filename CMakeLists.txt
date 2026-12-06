cmake_minimum_required(VERSION 3.24)

project(GhostCore
    VERSION 0.1.0
    DESCRIPTION "GhostCore native floating AI HUD"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(GHOSTCORE_BUILD_TESTS "Build GhostCore unit tests" ON)
option(GHOSTCORE_ENABLE_WHISPER "Build offline whisper.cpp transcription support" ON)
option(GHOSTCORE_WHISPER_CUDA "Enable CUDA backend for whisper.cpp" OFF)

if(GHOSTCORE_BUILD_TESTS)
    enable_testing()
endif()

if(GHOSTCORE_ENABLE_WHISPER)
    include(FetchContent)
    set(WHISPER_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(WHISPER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(WHISPER_BUILD_SERVER OFF CACHE BOOL "" FORCE)
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    set(GGML_CUDA ${GHOSTCORE_WHISPER_CUDA} CACHE BOOL "" FORCE)

    FetchContent_Declare(
        whisper_cpp
        GIT_REPOSITORY https://github.com/ggml-org/whisper.cpp.git
        GIT_TAG v1.7.5
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(whisper_cpp)
endif()

# Cross-platform core library (strictly no Win32 / platform-specific headers)
add_subdirectory(libs/ghostcore_ai)

# Platform-specific applications
if(WIN32)
    add_subdirectory(apps/windows)
endif()
