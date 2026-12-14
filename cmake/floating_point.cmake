# Règles du calcul flottant (tâche 10, SPEC.md § 9 et § 11).
#
# Le déterminisme est garanti pour un même binaire. Il ne l'est pas entre GCC et
# Clang, ni entre deux niveaux d'optimisation : pliage de constantes, inlining de
# exp/log, contraction a·b + c en FMA peuvent changer le dernier bit d'un risque,
# donc un seuil d'alignement, donc une trajectoire. Pour limiter ces écarts :
#
#   - -ffp-contract=off : pas de contraction en FMA, ni dans une expression
#     (Clang contracte par défaut, GCC ne le fait pas en mode ISO) ;
#   - -fno-fast-math : explicite ;
#   - refus, à la configuration, des options qui changent la sémantique IEEE ou
#     dépendent de la machine de construction ;
#   - #error sur __FAST_MATH__ et __FINITE_MATH_ONLY__ (include/microsim/types.hpp).

foreach(_var IN ITEMS
    CMAKE_CXX_FLAGS CMAKE_CXX_FLAGS_DEBUG CMAKE_CXX_FLAGS_RELEASE
    CMAKE_CXX_FLAGS_RELWITHDEBINFO CMAKE_CXX_FLAGS_MINSIZEREL
    CMAKE_C_FLAGS CMAKE_C_FLAGS_DEBUG CMAKE_C_FLAGS_RELEASE
    CMAKE_C_FLAGS_RELWITHDEBINFO CMAKE_C_FLAGS_MINSIZEREL)
  if("${${_var}}" MATCHES "(-ffast-math|-Ofast|-funsafe-math-optimizations|-ffinite-math-only|-fassociative-math|-freciprocal-math|-march=native|-mfma|-ffp-contract=fast)")
    message(FATAL_ERROR
      "${_var} contient « ${CMAKE_MATCH_1} », interdit : le déterminisme des "
      "sorties suppose la sémantique IEEE stricte (cmake/floating_point.cmake).")
  endif()
endforeach()

add_library(microsim_fp INTERFACE)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(microsim_fp INTERFACE -ffp-contract=off -fno-fast-math)
endif()
