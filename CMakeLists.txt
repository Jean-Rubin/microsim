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

# Cœur du modèle. Bibliothèque d'en-têtes pour l'instant :
# à passer en STATIC dès que src/core/ contient des sources.
add_library(microsim_core INTERFACE)
target_include_directories(microsim_core INTERFACE
  $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>)
target_compile_features(microsim_core INTERFACE cxx_std_23)
target_link_libraries(microsim_core INTERFACE random123)

# Adaptateurs de la législation : seul endroit où les types Catala apparaissent.
add_library(microsim_legislation STATIC src/legislation/essai_c.cpp)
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
