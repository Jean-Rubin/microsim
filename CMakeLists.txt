cmake_minimum_required(VERSION 3.25)

project(microsim
  VERSION 0.1.0
  DESCRIPTION "Modèle de microsimulation dynamique des retraites"
  LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(MICROSIM_BUILD_TESTS "Construire les tests" ON)
set(MICROSIM_SANITIZE "" CACHE STRING
  "Sanitizers, séparés par des points-virgules : address;undefined ou thread")

find_program(CCACHE_PROGRAM ccache)
if(CCACHE_PROGRAM)
  set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
endif()

include(cmake/warnings.cmake)
include(cmake/sanitizers.cmake)

# Cœur du modèle. Bibliothèque d'en-têtes pour l'instant :
# à passer en STATIC dès que src/core/ contient des sources.
add_library(microsim_core INTERFACE)
target_include_directories(microsim_core INTERFACE
  $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>)
target_compile_features(microsim_core INTERFACE cxx_std_23)

add_executable(microsim src/cli/main.cpp)
target_link_libraries(microsim PRIVATE
  microsim_core microsim_warnings microsim_sanitizers)
target_compile_definitions(microsim PRIVATE
  MICROSIM_VERSION="${PROJECT_VERSION}")

if(MICROSIM_BUILD_TESTS)
  include(cmake/deps.cmake)
  enable_testing()
  add_subdirectory(tests)
endif()
