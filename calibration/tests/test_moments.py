"""Cibles admises, et moments calculés à la main sur de petites sorties."""

import tempfile
import unittest
from datetime import date
from pathlib import Path

import pyarrow as pa
import pyarrow.parquet as pq

from microsim_abc.moments import CALCULS, CIBLES, Cellule, CibleInterdite, calculer, charger_cibles, grouper

TEXTE = pa.dictionary(pa.int8(), pa.string())


class Cibles(unittest.TestCase):
    def test_toutes_les_cibles_de_calage(self):
        c = charger_cibles([{"nom": n} for n in CALCULS])
        self.assertEqual(len(c), 75)  # docs/sources-J5.md, § 7
        self.assertEqual({x.cellule.annee for x in c}, {2021, 2022, 2023})
        g = grouper(c)
        self.assertEqual(len(g.cles), 25)
        i = g.noms().index("taux_retraites:femme:60-60")
        self.assertAlmostEqual(g.cibles[i], (0.11590 + 0.10980 + 0.09330) / 3)
        self.assertAlmostEqual(g.tolerances[i], 0.03)

    def test_validation_refusee(self):
        # Le fichier lui-même donne la liste : aucune ligne d'un autre usage n'entre, quelle que soit la demande.
        lignes = [x.split(";") for x in CIBLES.read_text(encoding="utf-8").splitlines() if x and x[0] != "#"]
        autres = [x for x in lignes if x[0] != "calage_abc"]
        self.assertGreater(sum(x[0] == "validation" for x in autres), 100)
        for _, nom, annee, sexe, a, b, *_ in autres:
            with self.assertRaises(CibleInterdite, msg=f"{nom} {annee} {sexe}"):
                charger_cibles([{"nom": nom, "annees": [int(annee)], "sexes": [sexe], "ages": [[int(a), int(b)]]}])

    def test_validation_melee_a_du_calage(self):
        with self.assertRaisesRegex(CibleInterdite, "validation"):
            charger_cibles([{"nom": "taux_retraites", "annees": [2023, 2024]}])

    def test_validation_partielle(self):
        # Année et âges existent au calage, mais pas ensemble : la ligne de validation n'est pas écartée en silence.
        with tempfile.TemporaryDirectory() as t:
            f = Path(t) / "cibles.csv"
            f.write_text("".join(f"{u};taux_emploi;{a};femme;{b};{b + 4};part;1;1;x\n" for u, a, b in (
                ("calage_abc", 2021, 55), ("validation", 2021, 60), ("calage_abc", 2022, 60))))
            self.assertEqual(len(charger_cibles([{"nom": "taux_emploi"}], f)), 2)
            with self.assertRaises(CibleInterdite):
                charger_cibles([{"nom": "taux_emploi", "annees": [2021]}], f)

    def test_mediane_des_femmes_hors_du_calage(self):
        with self.assertRaises(CibleInterdite):
            charger_cibles([{"nom": "pension_mediane", "sexes": ["femme"]}])

    def test_demandes_fautives(self):
        for demande in ([{"nom": "inconnu"}], [], [{"nom": "taux_emploi", "sexe": "femme"}],
                        [{"nom": "taux_emploi", "ages": [[60, 61]]}], [{"nom": "taux_emploi"}, {"nom": "taux_emploi"}]):
            with self.assertRaises(ValueError, msg=demande):
                charger_cibles(demande)


