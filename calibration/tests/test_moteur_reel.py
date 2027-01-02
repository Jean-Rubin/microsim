"""Avec le vrai binaire : ignoré s'il n'est pas construit (c'est le cas en CI)."""

import tempfile
import unittest
from pathlib import Path

import numpy as np
import pyarrow.parquet as pq

from microsim_abc import moments
from microsim_abc.moments import CALCULS, RACINE, charger_cibles
from microsim_abc.moteur import Moteur, Simulation

BINAIRE = RACINE / "build" / "release" / "microsim"


@unittest.skipUnless(BINAIRE.exists(), "build/release/microsim absent")
class MoteurReel(unittest.TestCase):
    def test_moments_recalcules_sur_le_panel(self):
        # Seconde lecture, indépendante des agrégats : taux de retraités et départs pour carrière longue
        # recomptés personne par personne.
        cellules = [c.cellule for c in charger_cibles([{"nom": n} for n in CALCULS])]
        vus = {}

        def espion(dossier, cs):
            pe = pq.read_table(dossier / "panel/persons/rep-0000.parquet").to_pylist()
            po = pq.read_table(dossier / "panel/pensions/rep-0000.parquet").to_pylist()
            debut = {}
            for p in po:
                if p["kind"] == "droit_propre":
                    debut[p["person_id"]] = min(p["start"], debut.get(p["person_id"], p["start"]))
            for c in cs:
                if c.nom == "taux_retraites":
                    champ = [x["id"] for x in pe if c.annee - x["birth_date"].year == c.age_min
                             and x["sex"] == {"femme": "female", "homme": "male"}[c.sexe]
                             and (x["death_date"] is None or x["death_date"].year > c.annee)
                             and (x["arrivee"] is None or x["arrivee"].year <= c.annee + 1)]
                    vus[c] = sum(i in debut and debut[i].year <= c.annee for i in champ) / len(champ)
                elif c.nom == "part_carriere_longue_rg":
                    flux = [p for p in po if p["regime"] == "rg" and p["kind"] == "droit_propre"
                            and p["start"].year == c.annee
                            and (pe[p["person_id"]]["inaptitude"] != "inapte"
                                 or pe[p["person_id"]]["depart_anticipe"] == "carriere_longue")]
                    longues = [p for p in flux if pe[p["person_id"]]["depart_anticipe"] == "carriere_longue"
                               and pe[p["person_id"]]["date_depart"] == p["start"]]
                    vus[c] = len(longues) / len(flux)
            return moments.calculer(dossier, cs)

        import microsim_abc.moteur as m

        m.calculer, avant = espion, m.calculer
        self.addCleanup(setattr, m, "calculer", avant)
        with tempfile.TemporaryDirectory() as t:
            s = Simulation(RACINE / "scenarios/base-calee.toml", {"departure.module": '"hasard_cale"'}, 7, 2000, 2023,
                           cellules, 120.0)
            compte = Moteur(BINAIRE, Path(t)).simuler(s)
            self.assertEqual(compte.erreur, "")
            self.assertEqual(len(compte.code["git_commit"]), 40)
        lus = dict(zip(cellules, compte.valeurs))
        self.assertEqual(len(vus), 51)
        for c, v in vus.items():
            self.assertAlmostEqual(lus[c], v, places=12, msg=c)
        self.assertTrue(all(0 <= v <= 1 for v in lus.values()))
        self.assertGreater(np.ptp(list(lus.values())), 0.5)


if __name__ == "__main__":
    unittest.main()
