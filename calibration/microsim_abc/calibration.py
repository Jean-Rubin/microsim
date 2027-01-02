"""Une calibration dans un dossier : copie du binaire, empreintes, journal des tirages, résultats.

  configuration.toml   copie de la description
  microsim             copie du binaire : recompiler pendant le calcul n'y change rien
  empreintes.json      ce qui a servi ; une reprise avec autre chose est refusée
  tirages.jsonl        une ligne par tirage terminé, réussi ou non, écrite et synchronisée une à une
  resultats.json       lois a posteriori, diagnostics ; écrit en dernier
  posterieur.csv       tirages a posteriori pondérés
"""

from __future__ import annotations

import fcntl
import json
import os
import shutil
import sys
import time
from pathlib import Path

import numpy as np

from . import moments
from .config import Configuration, charger
from .moteur import Compte, Moteur, Simulation, lancer_lot, sha256
from .smc import Resultat, abc_sequentiel, alea, quantiles_ponderes

NIVEAUX = (0.025, 0.05, 0.1, 0.25, 0.5, 0.75, 0.9, 0.95, 0.975)
_OBSERVATION = 2  # usage d'aléa : erreur de modèle de l'observation simulée


class RepriseRefusee(RuntimeError):
    pass


def ecrire(fichier: Path, texte: str) -> None:
    """Écriture atomique : le fichier est l'ancien ou le nouveau, jamais une moitié."""
    provisoire = fichier.with_name(fichier.name + ".tmp")
    with open(provisoire, "w", encoding="utf-8") as f:
        f.write(texte)
        f.flush()
        os.fsync(f.fileno())
    os.replace(provisoire, fichier)


def _json(objet) -> str:
    return json.dumps(objet, ensure_ascii=False, indent=1, sort_keys=True) + "\n"


def _empreintes(c: Configuration, binaire: Path) -> dict:
    import pyarrow

    paquet = Path(__file__).parent
    return {
        "configuration_sha256": c.sha256,
        "cibles_sha256": sha256(moments.CIBLES),
        "binaire_sha256": sha256(binaire),
        "chaine_sha256": {f.name: sha256(f) for f in sorted(paquet.glob("*.py"))},
        "versions": {"python": sys.version.split()[0], "numpy": np.__version__, "pyarrow": pyarrow.__version__},
    }


class Journal:
    """tirages.jsonl. La ligne -1 est l'observation simulée, s'il y en a une."""

    def __init__(self, fichier: Path):
        self.tirages: dict[int, dict] = {}
        contenu = fichier.read_bytes() if fichier.exists() else b""
        complet = contenu[: contenu.rfind(b"\n") + 1]  # une ligne coupée par l'interruption est à refaire
        for ligne in complet.splitlines():
            t = json.loads(ligne)
            self.tirages[t["rang"]] = t
        if complet != contenu:
            ecrire(fichier, complet.decode("utf-8"))
        self._sortie = open(fichier, "a", encoding="utf-8")

    def ajouter(self, t: dict) -> None:
        self._sortie.write(json.dumps(t, ensure_ascii=False) + "\n")
        self._sortie.flush()
        os.fsync(self._sortie.fileno())
        self.tirages[t["rang"]] = t

    def fermer(self) -> None:
        self._sortie.close()


