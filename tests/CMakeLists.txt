include(Catch)

add_executable(microsim_tests
  test_types.cpp
  legislation/test_essai_c.cpp)

target_link_libraries(microsim_tests PRIVATE
  microsim_core microsim_legislation microsim_warnings microsim_sanitizers Catch2::Catch2WithMain)

# TSan : le runtime de GCC 13 (et des Clang antérieurs à 18) plante au démarrage
# (« unexpected memory mapping ») sur les noyaux récents dont l'entropie ASLR
# est élevée (vm.mmap_rnd_bits = 32). On lance donc les tests sans ASLR :
# ctest et catch_discover_tests passent tous deux par CROSSCOMPILING_EMULATOR.
if("thread" IN_LIST MICROSIM_SANITIZE AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_program(SETARCH_PROGRAM setarch REQUIRED)
  set_target_properties(microsim_tests PROPERTIES
    CROSSCOMPILING_EMULATOR "${SETARCH_PROGRAM};-R")
endif()

# Convention d'étiquettes Catch2 :
#   [fast] : tests unitaires rapides, lancés par le hook Stop
#   [slow] : tests longs (propriétés massives, différentiels), lancés en CI
catch_discover_tests(microsim_tests
  TEST_SPEC "[fast]"
  PROPERTIES LABELS fast)

catch_discover_tests(microsim_tests
  TEST_SPEC "[slow]"
  PROPERTIES LABELS slow)
