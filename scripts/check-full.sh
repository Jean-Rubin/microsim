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

# Cas types Catala : interpréteur, puis code C comparé à l'interpréteur.
if command -v opam >/dev/null; then eval "$(opam env)"; fi
echo "=== clerk test ==="
(cd legislation && clerk test && clerk test --backend c)

echo "check-full : tout est vert."
