# Parallélisme de compilation borné par la mémoire (générateur Ninja).
#
# Une unité de compilation des tests demande 550 à 700 Mio (GCC 13, tsan -O2,
# mesuré à la tâche 10 : en-têtes de Catch2, toml++, OpenMP) ; sur une machine à
# beaucoup de cœurs et peu de mémoire (22 threads, 7,7 Gio sous WSL2), Ninja
# lance un job par cœur et le noyau tue cc1plus. On réserve 800 Mio par
# compilation et 2 Gio par édition de liens (binaires avec Arrow et sanitizers).
# MICROSIM_COMPILE_JOBS / MICROSIM_LINK_JOBS forcent les valeurs.

cmake_host_system_information(RESULT _mem_mib QUERY TOTAL_PHYSICAL_MEMORY)
cmake_host_system_information(RESULT _cores QUERY NUMBER_OF_LOGICAL_CORES)

math(EXPR _compile_jobs "${_mem_mib} / 800")
math(EXPR _link_jobs "${_mem_mib} / 2048")
foreach(_v _compile_jobs _link_jobs)
  if(${_v} LESS 1)
    set(${_v} 1)
  endif()
  if(${_v} GREATER _cores)
    set(${_v} ${_cores})
  endif()
endforeach()

set(MICROSIM_COMPILE_JOBS "${_compile_jobs}" CACHE STRING "Compilations simultanées (défaut : mémoire / 800 Mio)")
set(MICROSIM_LINK_JOBS "${_link_jobs}" CACHE STRING "Éditions de liens simultanées (défaut : mémoire / 2 Gio)")

if(CMAKE_GENERATOR MATCHES "Ninja")
  set_property(GLOBAL APPEND PROPERTY JOB_POOLS
    microsim_compile=${MICROSIM_COMPILE_JOBS}
    microsim_link=${MICROSIM_LINK_JOBS})
  set(CMAKE_JOB_POOL_COMPILE microsim_compile)
  set(CMAKE_JOB_POOL_LINK microsim_link)
endif()
