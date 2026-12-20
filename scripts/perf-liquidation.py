#!/usr/bin/env python3
"""Ventile le temps de la liquidation entre ses sous-champs d'application (tâche 12).

Lit sur l'entrée standard la sortie de `perf script -F ip,sym` d'un banc de
liquidation (piles par pointeurs de cadre, preset profile). Parmi les
échantillons dont la pile contient detail::liquidation_row (un appel de
liquidation complet, adaptateur compris), compte ceux qui passent par chaque
sous-champ appelé par LiquidationRg : SamRg (salaire annuel moyen), DecoteRg,
et la fonction des trimestres civils de la surcote.

Usage : perf script -i liq.data -F ip,sym | scripts/perf-liquidation.py
"""
import sys

PARTS = {
    "SamRg (salaire annuel moyen)": "RgLiquidation__sam_rg",
    "surcote (trimestres civils)": "RgLiquidation__trimestres_civils_apres_ouverture",
    "DecoteRg": "RgLiquidation__decote_rg",
    # liquidation_entree peut être absorbée dans liquidation_row à la compilation :
    # la carrière, l'essentiel de son coût, est convertie par carriere_entree.
    "entrées : carrière (adaptateur)": "detail::carriere_entree(",
    "sorties (adaptateur)": "detail::liquidation_sortie(",
}

total = 0
row = 0
counts = dict.fromkeys(PARTS, 0)
for sample in sys.stdin.read().split("\n\n"):
    frames = [l.strip().split(None, 1)[1] for l in sample.strip().splitlines() if len(l.split()) >= 2]
    if not frames:
        continue
    total += 1
    if not any("detail::liquidation_row(" in f for f in frames):
        continue
    row += 1
    for name, sym in PARTS.items():
        if any(f.startswith(sym) or sym in f for f in frames):
            counts[name] += 1

print(f"échantillons : {total} ; dans liquidation_row : {row}")
for name, n in counts.items():
    print(f"  {name:32s} {n:7d}  {100 * n / max(row, 1):5.1f} % de la liquidation")
