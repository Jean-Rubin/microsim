#!/usr/bin/env bash
# Tous les tests de la chaîne ABC, un processus par fichier (moins d'une minute).
set -uo pipefail
cd "$(dirname "$0")/tests"
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 PYTHONPATH=..
pids=()
for f in test_*.py; do
    ../.venv/bin/python -W error::ResourceWarning -m unittest "${f%.py}" & pids+=($!)
done
echec=0
for p in "${pids[@]}"; do wait "$p" || echec=1; done
exit "$echec"
