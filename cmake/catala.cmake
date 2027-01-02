# Législation Catala compilée en C (SPEC.md § 7.3, tâche 1 de docs/plan-J1.md).
#
# Le C est généré à la compilation par `clerk build` dans le dossier de
# construction ; il n'est jamais versionné ni modifié à la main.
#
# Catala n'est pas une dépendance FetchContent : c'est un compilateur OCaml
# installé par opam (procédure dans legislation/README.md). Son runtime C
# dépend de GMP, bibliothèque système (paquet libgmp-dev). Exception à la règle
# « dépendances via cmake/deps.cmake », signalée dans ce fichier-là.

set(MICROSIM_CATALA_VERSION "1.3.2")

# --- Outils ------------------------------------------------------------------

# Sans `eval $(opam env)` dans le shell, on demande à opam où est le switch.
find_program(MICROSIM_OPAM opam)
set(_catala_hints "")
if(MICROSIM_OPAM)
  execute_process(COMMAND ${MICROSIM_OPAM} var bin
    OUTPUT_VARIABLE _opam_bin OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET RESULT_VARIABLE _opam_res)
  if(_opam_res EQUAL 0)
    set(_catala_hints "${_opam_bin}")
  endif()
endif()

find_program(MICROSIM_CATALA catala HINTS ${_catala_hints} REQUIRED)
find_program(MICROSIM_CLERK clerk HINTS ${_catala_hints} REQUIRED)

execute_process(COMMAND ${MICROSIM_CATALA} --version
  OUTPUT_VARIABLE _catala_version OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT _catala_version STREQUAL MICROSIM_CATALA_VERSION)
  message(FATAL_ERROR
    "Catala ${MICROSIM_CATALA_VERSION} attendu, ${_catala_version} trouvé "
    "(${MICROSIM_CATALA}). Voir legislation/README.md.")
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(GMP REQUIRED IMPORTED_TARGET gmp)

# --- Génération du C ---------------------------------------------------------

set(_leg_dir "${PROJECT_SOURCE_DIR}/legislation")
set(_catala_out "${PROJECT_BINARY_DIR}/catala")
set(_c_dir "${_catala_out}/_targets/c")

# Runtime et bibliothèque standard livrés par Clerk dans libcatala/.
# Liste propre à Catala 1.3.2 (libcatala/make.deps) : à revoir à chaque
# changement de version, d'où la vérification de version ci-dessus.
set(_libcatala_sources
  catala_runtime dates_calc
  Date_internal Decimal_internal List_internal Money_internal Period_internal)
foreach(_lang IN ITEMS fr en)
  foreach(_mod IN ITEMS Date Decimal Duration Integer List Money MonthYear Period Stdlib)
    list(APPEND _libcatala_sources "${_mod}_${_lang}")
  endforeach()
endforeach()
list(TRANSFORM _libcatala_sources PREPEND "${_c_dir}/libcatala/")
list(TRANSFORM _libcatala_sources APPEND ".c")

# Modules des cibles déclarées dans legislation/clerk.toml.
set(_module_sources
  "${_c_dir}/essais/Essai_c.c"
  "${_c_dir}/regime_general/Rg_parametres.c"
  "${_c_dir}/regime_general/Rg_acquisition.c"
  "${_c_dir}/regime_general/Rg_carriere_longue.c"
  "${_c_dir}/regime_general/Rg_retraite_progressive.c"
  "${_c_dir}/regime_general/Rg_inaptitude.c"
  "${_c_dir}/regime_general/Rg_liquidation.c"
  "${_c_dir}/regime_general/Rg_enfants.c"
  "${_c_dir}/regime_general/Rg_minimum.c"
  "${_c_dir}/regime_general/Rg_reversion.c"
  "${_c_dir}/regime_general/Rg_service.c"
  "${_c_dir}/regime_general/Rg_nouvelle_pension.c"
  "${_c_dir}/agirc_arrco/Aa_acquisition.c"
  "${_c_dir}/agirc_arrco/Aa_liquidation.c"
  "${_c_dir}/agirc_arrco/Aa_avant_2019.c"
  "${_c_dir}/agirc_arrco/Aa_coefficients_temporaires.c"
  "${_c_dir}/agirc_arrco/Aa_reversion.c"
  "${_c_dir}/fonction_publique/Fp_acquisition.c"
  "${_c_dir}/fonction_publique/Fp_coordination.c"
  "${_c_dir}/fonction_publique/Fp_liquidation.c"
  "${_c_dir}/fonction_publique/Fp_rafp.c"
  "${_c_dir}/fonction_publique/Fp_reversion.c"
  "${_c_dir}/commun/Aspa.c"
  "${_c_dir}/commun/Cumul.c")

file(GLOB_RECURSE _catala_inputs CONFIGURE_DEPENDS
  "${_leg_dir}/*.catala_fr")
list(FILTER _catala_inputs EXCLUDE REGEX "/_build/|/_targets/")

# Clerk lance les outils OCaml du switch (ocamlfind, ocamlc…) par le PATH :
# sans `eval $(opam env)`, il trouverait ceux du système (/usr/lib/ocaml) et
# échouerait. On place donc le dossier bin du switch en tête du PATH.
get_filename_component(_catala_bin "${MICROSIM_CATALA}" DIRECTORY)

add_custom_command(
  OUTPUT ${_libcatala_sources} ${_module_sources}
  COMMAND ${CMAKE_COMMAND} -E env "PATH=${_catala_bin}:$ENV{PATH}"
          ${MICROSIM_CLERK} build
          --exe=${MICROSIM_CATALA}
          --build-dir=${_catala_out}/_build
          --target-dir=${_catala_out}/_targets
  WORKING_DIRECTORY "${_leg_dir}"
  DEPENDS ${_catala_inputs} "${_leg_dir}/clerk.toml"
  COMMENT "Catala : génération du C (clerk build)"
  VERBATIM)

