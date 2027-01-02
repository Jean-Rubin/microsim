"""python -m microsim_abc {verifier,lancer,reprendre} … : calibration/README.md."""

from __future__ import annotations

import os

# Avant numpy : un seul thread, pour des résultats identiques d'une exécution à l'autre.
for _v in ("OPENBLAS_NUM_THREADS", "OMP_NUM_THREADS", "MKL_NUM_THREADS"):
    os.environ[_v] = "1"

import argparse
import sys
from pathlib import Path

from .calibration import Calibration, RepriseRefusee, preparer
from .config import charger
from .moments import RACINE


def main() -> int:
    p = argparse.ArgumentParser(prog="python -m microsim_abc", description="Calibration ABC de microsim.")
    sous = p.add_subparsers(dest="commande", required=True)
    v = sous.add_parser("verifier", help="lit la configuration et affiche ce qu'elle demande, sans rien lancer")
    v.add_argument("configuration", type=Path)
    la = sous.add_parser("lancer", help="commence une calibration dans un dossier neuf")
    la.add_argument("configuration", type=Path)
    la.add_argument("dossier", type=Path)
    la.add_argument("--binaire", type=Path, default=RACINE / "build" / "release" / "microsim")
    r = sous.add_parser("reprendre", help="continue une calibration interrompue")
    r.add_argument("dossier", type=Path)
    for s in (la, r):
        s.add_argument("--processus", type=int, default=8, help="tirages à la fois (défaut : 8) ; sans effet sur les résultats")
        s.add_argument("--memoire-min", type=int, default=1536, metavar="MO", help="mémoire à laisser libre (défaut : 1536)")
    a = p.parse_args()
    try:
        if a.commande == "verifier":
            c = charger(a.configuration)
            print(f"{c.nom} : {len(c.parametres)} paramètres, {len(c.cibles)} cellules en {len(c.groupes.cles)} moments, "
                  f"{c.abc.tirages_max} tirages au plus de {c.foyers} foyers, jusqu'en {c.derniere_annee}")
            for nom, cible, tol, sd in zip(c.groupes.noms(), c.groupes.cibles, c.groupes.tolerances, c.erreur.ecarts_types):
                print(f"  {nom:36s} cible {cible:.4f}  tolérance {tol:.4f}  erreur de modèle {sd:.4f}")
            return 0
        if a.commande == "lancer":
            preparer(a.configuration, a.dossier, a.binaire)
        bilan = Calibration(a.dossier, a.processus, a.memoire_min, lambda m: print(m, flush=True)).executer()
    except (ValueError, FileExistsError, FileNotFoundError, RepriseRefusee) as e:
        print(f"erreur : {e}", file=sys.stderr)
        return 2
    except RuntimeError as e:
        print(f"échec : {e}", file=sys.stderr)
        return 3
    except KeyboardInterrupt:
        print(f"interrompu ; reprendre : python -m microsim_abc reprendre {a.dossier}", file=sys.stderr)
        return 130
    for nom, d in bilan["parametres"].items():
        q = d["quantiles"]
        print(f"  {nom:28s} médiane {q['0.5']:.4g}  [{q['0.05']:.4g} ; {q['0.95']:.4g}] à 90 %, "
              f"écart type / a priori {d['ecart_type_sur_a_priori']:.2f}")
    print(f"résultats : {a.dossier}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
