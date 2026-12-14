# Test d'échec de compilation, lancé par ctest en mode script :
#
#   cmake -DBUILD_DIR=… -DTARGET_OK=… -DTARGET_FAIL=… -DEXPECT="re1@@re2" -P expect_compile_failure.cmake
#
#   1. TARGET_OK (témoin, sans la faute) doit compiler : l'échec attendu vient
#      donc bien de la ligne visée, pas d'une erreur sans rapport ;
#   2. TARGET_FAIL doit échouer ;
#   3. sa sortie doit contenir chaque expression régulière d'EXPECT (séparées
#      par « @@ »), avec GCC comme avec Clang.

foreach(var BUILD_DIR TARGET_OK TARGET_FAIL EXPECT)
  if(NOT DEFINED ${var})
    message(FATAL_ERROR "expect_compile_failure : ${var} manquant")
  endif()
endforeach()
string(REPLACE "@@" ";" _expect "${EXPECT}")

execute_process(
  COMMAND "${CMAKE_COMMAND}" --build "${BUILD_DIR}" --target "${TARGET_OK}"
  RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "le témoin ${TARGET_OK} ne compile pas :\n${_out}")
endif()

execute_process(
  COMMAND "${CMAKE_COMMAND}" --build "${BUILD_DIR}" --target "${TARGET_FAIL}"
  RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
if(_rc EQUAL 0)
  message(FATAL_ERROR "${TARGET_FAIL} compile alors qu'il doit échouer")
endif()

foreach(_re IN LISTS _expect)
  if(NOT _out MATCHES "${_re}")
    message(FATAL_ERROR "message attendu absent : « ${_re} »\n--- sortie du compilateur ---\n${_out}")
  endif()
endforeach()

# Montre la première erreur, pour le journal de ctest.
string(REGEX MATCH "[^\n]*(error:|static assertion failed)[^\n]*" _first "${_out}")
message(STATUS "échec attendu, message conforme : ${_first}")
