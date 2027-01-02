include(Catch)

add_executable(microsim_tests
  test_types.cpp
  test_rng.cpp
  test_rng_parallel.cpp
  test_table.cpp
  population/test_validate.cpp
  population/test_validate_droits.cpp
  population/test_replay.cpp
  population/test_duplication.cpp
  population/test_carriere.cpp
  population/test_inaptitude.cpp
  population/test_demographie.cpp
  population/test_immigration.cpp
  population/test_synthetic.cpp
  population/test_coverage.cpp
  support/population_gen.cpp
  support/mutators.cpp
  legislation/test_essai_c.cpp
  legislation/test_regime_general.cpp
  legislation/test_baremes_fp.cpp
  legislation/test_baremes_transitions.cpp
  legislation/test_fonction_publique.cpp
  legislation/test_liquidation_fp.cpp
  legislation/test_pension_publique.cpp
  legislation/test_rafp.cpp
  legislation/test_reversion.cpp
  legislation/test_aspa.cpp
  legislation/test_avpf.cpp
  legislation/test_aspa_simulation.cpp
  legislation/test_reversion_agirc_arrco.cpp
  legislation/test_ressources_reversion.cpp
  legislation/test_reversion_publique.cpp
  legislation/test_reversion_simulation.cpp
  legislation/test_native_bound.cpp
  legislation/test_native_backend.cpp
  legislation/test_native_liquidation_fp.cpp
  legislation/test_native_reversion.cpp
  legislation/test_ouverture.cpp
  legislation/test_enfants_rg.cpp
  legislation/test_carriere_effective.cpp
  legislation/test_carriere_longue.cpp
  legislation/test_rg_depuis_2023.cpp
  legislation/test_fp_inchangee.cpp
  legislation/test_retraite_progressive.cpp
  legislation/test_progressive_filtres.cpp
  legislation/test_progressive_simulation.cpp
  legislation/test_cumul.cpp
  legislation/test_cumul_simulation.cpp
  legislation/test_nouvelle_pension_simulation.cpp
  legislation/test_nouvelle_pension.cpp
  legislation/test_faits_carriere_longue.cpp
  legislation/test_debut_activite.cpp
  legislation/test_lots_rg.cpp
  legislation/test_aa_depuis_2019.cpp
  legislation/test_agirc_arrco.cpp
  legislation/test_coefficient_temporaire.cpp
  legislation/test_minimum_rg.cpp
  # Borne native de la tâche 12 : règle réécrite en int64, comparée à Catala.
  ${PROJECT_SOURCE_DIR}/bench/native_rules.cpp
  engine/test_registry.cpp
  engine/test_hazard.cpp
  engine/test_transitions.cpp
  engine/test_matrimonial.cpp
  engine/test_matching.cpp
  engine/test_households.cpp
  engine/test_immigration.cpp
  engine/test_simulate.cpp
  engine/test_simulate_threads.cpp
  engine/test_alignment.cpp
  calibration/test_moments.cpp
  calibration/test_poids.cpp
  calibration/test_calage.cpp
  engine/test_bilan.cpp
  engine/test_carriere_longue.cpp
  engine/test_depart_inaptes.cpp
  engine/test_departure.cpp
  engine/test_apres_depart.cpp
  engine/test_cumul_emploi.cpp
  engine/test_effet_rg.cpp
  engine/test_progressive.cpp
  engine/test_hasard_cale.cpp
  engine/test_valeur_option.cpp
  engine/test_simulate_full.cpp
  output/test_paired.cpp
  output/test_agregats_cumul.cpp
  output/test_regimes.cpp
  scenario/test_scenario.cpp
  app/test_run.cpp
  app/test_compare.cpp
  app/test_golden.cpp
  support/golden.cpp)

