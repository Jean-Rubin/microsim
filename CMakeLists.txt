cmake_minimum_required(VERSION 3.25)

project(microsim
  VERSION 0.1.0
  DESCRIPTION "Modèle de microsimulation dynamique des retraites"
  LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(MICROSIM_BUILD_TESTS "Construire les tests" ON)
set(MICROSIM_SANITIZE "" CACHE STRING
  "Sanitizers, séparés par des points-virgules : address;undefined ou thread")

find_program(CCACHE_PROGRAM ccache)
if(CCACHE_PROGRAM)
  set(CMAKE_C_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
  set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
endif()

include(cmake/warnings.cmake)
include(cmake/sanitizers.cmake)
include(cmake/catala.cmake)
include(cmake/deps.cmake)

# Cœur du modèle : tables, population, invariants.
add_library(microsim_core STATIC
  src/core/validate.cpp
  src/population/synthetic_params.cpp
  src/population/synthetic.cpp
  src/population/coverage.cpp
  src/engine/alignment.cpp
  src/engine/transition_params.cpp
  src/engine/transitions.cpp
  src/engine/births.cpp
  src/engine/bilan.cpp
  src/macro/hypotheses.cpp
  src/legislation/adaptation_rg.cpp
  src/legislation/lots_rg.cpp
  src/legislation/module_rg.cpp
  src/legislation/audit.cpp
  src/engine/departure.cpp
  src/population/replay.cpp)
target_include_directories(microsim_core PUBLIC
  $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>)
target_compile_features(microsim_core PUBLIC cxx_std_23)
# OpenMP en PRIVATE : seules les sources du cœur ouvrent des régions parallèles
# (générateur de population) ; l'exécutable final lie le runtime OpenMP.
target_link_libraries(microsim_core
  PUBLIC random123
  PRIVATE microsim_warnings microsim_sanitizers OpenMP::OpenMP_CXX)

# Adaptateurs de la législation : seul endroit où les types Catala apparaissent.
add_library(microsim_legislation STATIC
  src/legislation/catala_glue.cpp
  src/legislation/essai_c.cpp
  src/legislation/baremes_rg.cpp
  src/legislation/catala_backend.cpp)
target_link_libraries(microsim_legislation
  PUBLIC microsim_core
  PRIVATE microsim_catala_c microsim_warnings microsim_sanitizers)

add_executable(microsim src/cli/main.cpp)
target_link_libraries(microsim PRIVATE
  microsim_core microsim_warnings microsim_sanitizers)
target_compile_definitions(microsim PRIVATE
  MICROSIM_VERSION="${PROJECT_VERSION}")

if(MICROSIM_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
