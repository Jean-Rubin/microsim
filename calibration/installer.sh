#!/usr/bin/env bash
# Environnement Python de la chaîne ABC, dans calibration/.venv (ignoré par git).
# Ne demande aucun paquet système : là où python3-venv (ensurepip) manque, pip vient de sa roue officielle,
# à version et empreinte épinglées. Les dépendances s'installent avec --require-hashes, roues seulement.
set -euo pipefail
cd "$(dirname "$0")"

PIP_VERSION=26.3.1
PIP_SHA256=5a08f47025d7d2502ca1434017098ba9ad26ab253cbfde8065aa4accc0d22afb
PIP_URL="https://files.pythonhosted.org/packages/81/58/267b69da183283de67d6f1567dca30b7725f556a5a96451a096e426097e4/pip-${PIP_VERSION}-py3-none-any.whl"

python3 -c 'import sys; sys.exit(sys.version_info[:2] != (3, 12))' ||
    { echo "Python 3.12 attendu : les empreintes de requirements.txt visent ses roues." >&2; exit 1; }

[ -x .venv/bin/python ] || python3 -m venv --without-pip .venv
roue=".venv/pip-${PIP_VERSION}-py3-none-any.whl"
[ -f "$roue" ] || curl -fsSL -o "$roue" "$PIP_URL"
echo "${PIP_SHA256}  ${roue}" | sha256sum -c --quiet - || { rm -f "$roue"; exit 1; }
.venv/bin/python "$roue/pip" install --quiet --disable-pip-version-check --only-binary :all: \
    --require-hashes -r requirements.txt
.venv/bin/python -c 'import numpy, pyarrow; print("numpy", numpy.__version__, "; pyarrow", pyarrow.__version__)'