target_include_directories(microsim_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/bench")
# Barèmes du régime général (legislation/baremes/*.csv), lus par les tests.
target_compile_definitions(microsim_tests PRIVATE
  MICROSIM_LEGISLATION_DIR="${PROJECT_SOURCE_DIR}/legislation"
  MICROSIM_PARAMS_DIR="${PROJECT_SOURCE_DIR}/params"
  MICROSIM_TESTS_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
# Tests [slow] sur des populations réduites sous sanitizers (support/test_scale.hpp).
if(MICROSIM_SANITIZE)
  target_compile_definitions(microsim_tests PRIVATE MICROSIM_TEST_SANITIZED=1)
else()
  target_compile_definitions(microsim_tests PRIVATE MICROSIM_TEST_SANITIZED=0)
endif()

target_link_libraries(microsim_tests PRIVATE
  microsim_core microsim_legislation microsim_app microsim_warnings microsim_sanitizers Catch2::Catch2WithMain
  rapidcheck OpenMP::OpenMP_CXX)

# Régénération des sorties de référence (tests/golden/) : commande explicite,
# lancée par scripts/regen-golden.sh, jamais par ctest. Hors de « all » :
# support/golden.cpp est déjà compilé avec les tests.
add_executable(microsim_golden EXCLUDE_FROM_ALL golden_main.cpp support/golden.cpp)
target_include_directories(microsim_golden PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(microsim_golden PRIVATE MICROSIM_TESTS_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(microsim_golden PRIVATE microsim_app microsim_warnings microsim_sanitizers)

# TSan : le runtime de GCC 13 (et des Clang antérieurs à 18) plante au démarrage
# (« unexpected memory mapping ») sur les noyaux récents dont l'entropie ASLR
# est élevée (vm.mmap_rnd_bits = 32). On lance donc les tests sans ASLR :
# ctest et catch_discover_tests passent tous deux par CROSSCOMPILING_EMULATOR.
if("thread" IN_LIST MICROSIM_SANITIZE AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_program(SETARCH_PROGRAM setarch REQUIRED)
  set_target_properties(microsim_tests PROPERTIES
    CROSSCOMPILING_EMULATOR "${SETARCH_PROGRAM};-R")
endif()

# TSan et OpenMP : les primitives de synchronisation du runtime OpenMP doivent
# être visibles de TSan, sinon il signale de fausses courses (fin de région,
# barrières). On vérifie donc les sections OpenMP sous TSan avec Clang seulement :
#   - Clang + libomp : on lie Archer (outil OMPT de LLVM, libarcher_static.a)
#     dans le binaire, qui donne à TSan la sémantique de synchronisation
#     d'OpenMP. Les deux courses restantes sont internes à libomp et sont
#     supprimées par tsan_suppressions.cpp (« called_from_lib:libomp.so.5 »),
#     ce qui laisse détectées les courses de notre code ;
#   - GCC + libgomp : libgomp n'est pas instrumentée et il n'existe pas
#     d'équivalent d'Archer. Les tests [omp] sont écartés du preset tsan avec GCC ;
#     ils tournent avec GCC en dev et en release, et avec Clang en tsan (CI).
set(_microsim_test_spec_suffix "")
if("thread" IN_LIST MICROSIM_SANITIZE)
  target_sources(microsim_tests PRIVATE tsan_suppressions.cpp)
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    set(_omp_lib_dirs "")
    foreach(_lib IN LISTS OpenMP_CXX_LIB_NAMES)
      get_filename_component(_dir "${OpenMP_${_lib}_LIBRARY}" DIRECTORY)
      list(APPEND _omp_lib_dirs "${_dir}")
    endforeach()
    find_library(MICROSIM_ARCHER_STATIC NAMES archer_static
      HINTS ${_omp_lib_dirs} NO_DEFAULT_PATH)
    if(NOT MICROSIM_ARCHER_STATIC)
      message(FATAL_ERROR
        "TSan avec Clang : libarcher_static.a introuvable près de libomp "
        "(${_omp_lib_dirs}). Installer libomp-19-dev.")
    endif()
    # WHOLE_ARCHIVE : rien ne référence ompt_start_tool, que libomp cherche
    # au démarrage ; sans cela, l'éditeur de liens n'extrairait pas Archer.
    target_link_libraries(microsim_tests PRIVATE
      "$<LINK_LIBRARY:WHOLE_ARCHIVE,${MICROSIM_ARCHER_STATIC}>")
  else()
    set(_microsim_test_spec_suffix "~[omp]")
  endif()
endif()

# Convention d'étiquettes Catch2 :
#   [fast] : tests unitaires, lancés par « ctest -L fast » ; le hook Stop lance
#            ceux qui n'ont pas [long] (scripts/check-fast.sh)
#   [long] : en plus de [fast], test de plus de 2,5 s (« ctest --preset dev »,
#            un test à la fois). Hors du hook, partout ailleurs lancé comme les
#            autres [fast]. Simple étiquette Catch2 : ctest ne la voit pas.
#   [slow] : tests longs (propriétés massives, différentiels), lancés en CI
#   [omp]  : tests qui ouvrent des régions OpenMP (voir TSan ci-dessus)
#            y compris par les lots législatifs (lots_rg.cpp : un lot de plus
#            d'une tranche, soit plus de 64 liquidations, suffit)
#   [full_size] : tests [slow] valables seulement à la taille de référence (ci-dessous)
#
# Tests de propriétés (RapidCheck) : graine fixée sous ctest, pour qu'un test ne
# puisse pas échouer « parfois ». Lancé directement, le binaire tire une graine
# au hasard (exploration) ; en cas d'échec, RapidCheck affiche de quoi reproduire.
# Même valeur dans scripts/check-fast.sh, qui lance le binaire sans ctest.
set(_microsim_rc_params "RC_PARAMS=seed=20201 max_success=100 max_size=100")

catch_discover_tests(microsim_tests
  TEST_SPEC "[fast]${_microsim_test_spec_suffix}"
  PROPERTIES LABELS fast ENVIRONMENT "${_microsim_rc_params}")

# [full_size] : tests [slow] qui n'ont de sens qu'à la taille de référence
# (puissance statistique) ; écartés sous sanitizers, où les populations des
# tests [slow] sont divisées par 10 (support/test_scale.hpp).
set(_microsim_slow_spec_suffix "${_microsim_test_spec_suffix}")
if(MICROSIM_SANITIZE)
  string(APPEND _microsim_slow_spec_suffix "~[full_size]")
endif()
catch_discover_tests(microsim_tests
  TEST_SPEC "[slow]${_microsim_slow_spec_suffix}"
  PROPERTIES LABELS slow ENVIRONMENT "${_microsim_rc_params}")

# Tests d'échec de compilation (registre des modules, tâche 4). Chaque cas est
# compilé deux fois : témoin sans la faute (doit compiler), puis avec
# MICROSIM_EXPECT_FAILURE (doit échouer avec le message attendu). Les cibles sont
# hors de « all » ; ctest les construit via cmake/expect_compile_failure.cmake.
# Étiquette « compile » : hors du hook Stop et de « -L fast », lancés par check-full.sh et
# la CI. RESOURCE_LOCK : un seul ninja à la fois dans le répertoire de build.
set(_cf_expect_write_conflict
  "conflit d'ecriture@@WriteConflict@@toy::Age@@toy::Rejuvenation")
set(_cf_expect_implicit_lagged_read
  "lue avant d'etre produite@@ReadsLagged@@toy::Alive@@toy::EarningsNoLag@@toy::Mortality")
set(_cf_expect_faulty_variant
  "lue avant d'etre produite@@ReadsLagged@@toy::Alive@@toy::EarningsNoLag@@toy::Mortality")
set(_cf_expect_write_readonly
  "deleted@@toy::Age@@absente de Writes du module")

foreach(_case write_conflict implicit_lagged_read write_readonly faulty_variant)
  foreach(_variant ok fail)
    set(_tgt compile_fail_${_case}_${_variant})
    add_library(${_tgt} OBJECT EXCLUDE_FROM_ALL compile_fail/${_case}.cpp)
    target_include_directories(${_tgt} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(${_tgt} PRIVATE microsim_core microsim_warnings)
  endforeach()
  target_compile_definitions(compile_fail_${_case}_fail PRIVATE MICROSIM_EXPECT_FAILURE)
  add_test(NAME compile_fail.${_case}
    COMMAND "${CMAKE_COMMAND}"
      "-DBUILD_DIR=${CMAKE_BINARY_DIR}"
      "-DTARGET_OK=compile_fail_${_case}_ok"
      "-DTARGET_FAIL=compile_fail_${_case}_fail"
      "-DEXPECT=${_cf_expect_${_case}}"
      -P "${PROJECT_SOURCE_DIR}/cmake/expect_compile_failure.cmake")
  set_tests_properties(compile_fail.${_case} PROPERTIES
    LABELS compile RESOURCE_LOCK microsim_build_dir)
endforeach()
