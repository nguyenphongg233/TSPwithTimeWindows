cmake_minimum_required(VERSION 3.16)
project(TSPTW_Baseline_GVNS LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_compile_options(-O3 -Wall -Wextra)

add_library(gvns_baseline_lib
    src/gvns_model.cpp
    src/phase1_feasibility.cpp
    src/local_search.cpp
    src/gvns_solver.cpp
)
target_include_directories(gvns_baseline_lib PUBLIC include)

add_executable(gvns_baseline src/main.cpp)
target_link_libraries(gvns_baseline PRIVATE gvns_baseline_lib)
