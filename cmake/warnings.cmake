# Avertissements stricts, appliqués à nos cibles seulement (jamais aux dépendances).
# Les erreurs sont limitées à 3 pour garder des messages courts.
add_library(microsim_warnings INTERFACE)
# Toutes nos cibles lient microsim_warnings : elles reçoivent ainsi les règles
# flottantes (cmake/floating_point.cmake).
target_link_libraries(microsim_warnings INTERFACE microsim_fp)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(microsim_warnings INTERFACE
    -Wall -Wextra -Wpedantic
    -Wconversion -Wsign-conversion -Wshadow
    -Wnon-virtual-dtor -Wold-style-cast -Wcast-align
    -Wnull-dereference -Wdouble-promotion -Wimplicit-fallthrough
    -Werror)
endif()

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  target_compile_options(microsim_warnings INTERFACE -fmax-errors=3)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  target_compile_options(microsim_warnings INTERFACE -ferror-limit=3)
endif()