# --- Dates : correctif toujours appliqué ------------------------------------

# dc_add_months se trompe sur les multiples négatifs de 12 mois : voir
# cmake/catala_dates_patch.cmake. Correctif d'exactitude, pas d'option.
set(_dates_in "${_c_dir}/libcatala/dates_calc.c")
set(_dates_out "${_catala_out}/dates_calc_microsim.c")
add_custom_command(
  OUTPUT "${_dates_out}"
  COMMAND ${CMAKE_COMMAND} "-DIN=${_dates_in}" "-DOUT=${_dates_out}"
          -P "${PROJECT_SOURCE_DIR}/cmake/catala_dates_patch.cmake"
  DEPENDS "${_dates_in}" "${PROJECT_SOURCE_DIR}/cmake/catala_dates_patch.cmake"
  COMMENT "Catala : copie corrigée de dates_calc.c"
  VERBATIM)
list(REMOVE_ITEM _libcatala_sources "${_dates_in}")
list(APPEND _libcatala_sources "${_dates_out}")

# --- Runtime corrigé (tâche 12) ----------------------------------------------

# Désactivées par défaut : le runtime livré est compilé tel quel. Voir
# cmake/catala_runtime_patch.cmake et docs/mesures-catala-J1.md.
option(MICROSIM_CATALA_RUNTIME_PATCH
  "Runtime Catala sûr en multi-thread (zconst_100 propre au thread), appels sans verrou" OFF)
option(MICROSIM_CATALA_COUNT_ALLOCS
  "Compteurs d'allocation dans le runtime Catala (bancs d'essai seulement)" OFF)

if(MICROSIM_CATALA_RUNTIME_PATCH OR MICROSIM_CATALA_COUNT_ALLOCS)
  set(_runtime_in "${_c_dir}/libcatala/catala_runtime.c")
  set(_runtime_out "${_catala_out}/catala_runtime_microsim.c")
  add_custom_command(
    OUTPUT "${_runtime_out}"
    COMMAND ${CMAKE_COMMAND}
            "-DIN=${_runtime_in}" "-DOUT=${_runtime_out}"
            "-DTHREAD_SAFE=${MICROSIM_CATALA_RUNTIME_PATCH}"
            "-DCOUNT_ALLOCS=${MICROSIM_CATALA_COUNT_ALLOCS}"
            -P "${PROJECT_SOURCE_DIR}/cmake/catala_runtime_patch.cmake"
    DEPENDS "${_runtime_in}" "${PROJECT_SOURCE_DIR}/cmake/catala_runtime_patch.cmake"
    COMMENT "Catala : copie corrigée du runtime"
    VERBATIM)
  list(REMOVE_ITEM _libcatala_sources "${_runtime_in}")
  list(APPEND _libcatala_sources "${_runtime_out}")
endif()

# --- Bibliothèque C ----------------------------------------------------------

# Code généré, C89 : on ne lui applique pas microsim_warnings (-Wconversion…
# échouerait sur un code qu'on n'a pas le droit de modifier). Ses en-têtes sont
# inclus en SYSTEM pour ne pas déclencher nos avertissements côté C++.
add_library(microsim_catala_c STATIC ${_libcatala_sources} ${_module_sources})
set_target_properties(microsim_catala_c PROPERTIES
  C_STANDARD 90 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
  POSITION_INDEPENDENT_CODE ON)
target_include_directories(microsim_catala_c SYSTEM PUBLIC
  "${_c_dir}/libcatala" "${_c_dir}/essais" "${_c_dir}/regime_general" "${_c_dir}/agirc_arrco"
  "${_c_dir}/fonction_publique" "${_c_dir}/commun")
# Défaut du runtime Catala 1.3.2 : catala_malloc calcule `ptr + sz` alors que
# ptr vaut NULL (premier appel sur un tas vide), avant de tester la place
# restante. Formellement indéfini, sans effet en pratique ; UBSan de Clang
# l'arrête (« applying non-zero offset to null pointer »). On ne peut pas
# corriger ce code : on retire ce seul contrôle, pour cette seule bibliothèque.
# Voir docs/mesures-catala-J1.md.
# L'option doit venir après -fsanitize=undefined : CMake place les options des
# bibliothèques liées après celles de la cible, d'où cette cible d'interface
# liée après microsim_sanitizers.
add_library(microsim_catala_c_sanitizer_exceptions INTERFACE)
if("undefined" IN_LIST MICROSIM_SANITIZE)
  target_compile_options(microsim_catala_c_sanitizer_exceptions INTERFACE
    -fno-sanitize=pointer-overflow)
  # Second défaut, vu par Clang seulement (-fsanitize=function, inclus dans
  # -fsanitize=undefined pour le C depuis Clang 17, absent de GCC) : le runtime
  # appelle les fermetures du code généré par un pointeur de fonction de type
  # générique (catala_runtime.c, « call to function closure_annees_retenues
  # through pointer to incorrect function type »). C'est la conception du
  # backend C de Catala ; même traitement, pour cette seule bibliothèque.
  if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    target_compile_options(microsim_catala_c_sanitizer_exceptions INTERFACE
      -fno-sanitize=function)
  endif()
endif()

target_link_libraries(microsim_catala_c
  PUBLIC PkgConfig::GMP
  PRIVATE microsim_sanitizers microsim_catala_c_sanitizer_exceptions)
