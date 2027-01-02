"""Faux `microsim run` : mêmes arguments, mêmes fichiers, un seul moment qui dépend du paramètre.

Part de pensions décotées : logistique(ln(risque_taux_plein)), 400 pensions par an, tirage de la graine.
Graines spéciales (dernier chiffre décimal des milliers) : voir ECHEC et LENT.
"""

import datetime
import hashlib
import json
import math
import random
import sys
import time
from pathlib import Path

import pyarrow as pa
import pyarrow.parquet as pq

arguments = sys.argv[1:]
assert arguments[0] == "run"
sortie = Path(arguments[arguments.index("--out") + 1])
cles = dict(a.split("=", 1) for a, avant in zip(arguments[1:], arguments) if avant == "--set")
graine, derniere = int(cles["run.seed"]), int(cles["run.last_year"])
p = float(cles["departure.hasard.risque_taux_plein"])
foyers = int(cles["run.households"])
if foyers == 666 or (foyers == 17 and graine % 17 == 3):  # échec systématique, ou d'un tirage sur dix-sept
    print("Simulation : échec voulu", file=sys.stderr)
    sys.exit(3)
if foyers == 99:
    time.sleep(60)

alea = random.Random(graine)
part = p / (1 + p)
annees = range(2020, derniere + 1)
dossier = sortie / "essai-0123"
(dossier / "panel" / "persons").mkdir(parents=True)
(dossier / "panel" / "pensions").mkdir(parents=True)
n = 400 * len(annees)
decote = [alea.random() < part for _ in range(n)]
debut = [datetime.date(a, 7, 1) for a in annees for _ in range(400)]
texte = pa.dictionary(pa.int8(), pa.string())
ecrire = lambda nom, colonnes: pq.write_table(pa.table(colonnes), dossier / nom)
ecrire("aggregates.parquet", {"year": [2020], "sex": pa.array(["female"]).cast(texte), "generation": [1960],
                              "alive_end": [10], "retraites": [5]})
ecrire("states.parquet", {"year": [2020], "sex": pa.array(["female"]).cast(texte), "generation": [1960],
                          "state": pa.array(["retirement"]).cast(texte), "persons": [10]})
ecrire("panel/persons/rep-0000.parquet", {
    "id": list(range(n)), "depart_anticipe": pa.array([None] * n, pa.string()).cast(texte), "date_depart": debut,
    "inaptitude": pa.array(["aucune"] * n).cast(texte)})
ecrire("panel/pensions/rep-0000.parquet", {
    "person_id": list(range(n)), "regime": pa.array(["rg"] * n).cast(texte),
    "kind": pa.array(["droit_propre"] * n).cast(texte), "start": debut,
    "base_amount": [90 if d else 100 for d in decote], "base_amount_taux_plein": [100] * n, "surcote_amount": [0] * n})
scenario = Path(arguments[1])
(dossier / "manifest.json").write_text(json.dumps({
    "status": "ok", "code": {"git_commit": "0" * 40}, "scenarios": [{
        "seed": graine, "households": foyers, "inputs": [],
        "chain": [{"path": str(scenario), "sha256": hashlib.sha256(scenario.read_bytes()).hexdigest()}]}]}))