class Calibration:
    def __init__(self, dossier: Path, processus: int, memoire_min_mo: int = 1536, dire=print):
        self.dossier, self.processus, self.memoire_min_mo, self.dire = dossier, processus, memoire_min_mo, dire
        self.c = charger_copie(dossier)

    def executer(self) -> dict:
        """Lance ou reprend. Rend le contenu de resultats.json."""
        with open(self.dossier / "verrou", "w") as verrou:
            try:
                fcntl.flock(verrou, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                raise RepriseRefusee(f"{self.dossier} : un autre calcul y est en cours") from None
            attendu = json.loads((self.dossier / "empreintes.json").read_text(encoding="utf-8"))
            actuel = _empreintes(self.c, self.dossier / "microsim")
            differents = [k for k in actuel if actuel[k] != attendu.get(k)]
            if differents:
                raise RepriseRefusee(f"{self.dossier} : {', '.join(differents)} a changé depuis le début du calcul")
            travail = self.dossier / "travail"
            shutil.rmtree(travail, ignore_errors=True)  # restes d'un calcul interrompu
            travail.mkdir()
            self.journal = Journal(self.dossier / "tirages.jsonl")
            self.moteur = Moteur(self.dossier / "microsim", travail)
            try:
                return self._calculer()
            finally:
                self.journal.fermer()
                shutil.rmtree(travail, ignore_errors=True)

    def _simulation(self, valeurs: dict[str, float], graine: int) -> Simulation:
        c = self.c
        return Simulation(c.scenario, c.reglages(valeurs), graine, c.foyers, c.derniere_annee,
                          [x.cellule for x in c.cibles], c.delai_max_s)

    def _noter(self, rang: int, valeurs: dict[str, float], graine: int, compte: Compte) -> None:
        if compte.valeurs is not None:
            origine = {"code": compte.code, "entrees_sha256": compte.entrees}
            fichier = self.dossier / "origine.json"
            if not fichier.exists():
                ecrire(fichier, _json(origine))
            elif json.loads(fichier.read_text(encoding="utf-8")) != origine:
                raise RepriseRefusee("un scénario ou un fichier d'entrée a changé pendant le calcul")
        self.journal.ajouter({
            "rang": rang, "statut": "echec" if compte.valeurs is None else "ok", "graine_modele": graine,
            "parametres": valeurs, "moments": compte.valeurs, "erreur": compte.erreur,
            "duree_s": round(compte.duree_s, 3)})

    def _lot(self, demandes: list[tuple[int, dict[str, float], int]]) -> dict[int, np.ndarray | None]:
        """Complète le journal, puis rend les moments par groupe de chaque rang demandé."""
        a_faire = []
        for rang, valeurs, graine in demandes:
            deja = self.journal.tirages.get(rang)
            if deja is None:
                a_faire.append((rang, valeurs, graine))
            elif deja["parametres"] != valeurs or deja["graine_modele"] != graine:
                raise RepriseRefusee(f"tirage {rang} : le journal porte d'autres paramètres que ceux recalculés")
        par_rang = {rang: (valeurs, graine) for rang, valeurs, graine in a_faire}
        lot = [(rang, self._simulation(valeurs, graine)) for rang, valeurs, graine in a_faire]
        for rang, compte in lancer_lot(self.moteur, lot, self.processus, self.memoire_min_mo):
            self._noter(rang, *par_rang[rang], compte)
        m = self.c.groupes.matrice
        lus = {rang: self.journal.tirages[rang]["moments"] for rang, _, _ in demandes}
        return {rang: None if v is None else m @ np.array(v) for rang, v in lus.items()}

    def _observe(self) -> np.ndarray:
        c, o = self.c, self.c.simulee
        if o is None:
            return c.groupes.cibles
        obtenu = self._lot([(-1, o.valeurs, o.graine_modele)])[-1]
        if obtenu is None:
            raise RuntimeError(f"observation simulée en échec : {self.journal.tirages[-1]['erreur']}")
        return obtenu + c.erreur.tirer(alea(o.graine_erreur, _OBSERVATION, 0))

    def _calculer(self) -> dict:
        c = self.c
        observe = self._observe()

        def executer(numero, lot):
            debut = time.monotonic()
            r = self._lot([(i, c.valeurs(z), (c.graine_modele + i) % 2**32) for i, z in lot])
            self.dire(f"étape {numero} : {len(lot)} tirages, {time.monotonic() - debut:.0f} s")
            return r

        def suivre(e):
            self.dire(f"  seuil {e['seuil']:.3g}, acceptation {e['acceptation']:.0%}, "
                      f"taille efficace {e['taille_efficace']:.0f}, échecs {e['echecs']}")

        r = abc_sequentiel(len(c.parametres), observe, c.erreur, c.abc, c.graine, executer, c.echecs_max, suivre)
        bilan = resumer(c, r, observe)
        durees = [t["duree_s"] for t in self.journal.tirages.values()]
        cout = {"duree_mediane_s": float(np.median(durees)), "temps_processus_s": float(np.sum(durees))}
        x = np.column_stack([loi.valeur(r.z[:, k]) for k, loi in enumerate(c.parametres.values())])
        lignes = ["rang;poids;" + ";".join(c.parametres)]
        lignes += [f"{i};{w!r};" + ";".join(repr(float(v)) for v in ligne)
                   for i, w, ligne in zip(r.rangs.tolist(), r.poids.tolist(), x)]
        ecrire(self.dossier / "posterieur.csv", "\n".join(lignes) + "\n")
        ecrire(self.dossier / "cout.json", _json(cout))
        origine = json.loads((self.dossier / "origine.json").read_text(encoding="utf-8"))
        bilan["empreintes"] = {**json.loads((self.dossier / "empreintes.json").read_text(encoding="utf-8")), **origine}
        ecrire(self.dossier / "resultats.json", _json(bilan))
        return bilan


def resumer(c: Configuration, r: Resultat, observe: np.ndarray) -> dict:
    parametres = {}
    for k, (nom, loi) in enumerate(c.parametres.items()):
        x = loi.valeur(r.z[:, k])
        q = quantiles_ponderes(x, r.poids, NIVEAUX)
        moyenne_z = float(r.poids @ r.z[:, k])
        ecart_z = float(np.sqrt(r.poids @ (r.z[:, k] - moyenne_z) ** 2))
        parametres[nom] = {
            "quantiles": dict(zip(map(str, NIVEAUX), q.tolist())),
            # 1 : les moments n'ont rien appris ; 0,1 : incertitude a priori divisée par dix (échelle normale).
            "ecart_type_sur_a_priori": ecart_z,
        }
        if c.simulee:
            vrai = c.simulee.valeurs[nom]
            parametres[nom] |= {"vrai": vrai, "rang_du_vrai": float(r.poids @ (x <= vrai))}
    predits = {}
    for g, nom in enumerate(c.groupes.noms()):
        q = quantiles_ponderes(r.moments[:, g], r.poids, (0.05, 0.5, 0.95))
        predits[nom] = {"observe": float(observe[g]), "tolerance": float(c.groupes.tolerances[g]),
                        "erreur_modele": float(c.erreur.ecarts_types[g]), "q05": float(q[0]), "mediane": float(q[1]),
                        "q95": float(q[2]), "dans_la_bande": bool(q[0] <= observe[g] <= q[2])}
    return {"nom": c.nom, "parametres": parametres, "moments_des_retenus": predits, "etapes": r.etapes,
            "tirages": r.tirages, "echecs": r.echecs, "seuil": r.seuil, "taille_efficace": r.taille_efficace,
            "inflation_des_residus": r.inflation}


def charger_copie(dossier: Path) -> Configuration:
    """La copie garde des chemins relatifs : ils partent du dossier d'origine, noté à côté."""
    from .config import lire

    origine = Path((dossier / "origine_configuration.txt").read_text(encoding="utf-8").strip())
    return lire((dossier / "configuration.toml").read_text(encoding="utf-8"), origine)


def preparer(configuration: Path, dossier: Path, binaire: Path) -> None:
    """Crée le dossier d'une calibration ; refuse d'en écraser une."""
    c = charger(configuration)
    dossier.mkdir(parents=True)
    shutil.copy2(configuration, dossier / "configuration.toml")
    ecrire(dossier / "origine_configuration.txt", str(configuration.resolve().parent) + "\n")
    shutil.copy2(binaire, dossier / "microsim")
    ecrire(dossier / "empreintes.json", _json(_empreintes(c, dossier / "microsim")))
