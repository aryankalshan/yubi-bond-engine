cmake_minimum_required(VERSION 3.22)
project(bondengine VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_CXX_FLAGS_RELEASE "-O2")

# Reproducible floating point: no fused multiply-add, no value-changing optimisations,
# and no CPU-specific code generation.
add_compile_options(-ffp-contract=off -Wall -Wextra -Wpedantic -Wshadow)

option(BOND_SANITIZE "Build with address and undefined-behaviour sanitizers" OFF)
if(BOND_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -g)
  add_link_options(-fsanitize=address,undefined)
endif()

find_package(Threads REQUIRED)

add_library(bondcore STATIC
  src/util/json.cpp
  src/core/date.cpp
  src/core/calendar.cpp
  src/core/daycount.cpp
  src/core/schedule.cpp
  src/core/curve.cpp
  src/core/valuation.cpp
  src/core/demand.cpp
  src/core/portfolio.cpp
  src/io/load.cpp)
target_include_directories(bondcore PUBLIC src)
target_link_libraries(bondcore PUBLIC Threads::Threads)

add_executable(bondengine
  src/cli/main.cpp
  src/cli/run.cpp
  src/cli/analyze.cpp
  src/cli/portfolio_cmd.cpp
  src/cli/workload.cpp
  src/cli/demo.cpp)
target_link_libraries(bondengine PRIVATE bondcore)
option(BOND_FAST_BUILD "Build the financial core at O2 with grouped sources and a smaller CLI optimization pass" OFF)
if(BOND_FAST_BUILD)
  # Reuse standard-library parsing across small translation units. The two CLI
  # files with private helper/type names remain separate translation units.
  set_target_properties(bondcore bondengine PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE 4)
  set_source_files_properties(src/cli/portfolio_cmd.cpp src/cli/workload.cpp src/cli/demo.cpp
    PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
  # Pricing, risk, solvers and portfolio computations remain in bondcore at O2.
  # Report serialization and the command dispatcher do not need the costly O2 pass.
  target_compile_options(bondengine PRIVATE $<$<CONFIG:Release>:-O1>)
endif()

include(CTest)
if(BUILD_TESTING)
  add_executable(unit_tests
    tests/unit/main.cpp
    tests/unit/test_schedule.cpp
    tests/unit/test_boundaries.cpp
    tests/unit/test_valuation.cpp
    tests/unit/test_demand_portfolio.cpp)
  target_include_directories(unit_tests PRIVATE tests/unit)
  target_link_libraries(unit_tests PRIVATE bondcore)
  add_test(NAME unit COMMAND unit_tests)
endif()
