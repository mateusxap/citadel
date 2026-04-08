cmake_minimum_required(VERSION 3.18)
project(configurable_text_parser LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

find_package(nlohmann_json CONFIG QUIET)
if(NOT nlohmann_json_FOUND)
    FetchContent_Declare(
        nlohmann_json
        URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
    )
    FetchContent_MakeAvailable(nlohmann_json)
endif()

add_executable(parser
    src/config_parser.cpp
    src/file_analyzer.cpp
    src/parser_app.cpp
    src/main.cpp
)

find_package(Threads REQUIRED)
target_link_libraries(parser PRIVATE Threads::Threads nlohmann_json::nlohmann_json)

if(MSVC)
    target_compile_options(parser PRIVATE /W4 /permissive-)
else()
    target_compile_options(parser PRIVATE -Wall -Wextra -Wpedantic)
endif()
