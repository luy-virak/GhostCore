find_package(nlohmann_json CONFIG REQUIRED)
find_package(CURL CONFIG REQUIRED)

add_library(ghostcore_ai STATIC
    src/encoding.cpp
    src/hud_state.cpp
    src/screen_agent.cpp
    src/sse_router.cpp
    src/tts_client.cpp
)

add_library(ghostcore::ai ALIAS ghostcore_ai)

target_include_directories(ghostcore_ai
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(ghostcore_ai PUBLIC cxx_std_20)

target_link_libraries(ghostcore_ai
    PUBLIC
        nlohmann_json::nlohmann_json
        CURL::libcurl
)

if(MSVC)
    target_compile_options(ghostcore_ai PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(ghostcore_ai PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(GHOSTCORE_BUILD_TESTS)
    find_package(Catch2 3 CONFIG REQUIRED)

    add_executable(ghostcore_ai_tests
        tests/encoding_test.cpp
        tests/hud_state_test.cpp
        tests/screen_agent_test.cpp
        tests/sse_router_test.cpp
        tests/tts_client_test.cpp
    )
    target_link_libraries(ghostcore_ai_tests
        PRIVATE
            ghostcore::ai
            Catch2::Catch2WithMain
    )
    if(MSVC)
        target_compile_options(ghostcore_ai_tests PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(ghostcore_ai_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()

    include(Catch)
    catch_discover_tests(ghostcore_ai_tests)
endif()
