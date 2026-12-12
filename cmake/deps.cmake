# Dépendances externes, toutes épinglées.
# Règle : on n'ajoute une dépendance que lorsqu'une tâche en a besoin
# (voir docs/plan-J1.md). SYSTEM évite que nos -Werror s'appliquent à leurs en-têtes.
include(FetchContent)

FetchContent_Declare(Catch2
  GIT_REPOSITORY https://github.com/catchorg/Catch2.git
  GIT_TAG        v3.5.2
  GIT_SHALLOW    TRUE
  SYSTEM)
FetchContent_MakeAvailable(Catch2)
list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")

# Exceptions, hors FetchContent (tâche 1) :
#   - Catala 1.3.2 et Clerk : compilateur OCaml installé par opam, vérifié par
#     cmake/catala.cmake ; procédure dans legislation/README.md.
#   - GMP : bibliothèque système (libgmp-dev), exigée par le runtime C de Catala,
#     trouvée par pkg-config dans cmake/catala.cmake.

# À ajouter au fil du plan J1, versions à épingler au moment de l'ajout :
#   - Random123 (Philox)   : tâche 2
#   - RapidCheck           : tâche 3
#   - toml++               : tâche 10
#   - Arrow / Parquet      : tâche 10
#   - Google Benchmark     : tâche 12