class Calcul(unittest.TestCase):
    """Génération 1961 : 60 ans en 2021. Chaque valeur attendue se lit dans les tables ci-dessous."""

    def setUp(self):
        self._dossier = tempfile.TemporaryDirectory()
        self.addCleanup(self._dossier.cleanup)
        d = self.dossier = Path(self._dossier.name)
        for t in ("persons", "pensions"):
            (d / "panel" / t).mkdir(parents=True)
        # Deux diplômes par cellule : les effectifs s'additionnent. 1960 a 61 ans, les hommes un autre taux.
        self.ecrire("aggregates.parquet", year=[2021] * 4, sex=self.texte("female", "female", "male", "female"),
                    generation=[1961, 1961, 1961, 1960], alive_end=[30, 10, 50, 7], retraites=[5, 1, 20, 7])
        # Emploi des hommes de 60 à 64 ans : 40 sur 100 fin 2021 ; fin 2020, 30 sur 50 (né en 1960 : 60 ans ; né
        # en 1961 : 59 ans, hors champ). Un retraité qui travaille est déjà dans un état d'emploi.
        self.ecrire("states.parquet", year=[2021, 2021, 2021, 2020, 2020, 2020, 2021],
                    sex=self.texte(*["male"] * 6, "female"), generation=[1961, 1957, 1961, 1960, 1960, 1961, 1961],
                    state=self.texte("employment_private", "employment_fp_active", "retirement", "employment_fp_sedentaire",
                                     "unemployment_compensated", "employment_private", "employment_private"),
                    persons=[25, 15, 60, 30, 20, 1000, 1000])
        self.ecrire("panel/persons/rep-0000.parquet", id=[0, 1, 2, 3, 4, 5],
                    depart_anticipe=self.texte("carriere_longue", "carriere_longue", None, None, None, None),
                    date_depart=[date(2021, 3, 1), date(2020, 3, 1), date(2021, 1, 1), date(2021, 12, 1), None,
                                 date(2021, 6, 1)],
                    inaptitude=self.texte("inapte", "aucune", "aucune", "ex_invalide", "aucune", "inapte"))
        # Pensions du régime général ouvertes en 2021 : 0 (carrière longue), 1 (départ public anticipé en 2020,
        # pension du régime général plus tard : pas une carrière longue), 2 (décote), 3 (surcote).
        # Hors champ : réversion, Agirc-Arrco, 1er janvier 2022, et 5, parti pour inaptitude. L'inapte 0 est parti
        # pour carrière longue et l'ex-invalide 3 compte comme les autres : tous deux restent.
        self.ecrire("panel/pensions/rep-0000.parquet", person_id=[0, 1, 2, 3, 2, 3, 0, 5],
                    regime=self.texte("rg", "rg", "rg", "rg", "rg", "agirc_arrco", "rg", "rg"),
                    kind=self.texte(*["droit_propre"] * 4, "reversion", *["droit_propre"] * 3),
                    start=[date(2021, 3, 1), date(2021, 5, 1), date(2021, 1, 1), date(2021, 12, 1), date(2021, 2, 1),
                           date(2021, 12, 1), date(2022, 1, 1), date(2021, 6, 1)],
                    base_amount=[100, 100, 90, 100, 10, 10, 10, 100],
                    base_amount_taux_plein=[100, 100, 100, 100, 20, 20, 20, 100],
                    surcote_amount=[0, 0, 0, 5, 5, 5, 5, 5])

    @staticmethod
    def texte(*valeurs):
        return pa.array(valeurs, pa.string()).cast(TEXTE)

    def ecrire(self, nom, **colonnes):
        pq.write_table(pa.table(colonnes), self.dossier / nom)

    def test_valeurs(self):
        for cellule, attendu in {
            Cellule("taux_retraites", 2021, "femme", 60, 60): 6 / 40,
            Cellule("taux_retraites", 2021, "ensemble", 60, 61): 33 / 97,
            Cellule("taux_emploi", 2021, "homme", 60, 64): (40 / 100 + 30 / 50) / 2,
            Cellule("part_carriere_longue_rg", 2021, "ensemble", 0, 120): 1 / 4,
            Cellule("part_decote_rg", 2021, "ensemble", 0, 120): 1 / 4,
            Cellule("part_surcote_rg", 2021, "ensemble", 0, 120): 1 / 4,
        }.items():
            self.assertAlmostEqual(calculer(self.dossier, [cellule])[0], attendu, places=12, msg=cellule)

    def test_sans_effectif(self):
        with self.assertRaisesRegex(ValueError, "sans effectif"):
            calculer(self.dossier, [Cellule("part_decote_rg", 2023, "ensemble", 0, 120)])


if __name__ == "__main__":
    unittest.main()
