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

# --- Dépendances des tests ---------------------------------------------------

if(MICROSIM_BUILD_TESTS)
  FetchContent_Declare(Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        v3.5.2
    GIT_SHALLOW    TRUE
    SYSTEM)
  FetchContent_MakeAvailable(Catch2)
  list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
endif()

# Exceptions, hors FetchContent (tâche 1) :
#   - Catala 1.3.2 et Clerk : compilateur OCaml installé par opam, vérifié par
#     cmake/catala.cmake ; procédure dans legislation/README.md.
#   - GMP : bibliothèque système (libgmp-dev), exigée par le runtime C de Catala,
#     trouvée par pkg-config dans cmake/catala.cmake.

# À ajouter au fil du plan J1, versions à épingler au moment de l'ajout :
#   - RapidCheck           : tâche 3
#   - toml++               : tâche 10
#   - Arrow / Parquet      : tâche 10
#   - Google Benchmark     : tâche 12
