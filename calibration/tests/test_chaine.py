"""La chaîne entière sur un faux moteur : reprise, échecs, empreintes, configuration."""

import json
import os
import signal
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

from microsim_abc.calibration import Calibration, RepriseRefusee, preparer
from microsim_abc.config import lire
from microsim_abc.moments import CibleInterdite

ICI = Path(__file__).resolve().parent
CONFIGURATION = """
nom = "essai"
graine = 3
[modele]
scenario = "scenario.toml"
foyers = {foyers}
[parametres]
risque = {{ loi = "loguniforme", min = 0.02, max = 2.0 }}
[surcouches]
"departure.hasard.risque_taux_plein" = "{{risque}}"
[[moments]]
nom = "part_decote_rg"
[erreur_modele]
ecart_type_en_tolerances = 0.5
part_commune = 0.5
[abc]
tirages_initiaux = 24
tirages_par_etape = 8
tirages_max = 40
retenus = 12
acceptation_min = 0.0
[execution]
echecs_max = {echecs_max}
delai_max_s = {delai}
"""


class AvecFauxMoteur(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.racine = Path(t.name)
        (self.racine / "scenario.toml").write_text("# vide\n")
        self.binaire = self.racine / "faux"
        self.binaire.write_text(f"#!{sys.executable}\n" + (ICI / "faux_moteur.py").read_text(encoding="utf-8"))
        self.binaire.chmod(0o755)

    def preparer(self, nom, foyers=10, echecs_max=0.0, delai=60.0):
        texte = CONFIGURATION.format(foyers=foyers, echecs_max=echecs_max, delai=delai)
        (self.racine / "c.toml").write_text(texte)
        dossier = self.racine / nom
        preparer(self.racine / "c.toml", dossier, self.binaire)
        return dossier

    def executer(self, dossier, processus=4):
        return Calibration(dossier, processus, dire=lambda _: None).executer()


class Reprise(AvecFauxMoteur):
    def test_tue_puis_repris(self):
        continu = self.preparer("continu")
        self.executer(continu, processus=6)

        coupe = self.preparer("coupe")
        journal = coupe / "tirages.jsonl"
        lignes = lambda: journal.read_bytes().count(b"\n") if journal.exists() else 0
        environnement = {**os.environ, "PYTHONPATH": str(ICI.parent)}
        # Deux coupures brutales (SIGKILL), la seconde après l'étape 0 ; processus en nombre différent.
        for processus, au_moins in ((2, 7), (3, 27)):
            p = subprocess.Popen([sys.executable, "-m", "microsim_abc", "reprendre", str(coupe), "--processus",
                                  str(processus)], env=environnement, stdout=subprocess.DEVNULL)
            limite = time.monotonic() + 60
            while lignes() < au_moins and time.monotonic() < limite:
                time.sleep(0.01)
            p.send_signal(signal.SIGKILL)
            p.wait()
            self.assertTrue(au_moins <= lignes() < 40, lignes())
            self.assertFalse((coupe / "resultats.json").exists())
        # Une ligne coupée au milieu de son écriture.
        with open(journal, "ab") as f:
            f.write(b'{"rang": 39, "statut": "ok", "par')
        self.executer(coupe, processus=1)

        for nom in ("resultats.json", "posterieur.csv"):
            self.assertEqual((continu / nom).read_bytes(), (coupe / nom).read_bytes(), nom)
        tirages = [json.loads(x) for x in journal.read_text(encoding="utf-8").splitlines()]
        self.assertEqual(sorted(t["rang"] for t in tirages), list(range(40)))  # aucun refait
        self.assertEqual(len({t["graine_modele"] for t in tirages}), 40)  # une graine par tirage

    def test_reprise_refusee(self):
        dossier = self.preparer("a")
        with open(dossier / "microsim", "a") as f:
            f.write("# autre binaire\n")
        with self.assertRaisesRegex(RepriseRefusee, "binaire"):
            self.executer(dossier)
        dossier = self.preparer("b")
        self.executer(dossier)
        (self.racine / "scenario.toml").write_text("# changé\n")
        (dossier / "tirages.jsonl").write_text("")
        with self.assertRaisesRegex(RepriseRefusee, "scénario"):
            self.executer(dossier)
        with self.assertRaises(FileExistsError):
            self.preparer("b")


class Echecs(AvecFauxMoteur):
    def test_consignes_sans_arreter(self):
        dossier = self.preparer("e", foyers=17, echecs_max=0.2)
        bilan = self.executer(dossier)
        rates = [t for t in map(json.loads, (dossier / "tirages.jsonl").read_text(encoding="utf-8").splitlines())
                 if t["statut"] == "echec"]
        self.assertEqual([t["rang"] for t in sorted(rates, key=lambda t: t["rang"])], [3, 20, 37])
        self.assertIn("code 3 : Simulation : échec voulu", rates[0]["erreur"])
        self.assertEqual((bilan["tirages"], bilan["echecs"]), (40, 3))

    def test_trop_d_echecs(self):
        with self.assertRaisesRegex(RuntimeError, "24 tirages en échec sur 24"):
            self.executer(self.preparer("f", foyers=666, echecs_max=0.2))

    def test_delai(self):
        dossier = self.preparer("g", foyers=99, echecs_max=0.2, delai=0.2)
        with self.assertRaisesRegex(RuntimeError, "en échec"):
            self.executer(dossier, processus=12)
        self.assertIn("délai", (dossier / "tirages.jsonl").read_text(encoding="utf-8"))


class Configurations(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.dossier = Path(t.name)
        (self.dossier / "scenario.toml").write_text("")
        self.texte = CONFIGURATION.format(foyers=10, echecs_max=0.0, delai=1.0)

    def lire(self, avant="", apres=""):
        self.assertIn(avant, self.texte)
        return lire(self.texte.replace(avant, apres), self.dossier)

    def test_validation_refusee(self):
        for moment in ('nom = "part_decote_sre"', 'nom = "part_decote_rg"\nannees = [2024]',
                       'nom = "pension_mediane"\nsexes = ["femme"]'):
            with self.assertRaises(CibleInterdite):
                self.lire('nom = "part_decote_rg"', moment)

    def test_refus(self):
        self.lire()
        for avant, apres in (
            ("graine = 3", "graine = 3\ncibles = 'autre.csv'"),  # les cibles sont celles du dépôt
            ("{risque}", "0.3"),                                     # paramètre décrit, jamais utilisé
            ("{risque}", "{autre}"),
            ('"departure.hasard.risque_taux_plein"', '"run.seed"'),
            ("ecart_type_en_tolerances = 0.5", "ecart_type_en_tolerances = 0.0"),
            ("min = 0.02", "min = 3.0"),
            ("min = 0.02", "min = 0.0"),
            ("retenus = 12", "retenus = 9"),
            ("tirages_max = 40", "tirages_max = 20"),
            ("scenario.toml", "absent.toml"),
        ):
            with self.assertRaises(ValueError, msg=apres):
                self.lire(avant, apres)

    def test_graine_de_l_observation(self):
        o = "[observation]\nvaleurs = {{ risque = 0.3 }}\ngraine_modele = {}\ngraine_erreur = 1\n[execution]"
        self.lire("[execution]", o.format(40))
        with self.assertRaisesRegex(ValueError, "déjà prise"):
            self.lire("[execution]", o.format(39))

    def test_configurations_du_depot(self):
        from microsim_abc.config import charger

        for f in (ICI.parent / "configurations").glob("*.toml"):
            charger(f)


if __name__ == "__main__":
    unittest.main()
