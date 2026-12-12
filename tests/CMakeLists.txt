include(Catch)

add_executable(microsim_tests
  test_types.cpp)

target_link_libraries(microsim_tests PRIVATE
  microsim_core microsim_warnings microsim_sanitizers Catch2::Catch2WithMain)

# Convention d'étiquettes Catch2 :
#   [fast] : tests unitaires rapides, lancés par le hook Stop
#   [slow] : tests longs (propriétés massives, différentiels), lancés en CI
catch_discover_tests(microsim_tests
  TEST_SPEC "[fast]"
  PROPERTIES LABELS fast)

catch_discover_tests(microsim_tests
  TEST_SPEC "[slow]"
  PROPERTIES LABELS slow)
