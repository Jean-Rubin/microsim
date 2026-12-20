# Dépendances externes, toutes épinglées.
# Règle : on n'ajoute une dépendance que lorsqu'une tâche en a besoin
# (voir docs/plan-J1.md). SYSTEM évite que nos -Werror s'appliquent à leurs en-têtes.
include(FetchContent)

# --- Dépendances du cœur (toujours nécessaires) -----------------------------

# Random123 (Philox), tâche 2. Bibliothèque d'en-têtes seulement, sans
# CMakeLists.txt : FetchContent_MakeAvailable se contente de télécharger les
# sources, et l'on déclare nous-mêmes une cible INTERFACE dont les en-têtes
# sont SYSTEM. Épinglé par hash de commit (étiquette v1.14.0).
FetchContent_Declare(random123
  GIT_REPOSITORY https://github.com/DEShawResearch/random123.git
  GIT_TAG        726a093cd9a73f3ec3c8d7a70ff10ed8efec8d13 # v1.14.0
  SYSTEM)
FetchContent_MakeAvailable(random123)
add_library(random123 INTERFACE)
target_include_directories(random123 SYSTEM INTERFACE "${random123_SOURCE_DIR}/include")

# OpenMP : parallélisme sur les colonnes (SPEC.md § 11). Fourni par le
# compilateur (libgomp pour GCC, libomp pour Clang : paquet libomp-19-dev).
find_package(OpenMP REQUIRED COMPONENTS CXX)

# toml++, tâche 10 : lecture des scénarios et écriture du manifeste.
# Bibliothèque d'en-têtes ; épinglée par hash de commit (étiquette v3.5.1).
# TOML_EXCEPTIONS=0 sur une cible INTERFACE commune : toutes nos unités de
# traduction voient la même configuration (sinon, violation de l'ODR) et
# l'analyse renvoie un résultat au lieu de lever une exception.
FetchContent_Declare(tomlplusplus
  GIT_REPOSITORY https://github.com/marzer/tomlplusplus.git
  GIT_TAG        efd80e03356af65c7d4e61c56ffb326b34f8d0f4 # v3.5.1
  SYSTEM)
FetchContent_MakeAvailable(tomlplusplus)
add_library(microsim_toml INTERFACE)
target_link_libraries(microsim_toml INTERFACE tomlplusplus::tomlplusplus)
target_compile_definitions(microsim_toml INTERFACE TOML_EXCEPTIONS=0)

# Arrow C++ / Parquet, tâche 10 : sorties. Construit hors du projet, une fois par
# compilateur (cmake/arrow.cmake).
include(cmake/arrow.cmake)

# --- Dépendances des tests ---------------------------------------------------

if(MICROSIM_BUILD_TESTS)
  FetchContent_Declare(Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        v3.5.2
    GIT_SHALLOW    TRUE
    SYSTEM)
  FetchContent_MakeAvailable(Catch2)
  list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")

  # RapidCheck, tâche 3 : tests de propriétés (invariants de population).
  # Le projet ne publie pas de versions : épinglé par hash de commit
  # (master du 5 octobre 2026). Son CMakeLists.txt fixe C++11 pour sa propre
  # bibliothèque ; ses en-têtes compilent en C++23 (std::invoke_result).
  # On utilise rc::check, pas l'intégration Catch (écrite pour Catch2 v2).
  FetchContent_Declare(rapidcheck
    GIT_REPOSITORY https://github.com/emil-e/rapidcheck.git
    GIT_TAG        2c3c4365aca21ef4e612768fdc95b1ce8b39a651
    SYSTEM)
  FetchContent_MakeAvailable(rapidcheck)
endif()

# --- Dépendances des bancs d'essai -----------------------------------------------

if(MICROSIM_BUILD_BENCH)
  # Google Benchmark, tâche 12 : mesures du backend Catala (bench/). Épinglé par
  # hash de commit (étiquette v1.10.0). Ses propres tests et son -Werror sont
  # désactivés : nos options ne s'appliquent qu'à nos cibles.
  set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
  set(BENCHMARK_ENABLE_GTEST_TESTS OFF CACHE BOOL "" FORCE)
  set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
  set(BENCHMARK_ENABLE_WERROR OFF CACHE BOOL "" FORCE)
  set(BENCHMARK_INSTALL_DOCS OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(benchmark
    GIT_REPOSITORY https://github.com/google/benchmark.git
    GIT_TAG        f2bc56f35f4f2c9921496d19e25f558e69d1eff7 # v1.10.0
    SYSTEM)
  FetchContent_MakeAvailable(benchmark)
endif()

# Exceptions, hors FetchContent (tâche 1) :
#   - Catala 1.3.2 et Clerk : compilateur OCaml installé par opam, vérifié par
#     cmake/catala.cmake ; procédure dans legislation/README.md.
#   - GMP : bibliothèque système (libgmp-dev), exigée par le runtime C de Catala,
#     trouvée par pkg-config dans cmake/catala.cmake.

