# Bancs d'essai du backend Catala (tâche 12) : méthode, conditions et résultats
# dans docs/mesures-catala-J1.md ; mesures complètes par scripts/bench-catala.sh.
#
# Ils incluent les en-têtes privés de src/legislation/ (découpage de l'adaptateur)
# et de src/app/ (préparation d'un scénario), et lient le C généré par Catala :
# ce sont des outils de mesure internes, jamais liés au binaire microsim.

add_library(microsim_bench_support STATIC
  bench_support.cpp
  native_rules.cpp)
target_include_directories(microsim_bench_support
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/src/legislation")
target_compile_definitions(microsim_bench_support PUBLIC
  MICROSIM_LEGISLATION_DIR="${PROJECT_SOURCE_DIR}/legislation"
  MICROSIM_PARAMS_DIR="${PROJECT_SOURCE_DIR}/params"
  MICROSIM_SCENARIOS_DIR="${PROJECT_SOURCE_DIR}/scenarios"
  MICROSIM_CATALA_COUNT_ALLOCS=$<BOOL:${MICROSIM_CATALA_COUNT_ALLOCS}>)
target_link_libraries(microsim_bench_support
  PUBLIC microsim_core microsim_legislation microsim_catala_c
  PRIVATE microsim_warnings microsim_sanitizers)

# Bancs Google Benchmark (coût par appel, adaptateur, allocations, threads,
# `contexte`, borne native).
add_executable(microsim_bench catala_bench.cpp)
target_link_libraries(microsim_bench PRIVATE
  microsim_bench_support benchmark::benchmark microsim_warnings microsim_sanitizers OpenMP::OpenMP_CXX)

# Simulation complète chronométrée par lot (part de la législation) et
# décomptes pour l'extrapolation à ValeurOption.
add_executable(microsim_sim_profile sim_profile.cpp)
target_include_directories(microsim_sim_profile PRIVATE "${PROJECT_SOURCE_DIR}/src/app")
target_link_libraries(microsim_sim_profile PRIVATE
  microsim_bench_support microsim_app microsim_warnings microsim_sanitizers OpenMP::OpenMP_CXX)

# Les bancs ne doivent pas rouiller : une itération de chacun, sur une petite
# population, avec les tests [fast] (sous ASan/UBSan en dev).
if(MICROSIM_BUILD_TESTS)
  add_test(NAME bench.smoke
    COMMAND microsim_bench --benchmark_min_time=1x "--benchmark_filter=-threads:(8|12|16|22)$")
  add_test(NAME bench.sim_profile_smoke
    COMMAND microsim_sim_profile --households 20 --last-year 2022 --repetitions 1)
  set_tests_properties(bench.smoke bench.sim_profile_smoke PROPERTIES
    LABELS fast ENVIRONMENT "MICROSIM_BENCH_HOUSEHOLDS=30;MICROSIM_BENCH_MAX_ROWS=16")
  if("thread" IN_LIST MICROSIM_SANITIZE AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_program(SETARCH_PROGRAM setarch REQUIRED)
    set_target_properties(microsim_bench microsim_sim_profile PROPERTIES
      CROSSCOMPILING_EMULATOR "${SETARCH_PROGRAM};-R")
  endif()
endif()
