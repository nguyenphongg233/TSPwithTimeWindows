cmake_minimum_required(VERSION 3.16)
project(TSPTW LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_compile_options(-O3 -Wall -Wextra)

add_library(tsptw_core
    src/problem.cpp
    src/evaluator.cpp
    src/spatio_temporal_graph.cpp
    src/heuristic.cpp
    src/local_search.cpp
    src/alns.cpp
    src/tabu_search.cpp
    src/exact_search.cpp
    src/utils.cpp
    src/telemetry.cpp
)
target_include_directories(tsptw_core PUBLIC include)

file(SIZE "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp" MAIN_FILE_SIZE)
if(MAIN_FILE_SIZE GREATER 0)
    add_executable(tsptw src/main.cpp)
    target_link_libraries(tsptw PRIVATE tsptw_core)
endif()

enable_testing()

add_executable(evaluator_test tests/evaluator_test.cpp)
target_link_libraries(evaluator_test PRIVATE tsptw_core)
add_test(NAME EvaluatorTest COMMAND evaluator_test)

file(SIZE "${CMAKE_CURRENT_SOURCE_DIR}/tests/heuristic_test.cpp" HEURISTIC_TEST_SIZE)
if(HEURISTIC_TEST_SIZE GREATER 0)
    add_executable(heuristic_test tests/heuristic_test.cpp)
    target_link_libraries(heuristic_test PRIVATE tsptw_core)
    add_test(NAME HeuristicTest COMMAND heuristic_test)
endif()

file(SIZE "${CMAKE_CURRENT_SOURCE_DIR}/tests/alns_test.cpp" ALNS_TEST_SIZE)
if(ALNS_TEST_SIZE GREATER 0)
    add_executable(alns_test tests/alns_test.cpp)
    target_link_libraries(alns_test PRIVATE tsptw_core)
    add_test(NAME ALNSTest COMMAND alns_test)
endif()

file(SIZE "${CMAKE_CURRENT_SOURCE_DIR}/tests/tabu_test.cpp" TABU_TEST_SIZE)
if(TABU_TEST_SIZE GREATER 0)
    add_executable(tabu_test tests/tabu_test.cpp)
    target_link_libraries(tabu_test PRIVATE tsptw_core)
    add_test(NAME TabuTest COMMAND tabu_test)
endif()

add_executable(exact_search_test tests/exact_search_test.cpp)
target_link_libraries(exact_search_test PRIVATE tsptw_core)
add_test(NAME ExactSearchTest COMMAND exact_search_test)

add_executable(telemetry_test tests/telemetry_test.cpp)
target_link_libraries(telemetry_test PRIVATE tsptw_core)
add_test(NAME TelemetryTest COMMAND telemetry_test)
