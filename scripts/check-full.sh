#!/usr/bin/env bash
# Vérification complète : les trois presets, tous les tests.
# À lancer avant de clore une tâche du plan, et en CI.
set -euo pipefail

cd "$(dirname "$0")/.."

for preset in dev tsan release; do
  echo "=== preset ${preset} ==="
  cmake --preset "${preset}"
  cmake --build --preset "${preset}"
  ctest --preset "${preset}"
done

# À activer quand la tâche 1 aura mis en place l'outillage Catala :
# (cd legislation && clerk test)

echo "check-full : tout est vert."
