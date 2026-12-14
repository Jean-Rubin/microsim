# Informations de construction pour le manifeste des exécutions (tâche 10).
#
# Deux usages :
#   - inclus par CMakeLists.txt : déclare la cible microsim_build_info, lancée à
#     chaque construction, qui (re)génère build_info.cpp ;
#   - en mode script (-P), lancé par cette cible : interroge git et écrit le
#     fichier, seulement si son contenu change (configure_file), ce qui évite de
#     recompiler et de relier à chaque construction.
#
# L'état git est celui du moment de la CONSTRUCTION : il décrit le code
# réellement présent dans le binaire, pas l'état du dépôt à l'exécution.

if(CMAKE_SCRIPT_MODE_FILE)
  set(_commit "unknown")
  set(_dirty "false")
  set(_diff "")
  find_program(_git git)
  if(_git)
    execute_process(COMMAND ${_git} -C "${SOURCE_DIR}" rev-parse HEAD
      OUTPUT_VARIABLE _out RESULT_VARIABLE _res OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(_res EQUAL 0)
      set(_commit "${_out}")
      execute_process(COMMAND ${_git} -C "${SOURCE_DIR}" status --porcelain --untracked-files=no
        OUTPUT_VARIABLE _status OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
      if(NOT _status STREQUAL "")
        set(_dirty "true")
        execute_process(COMMAND ${_git} -C "${SOURCE_DIR}" diff HEAD
          OUTPUT_VARIABLE _patch ERROR_QUIET)
        string(SHA256 _diff "${_patch}")
      endif()
    endif()
  endif()
  file(READ "${OPTIONS_FILE}" MICROSIM_COMPILE_OPTIONS)
  string(STRIP "${MICROSIM_COMPILE_OPTIONS}" MICROSIM_COMPILE_OPTIONS)
  string(REPLACE "\\" "\\\\" MICROSIM_COMPILE_OPTIONS "${MICROSIM_COMPILE_OPTIONS}")
  string(REPLACE "\"" "\\\"" MICROSIM_COMPILE_OPTIONS "${MICROSIM_COMPILE_OPTIONS}")
  set(MICROSIM_GIT_COMMIT "${_commit}")
  set(MICROSIM_GIT_DIRTY "${_dirty}")
  set(MICROSIM_GIT_DIFF_SHA256 "${_diff}")
  configure_file("${TEMPLATE}" "${OUTPUT}" @ONLY)
  return()
endif()

set(_bi_dir "${PROJECT_BINARY_DIR}/generated")
set(MICROSIM_BUILD_INFO_CPP "${_bi_dir}/build_info.cpp")
string(TOUPPER "${CMAKE_BUILD_TYPE}" _bt)
# Options effectives de microsim_app, usages transitifs compris (avertissements,
# règles flottantes, sanitizers), plus les options globales du type de build.
file(GENERATE OUTPUT "${_bi_dir}/compile_options.txt"
  CONTENT "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${_bt}} $<JOIN:$<TARGET_PROPERTY:microsim_app,COMPILE_OPTIONS>, >\n"
  CONDITION "$<COMPILE_LANGUAGE:CXX>")
add_custom_target(microsim_build_info ALL
  COMMAND ${CMAKE_COMMAND}
    "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DOPTIONS_FILE=${_bi_dir}/compile_options.txt"
    "-DTEMPLATE=${PROJECT_SOURCE_DIR}/src/app/build_info.cpp.in"
    "-DCMAKE_CXX_COMPILER_ID=${CMAKE_CXX_COMPILER_ID}"
    "-DCMAKE_CXX_COMPILER_VERSION=${CMAKE_CXX_COMPILER_VERSION}"
    "-DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}"
    "-DOUTPUT=${MICROSIM_BUILD_INFO_CPP}"
    -P "${PROJECT_SOURCE_DIR}/cmake/build_info.cmake"
  BYPRODUCTS "${MICROSIM_BUILD_INFO_CPP}"
  COMMENT "Informations de construction (git, compilateur)"
  VERBATIM)
