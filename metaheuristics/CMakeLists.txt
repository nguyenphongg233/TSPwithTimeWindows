cmake_minimum_required(VERSION 3.16)
project(TSPTW_Metaheuristics LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_compile_options(-O3 -Wall -Wextra)

add_library(metaheuristics_lib
    src/model.cpp
    src/init_heuristic.cpp
    src/sa_solver.cpp
    src/tabu_solver.cpp
)
target_include_directories(metaheuristics_lib PUBLIC include)

add_executable(metaheuristics src/main.cpp)
target_link_libraries(metaheuristics PRIVATE metaheuristics_lib)

enable_testing()

add_executable(metaheuristics_test tests/metaheuristics_test.cpp)
target_link_libraries(metaheuristics_test PRIVATE metaheuristics_lib)
add_test(NAME MetaheuristicsTest COMMAND metaheuristics_test)
