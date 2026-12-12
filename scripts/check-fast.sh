#!/usr/bin/env bash
# Vérification rapide, lancée par le hook Stop de Claude Code.
# Code de sortie 2 = bloquer l'arrêt et renvoyer la sortie (stderr) à Claude.
set -uo pipefail

cd "$(dirname "$0")/.." || exit 2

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

if ! out=$(ctest --preset dev -L fast 2>&1); then
  printf '%s\n' "$out" | tail -n 80 >&2
  echo "check-fast : des tests [fast] échouent." >&2
  exit 2
fi

exit 0
