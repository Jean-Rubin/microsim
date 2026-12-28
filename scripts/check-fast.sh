#!/usr/bin/env bash
# Vérification rapide, lancée par le hook Stop de Claude Code.
# Code de sortie 2 = bloquer l'arrêt et renvoyer la sortie (stderr) à Claude.
#
# Lance les tests [fast] sans [long] (.claude/rules/tests.md) et les bancs réduits
# (bench.*). Les [fast][long] restent dans « ctest --preset dev -L fast »,
# scripts/check-full.sh et la CI.
set -uo pipefail

cd "$(dirname "$0")/.." || exit 2

# RAM limitée : 4 compilations à la fois, un test à la fois, sauf demande contraire.
export CMAKE_BUILD_PARALLEL_LEVEL="${CMAKE_BUILD_PARALLEL_LEVEL:-4}"
export CTEST_PARALLEL_LEVEL="${CTEST_PARALLEL_LEVEL:-1}"

if [ ! -f build/dev/build.ninja ]; then
  if ! out=$(cmake --preset dev 2>&1); then
    printf '%s\n' "$out" | tail -n 40 >&2
    echo "check-fast : échec de la configuration CMake (preset dev)." >&2
    exit 2
  fi
fi

if ! out=$(cmake --build --preset dev 2>&1); then
  printf '%s\n' "$out" | tail -n 60 >&2
  echo "check-fast : échec de compilation." >&2
  exit 2
fi

# Un seul processus pour tous les tests : ctest en ouvre un par test, soit 0,3 s de
# démarrage sous ASan, plus de deux minutes au total. Graine de RapidCheck : même
# valeur que dans tests/CMakeLists.txt. Le rapport de Catch2 va dans un fichier, à
# part de ce que les tests écrivent (rapidcheck, runtime Catala, sanitizers).
report=$(mktemp) || exit 2
trap 'rm -f "$report"' EXIT
if ! out=$(RC_PARAMS="seed=20201 max_success=100 max_size=100" \
    ./build/dev/tests/microsim_tests "[fast]~[long]" --reporter "console::out=$report" 2>&1); then
  printf '%s\n' "$out" | tail -n 80 >&2
  tail -n 80 "$report" >&2
  echo "check-fast : des tests [fast] échouent." >&2
  exit 2
fi

if ! out=$(ctest --preset dev -L fast -R '^bench\.' --no-tests=error 2>&1); then
  printf '%s\n' "$out" | tail -n 80 >&2
  echo "check-fast : des tests [fast] échouent." >&2
  exit 2
fi

exit 0
