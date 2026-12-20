# Copie corrigée du runtime C de Catala 1.3.2 (tâche 12, docs/mesures-catala-J1.md).
#
# Lancé en mode script (cmake -P) à la compilation, après `clerk build` :
#   -DIN=<catala_runtime.c livré par Clerk>  -DOUT=<copie corrigée>
#   -DTHREAD_SAFE=ON|OFF  -DCOUNT_ALLOCS=ON|OFF
#
# Le runtime livré n'est jamais modifié : on en écrit une copie dans le dossier
# de construction. Chaque remplacement doit trouver son motif exactement une
# fois, sinon la construction échoue (un changement de version de Catala ne
# passe pas inaperçu).
#
# THREAD_SAFE : `zconst_100` (constante 100 des arrondis monétaires, état de
# processus réinitialisé dans le tas du thread appelant à chaque catala_do)
# devient propre au thread. C'est la variante validée par la reproduction de la
# tâche 1 (10 réussites sur 10, TSan muet), pas le correctif proposé en amont.
#
# COUNT_ALLOCS : compteurs propres au thread dans catala_malloc (appels, octets,
# blocs de 16 Kio), lus par microsim_catala_alloc_counters(). Pour les bancs
# d'essai seulement : GMP alloue par catala_malloc (mp_set_memory_functions),
# ses allocations sont donc comptées aussi.

file(READ "${IN}" _src)

function(_replace_once pattern replacement)
  string(FIND "${_src}" "${pattern}" _first)
  if(_first EQUAL -1)
    message(FATAL_ERROR "catala_runtime_patch : motif introuvable : ${pattern}")
  endif()
  string(FIND "${_src}" "${pattern}" _last REVERSE)
  if(NOT _first EQUAL _last)
    message(FATAL_ERROR "catala_runtime_patch : motif présent plusieurs fois : ${pattern}")
  endif()
  string(REPLACE "${pattern}" "${replacement}" _out "${_src}")
  set(_src "${_out}" PARENT_SCOPE)
endfunction()

if(THREAD_SAFE)
  _replace_once("static mpz_t zconst_100;" "static __thread mpz_t zconst_100; /* microsim : propre au thread */")
endif()

if(COUNT_ALLOCS)
  _replace_once("void* catala_malloc (size_t sz)\n{\n"
"/* microsim : compteurs d'allocation (bancs d'essai). */
__thread unsigned long microsim_catala_malloc_calls = 0;
__thread unsigned long microsim_catala_malloc_bytes = 0;
__thread unsigned long microsim_catala_blocks = 0;

void microsim_catala_alloc_counters(unsigned long* calls, unsigned long* bytes, unsigned long* blocks)
{
  *calls = microsim_catala_malloc_calls;
  *bytes = microsim_catala_malloc_bytes;
  *blocks = microsim_catala_blocks;
}

void* catala_malloc (size_t sz)
{
  microsim_catala_malloc_calls++;
  microsim_catala_malloc_bytes += sz;
")
  _replace_once("    void* mem = calloc(alloc_size, 1);\n"
"    void* mem = calloc(alloc_size, 1);
    microsim_catala_blocks++;
")
endif()

file(WRITE "${OUT}.tmp" "${_src}")
# Ne réécrit pas le fichier s'il est inchangé : pas de recompilation inutile.
file(COPY_FILE "${OUT}.tmp" "${OUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUT}.tmp")
