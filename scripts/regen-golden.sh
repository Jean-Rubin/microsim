#!/usr/bin/env bash
# Réécrit les sorties de référence de la non-régression (tests/golden/).
#
# À ne lancer que si la tâche en cours change volontairement les sorties : relire
# l'écart, puis l'expliquer dans le message de commit (.claude/rules/tests.md).
# Un écart que la tâche ne prévoyait pas est un défaut à chercher.
set -euo pipefail

cd "$(dirname "$0")/.."

cmake --preset release
cmake --build --preset release --target microsim_golden
./build/release/tests/microsim_golden

echo "=== écart avec la dernière référence committée ==="
git --no-pager diff --stat -- tests/golden
git status --short -- tests/golden
