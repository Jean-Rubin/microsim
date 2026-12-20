#!/usr/bin/env python3
"""Extrapolation du coût législatif de ValeurOption (J5) — tâche 12.

  scripts/valeur-option.py <sim.json> [--efficacite E] [--threads N]

Entrées : une simulation chronométrée de microsim_sim_profile (10⁵ personnes,
2020-2070). On en tire :
  - par année t, les personnes vivantes non retraitées par âge a atteint au
    31 décembre t (55 à 70 ans) ;
  - le coût mesuré EN SITUATION d'une liquidation et d'une acquisition projetée
    (module TauxPlein, étape f : temps du backend / lignes, adaptateur compris).

ValeurOption (SPEC.md § 5.3, arbitrage à la Stock-Wise) compare, chaque année,
la valeur d'un départ à chacune des dates candidates futures. Une liquidation
par date candidate ; une acquisition projetée par personne et par année future,
réutilisée entre les candidats. Hypothèses (années 2025 à 2070, âges 55 à 69) :
  - basse : un candidat par an, de max(a + 1, 64) à 67 ans ; projections jusqu'à 67 ans ;
  - centrale : un candidat par an, de a + 1 à 70 ans (70 − a candidats) ;
    projections jusqu'à 70 ans ; salaire futur prolongé, sans tirage ;
  - haute : candidats mensuels jusqu'à 70 ans (12 × (70 − a)), et S = 10
    trajectoires salariales tirées (liquidations et projections × 10).
Le parallélisme divise le coût : 1 avec le verrou du runtime (appels sérialisés) ;
N × efficacité mesurée avec le runtime corrigé et des lots répartis entre threads.
"""

import argparse
import json
import statistics


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("sim")
    ap.add_argument("--efficacite", type=float, default=None, help="efficacité parallèle mesurée à N threads")
    ap.add_argument("--threads", type=int, default=6)
    ap.add_argument("--premiere", type=int, default=2025)
    ap.add_argument("--derniere", type=int, default=2070)
    args = ap.parse_args()

    d = json.load(open(args.sim))
    reps = d["repetitions"]
    f_idx = d["callers"].index("etape_f")
    acq, liq = d["families"].index("acquisition"), d["families"].index("liquidation")
    c_liq = statistics.median(r["legislation_s"][f_idx][liq] / r["legislation_rows"][f_idx][liq] for r in reps)
    c_acq = statistics.median(r["legislation_s"][f_idx][acq] / r["legislation_rows"][f_idx][acq] for r in reps)
    years = [y for y in reps[0]["years"] if args.premiere <= y["year"] <= args.derniere]

    hyp = {
        "basse": (lambda a: max(0, 67 - max(a + 1, 64) + 1), lambda a: max(0, 67 - a), 1),
        "centrale": (lambda a: 70 - a, lambda a: 70 - a, 1),
        "haute": (lambda a: 12 * (70 - a), lambda a: 70 - a, 10),
    }
    print(f"coûts en situation (TauxPlein, médiane sur {len(reps)} répétition(s)) : liquidation "
          f"{1e6 * c_liq:.1f} µs, acquisition projetée {1e6 * c_acq:.2f} µs")
    print(f"années {years[0]['year']}-{years[-1]['year']} ; personnes 55-69 ans non retraitées par an : "
          f"médiane {statistics.median(sum(y['not_retired_by_age_55_70'][:15]) for y in years):.0f}")
    print()
    print("| Hypothèse | liquidations | acquisitions projetées | C_VO à 1 thread (s) | C_VO à "
          f"{args.threads} threads (s) |")
    print("| :- | -: | -: | -: | -: |")
    for name, (cand, proj, s) in hyp.items():
        n_liq = n_acq = 0
        for y in years:
            for k, n in enumerate(y["not_retired_by_age_55_70"][:15]):  # 55 à 69 ans
                a = 55 + k
                n_liq += n * cand(a) * s
                n_acq += n * proj(a) * s
        c1 = n_liq * c_liq + n_acq * c_acq
        cn = f"{c1 / (args.threads * args.efficacite):.1f}" if args.efficacite else "–"
        print(f"| {name} | {n_liq:,} | {n_acq:,} | {c1:.1f} | {cn} |".replace(",", " "))


if __name__ == "__main__":
    main()
