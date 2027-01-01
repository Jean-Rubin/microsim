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
option(MICROSIM_BUILD_BENCH "Construire les bancs d'essai (bench/, Google Benchmark)" ON)
set(MICROSIM_SANITIZE "" CACHE STRING
  "Sanitizers, séparés par des points-virgules : address;undefined ou thread")

find_program(CCACHE_PROGRAM ccache)
if(CCACHE_PROGRAM)
  set(CMAKE_C_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
  set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
endif()

include(cmake/job_pools.cmake)
include(cmake/warnings.cmake)
include(cmake/floating_point.cmake)
include(cmake/sanitizers.cmake)
include(cmake/catala.cmake)
include(cmake/deps.cmake)

# Cœur du modèle : tables, population, invariants.
add_library(microsim_core STATIC
  src/core/validate.cpp
  src/population/synthetic_params.cpp
  src/population/acces_emploi.cpp
  src/population/demographie.cpp
  src/population/foyers.cpp
  src/population/immigration.cpp
  src/population/synthetic.cpp
  src/population/coverage.cpp
  src/population/duplication.cpp
  src/engine/alignment.cpp
  src/engine/alignment_targets.cpp
  src/calibration/moments.cpp
  src/calibration/poids.cpp
  src/calibration/calage.cpp
  src/engine/transition_params.cpp
  src/engine/progressive.cpp
  src/engine/emploi_retraite.cpp
  src/engine/transitions.cpp
  src/engine/valeur_option.cpp
  src/engine/matrimonial.cpp
  src/engine/matching.cpp
  src/engine/births.cpp
  src/engine/households.cpp
  src/engine/immigration.cpp
  src/engine/bilan.cpp
  src/macro/hypotheses.cpp
  src/legislation/adaptation_rg.cpp
  src/legislation/debut_activite.cpp
  src/legislation/lots_rg.cpp
  src/legislation/avpf.cpp
  src/legislation/agirc_arrco.cpp
  src/legislation/fonction_publique.cpp
  src/legislation/carriere_effective.cpp
  src/legislation/carriere_longue.cpp
  src/legislation/ouverture.cpp
  src/legislation/pension_publique.cpp
  src/legislation/coefficient_temporaire.cpp
  src/legislation/droits_arretes.cpp
  src/legislation/progressive.cpp
  src/legislation/rafp.cpp
  src/legislation/reversion_agirc_arrco.cpp
  src/legislation/reversion_publique.cpp
  src/legislation/droits_propres.cpp
  src/legislation/reversion_rg.cpp
  src/legislation/module_rg.cpp
  src/legislation/aspa.cpp
  src/legislation/non_recours_aspa.cpp
  src/legislation/cumul.cpp
  src/legislation/nouvelle_pension.cpp
  src/legislation/module_aspa.cpp
  src/legislation/audit.cpp
  src/engine/departure.cpp
  src/population/replay.cpp)
target_include_directories(microsim_core PUBLIC
  $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>)
target_compile_features(microsim_core PUBLIC cxx_std_23)
# OpenMP en PRIVATE : seules les sources du cœur ouvrent des régions parallèles
# (générateur de population, modules, lots législatifs) ; l'exécutable final
# lie le runtime OpenMP.
target_link_libraries(microsim_core
  PUBLIC random123
  PRIVATE microsim_warnings microsim_sanitizers OpenMP::OpenMP_CXX)

# Adaptateurs de la législation : seul endroit où les types Catala apparaissent.
add_library(microsim_legislation STATIC
  src/legislation/catala_glue.cpp
  src/legislation/essai_c.cpp
  src/legislation/baremes_projection.cpp
  src/legislation/baremes_rg.cpp
  src/legislation/baremes_fp.cpp
  src/legislation/baremes_transitions.cpp
  src/legislation/catala_backend.cpp
  src/legislation/catala_agirc_arrco.cpp
  src/legislation/catala_fonction_publique.cpp
  src/legislation/catala_carriere_longue.cpp
  src/legislation/catala_coordination.cpp
  src/legislation/catala_liquidation_fp.cpp
  src/legislation/catala_rafp.cpp
  src/legislation/catala_reversion_fp.cpp
  src/legislation/native_agirc_arrco.cpp
  src/legislation/native_aspa.cpp
  src/legislation/native_cumul.cpp
  src/legislation/catala_minimum.cpp
  src/legislation/catala_aspa.cpp
  src/legislation/catala_cumul.cpp
  src/legislation/catala_nouvelle_pension.cpp
  src/legislation/catala_retraite_progressive.cpp
  src/legislation/catala_reversion_agirc_arrco.cpp
  src/legislation/catala_decote.cpp
  src/legislation/catala_reversion.cpp
  src/legislation/catala_sam.cpp
  src/legislation/native_carriere_longue.cpp
  src/legislation/native_liquidation.cpp
  src/legislation/native_liquidation_fp.cpp
  src/legislation/native_reversion.cpp
  src/legislation/native_rafp.cpp
  src/legislation/native_service.cpp
  src/legislation/native_acquisition.cpp
  src/legislation/native_minimum.cpp)
target_link_libraries(microsim_legislation
  PUBLIC microsim_core
  PRIVATE microsim_catala_c microsim_warnings microsim_sanitizers)
target_compile_definitions(microsim_legislation PRIVATE
  MICROSIM_CATALA_VERSION="${MICROSIM_CATALA_VERSION}"
  MICROSIM_CATALA_THREAD_SAFE_RUNTIME=$<BOOL:${MICROSIM_CATALA_RUNTIME_PATCH}>)

# Scénarios (tâche 10) : seul endroit, avec microsim_output, où toml++ apparaît.
add_library(microsim_scenario STATIC
  src/io/sha256.cpp
  src/scenario/toml_text.cpp
  src/scenario/load.cpp)
target_link_libraries(microsim_scenario
  PUBLIC microsim_core
  PRIVATE microsim_toml microsim_warnings microsim_sanitizers)

# Sorties (tâche 10) : seul endroit où Arrow apparaît (src/output/parquet.cpp).
add_library(microsim_output STATIC
  src/output/table_data.cpp
  src/output/tables.cpp
  src/output/paired.cpp
  src/output/parquet.cpp)
target_link_libraries(microsim_output
  PUBLIC microsim_core
  PRIVATE Parquet::parquet_static microsim_warnings microsim_sanitizers)

# Application : commande microsim (run, resolve, schema), appelée par main.cpp
# et par les tests.
add_library(microsim_app STATIC
  src/app/cli.cpp
  src/app/run.cpp
  src/app/pipeline.cpp
  src/app/compare.cpp
  src/app/manifest.cpp)
target_link_libraries(microsim_app
  PUBLIC microsim_scenario microsim_legislation microsim_output
  PUBLIC microsim_toml
  PRIVATE microsim_warnings microsim_sanitizers OpenMP::OpenMP_CXX)
target_compile_definitions(microsim_app PRIVATE
  MICROSIM_VERSION="${PROJECT_VERSION}")
include(cmake/build_info.cmake)
target_sources(microsim_app PRIVATE "${MICROSIM_BUILD_INFO_CPP}")
add_dependencies(microsim_app microsim_build_info)

add_executable(microsim src/cli/main.cpp)
target_link_libraries(microsim PRIVATE
  microsim_app microsim_warnings microsim_sanitizers)

if(MICROSIM_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

if(MICROSIM_BUILD_BENCH)
  add_subdirectory(bench)
endif()
