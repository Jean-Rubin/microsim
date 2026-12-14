# Arrow C++ / Parquet (tâche 10) : écriture des sorties en Parquet.
#
# Arrow ne se prête pas à add_subdirectory : on le construit une fois, à la
# configuration, dans un cache partagé par les presets, puis on le trouve par
# find_package. Choix et mesures : docs/plan-J1.md, tâche 10.
#
#   - source : archive officielle, version et SHA-256 épinglés ci-dessous ;
#   - dépendances d'Arrow (Boost, Thrift, zstd, xsimd) : « BUNDLED », versions et
#     SHA-256 épinglés par Arrow lui-même (cpp/thirdparty/versions.txt) ;
#   - construction minimale, statique, Release, sans sanitizer : Arrow n'est
#     jamais instrumenté. jemalloc et mimalloc sont désactivés pour qu'ASan voie
#     les allocations ; pas de SIMD à l'exécution, pour un binaire identique d'une
#     machine à l'autre ;
#   - cache : ${MICROSIM_DEPS_CACHE}/arrow-<version>-<compilateur>-<version>-<hash
#     des options>. Un verrou évite deux constructions simultanées ;
#   - les cibles importées ont des en-têtes SYSTEM : nos avertissements ne s'y
#     appliquent pas.
#
# Réseau nécessaire à la première configuration seulement (archive d'Arrow et
# dépendances embarquées).

set(MICROSIM_ARROW_VERSION "26.0.1")
set(MICROSIM_ARROW_SHA256 "1dd1b6701d9de58a4ed82b107539682f46ef6b9e22747e18e03204125c05a987")
set(MICROSIM_ARROW_URL
  "https://archive.apache.org/dist/arrow/arrow-${MICROSIM_ARROW_VERSION}/apache-arrow-${MICROSIM_ARROW_VERSION}.tar.gz")

set(MICROSIM_DEPS_CACHE "${PROJECT_SOURCE_DIR}/.deps-cache" CACHE PATH
  "Cache des dépendances construites hors du projet (Arrow)")

set(_arrow_options
  -DCMAKE_BUILD_TYPE=Release
  -DARROW_BUILD_STATIC=ON
  -DARROW_BUILD_SHARED=OFF
  -DARROW_PARQUET=ON
  -DARROW_WITH_ZSTD=ON
  -DARROW_DEPENDENCY_SOURCE=BUNDLED
  -DARROW_DEPENDENCY_USE_SHARED=OFF
  -DARROW_MIMALLOC=OFF
  -DARROW_JEMALLOC=OFF
  -DARROW_WITH_BACKTRACE=OFF
  -DARROW_WITH_UTF8PROC=OFF
  -DARROW_WITH_RE2=OFF
  -DARROW_SIMD_LEVEL=NONE
  -DARROW_RUNTIME_SIMD_LEVEL=NONE
  -DPARQUET_REQUIRE_ENCRYPTION=OFF
  -DARROW_USE_CCACHE=OFF)

string(SHA256 _arrow_key
  "${MICROSIM_ARROW_VERSION};${MICROSIM_ARROW_SHA256};${_arrow_options};${CMAKE_C_COMPILER};${CMAKE_CXX_COMPILER};${CMAKE_CXX_COMPILER_VERSION}")
string(SUBSTRING "${_arrow_key}" 0 12 _arrow_key)
set(_arrow_root "${MICROSIM_DEPS_CACHE}/arrow-${MICROSIM_ARROW_VERSION}-${CMAKE_CXX_COMPILER_ID}-${CMAKE_CXX_COMPILER_VERSION}-${_arrow_key}")
set(MICROSIM_ARROW_PREFIX "${_arrow_root}/install")

file(MAKE_DIRECTORY "${MICROSIM_DEPS_CACHE}")
file(LOCK "${MICROSIM_DEPS_CACHE}/arrow.lock" GUARD FILE TIMEOUT 3600)

if(NOT EXISTS "${_arrow_root}/complete")
  message(STATUS "Arrow ${MICROSIM_ARROW_VERSION} : construction dans ${_arrow_root} (une fois par compilateur)")
  file(REMOVE_RECURSE "${_arrow_root}")
  set(_archive "${MICROSIM_DEPS_CACHE}/apache-arrow-${MICROSIM_ARROW_VERSION}.tar.gz")
  if(EXISTS "${_archive}")
    file(SHA256 "${_archive}" _have)
    if(NOT _have STREQUAL MICROSIM_ARROW_SHA256)
      file(REMOVE "${_archive}")
    endif()
  endif()
  if(NOT EXISTS "${_archive}")
    file(DOWNLOAD "${MICROSIM_ARROW_URL}" "${_archive}"
      EXPECTED_HASH SHA256=${MICROSIM_ARROW_SHA256} STATUS _dl)
    list(GET _dl 0 _dl_code)
    if(NOT _dl_code EQUAL 0)
      message(FATAL_ERROR "Téléchargement d'Arrow impossible : ${_dl}")
    endif()
  endif()
  file(ARCHIVE_EXTRACT INPUT "${_archive}" DESTINATION "${_arrow_root}")
  set(_src "${_arrow_root}/apache-arrow-${MICROSIM_ARROW_VERSION}/cpp")
  set(_bld "${_arrow_root}/build")
  string(TIMESTAMP _t0 "%s")
  execute_process(
    COMMAND ${CMAKE_COMMAND} -S "${_src}" -B "${_bld}" -G Ninja
      -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
      -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
      -DCMAKE_INSTALL_PREFIX=${MICROSIM_ARROW_PREFIX}
      ${_arrow_options}
    OUTPUT_FILE "${_arrow_root}/configure.log" ERROR_FILE "${_arrow_root}/configure.log"
    RESULT_VARIABLE _res)
  if(NOT _res EQUAL 0)
    message(FATAL_ERROR "Configuration d'Arrow en échec : voir ${_arrow_root}/configure.log")
  endif()
  execute_process(
    # Parallélisme borné par la mémoire (cmake/job_pools.cmake).
    COMMAND ${CMAKE_COMMAND} --build "${_bld}" --target install --parallel ${MICROSIM_COMPILE_JOBS}
    OUTPUT_FILE "${_arrow_root}/build.log" ERROR_FILE "${_arrow_root}/build.log"
    RESULT_VARIABLE _res)
  if(NOT _res EQUAL 0)
    message(FATAL_ERROR "Construction d'Arrow en échec : voir ${_arrow_root}/build.log")
  endif()
  string(TIMESTAMP _t1 "%s")
  math(EXPR _dt "${_t1} - ${_t0}")
  message(STATUS "Arrow ${MICROSIM_ARROW_VERSION} construit en ${_dt} s")
  # Le dossier de construction et les sources ne servent plus.
  file(REMOVE_RECURSE "${_bld}" "${_arrow_root}/apache-arrow-${MICROSIM_ARROW_VERSION}")
  file(WRITE "${_arrow_root}/complete" "${_arrow_key}\n")
endif()

file(LOCK "${MICROSIM_DEPS_CACHE}/arrow.lock" RELEASE)

find_package(Arrow ${MICROSIM_ARROW_VERSION} EXACT CONFIG REQUIRED
  PATHS "${MICROSIM_ARROW_PREFIX}" NO_DEFAULT_PATH)
find_package(Parquet ${MICROSIM_ARROW_VERSION} EXACT CONFIG REQUIRED
  PATHS "${MICROSIM_ARROW_PREFIX}" NO_DEFAULT_PATH)
