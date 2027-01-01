"""Lancement de `microsim run`, un processus à 1 thread par tirage."""

from __future__ import annotations

import hashlib
import json
import os
import shutil
import subprocess
import tempfile
import threading
import time
from collections.abc import Iterator
from concurrent.futures import FIRST_COMPLETED, ThreadPoolExecutor, wait
from dataclasses import dataclass, field
from pathlib import Path

from .moments import Cellule, calculer


def sha256(fichier: Path) -> str:
    with open(fichier, "rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


@dataclass(frozen=True)
class Simulation:
    scenario: Path
    reglages: dict[str, str]  # clé du scénario -> valeur TOML
    graine: int
    foyers: int
    derniere_annee: int
    cellules: list[Cellule]
    delai_max_s: float


@dataclass
class Compte:
    """Ce qu'un tirage a donné. `valeurs` absente : échec, expliqué par `erreur`."""

    valeurs: list[float] | None
    duree_s: float
    erreur: str = ""
    code: dict = field(default_factory=dict)     # manifeste : commit et état du dépôt à la compilation
    entrees: str = ""                            # empreinte des scénarios et fichiers lus


class Moteur:
    def __init__(self, binaire: Path, travail: Path):
        self.binaire, self.travail = binaire.resolve(), travail
        self._en_cours: set[subprocess.Popen] = set()
        self._verrou = threading.Lock()
        self._arret = False

    def simuler(self, s: Simulation) -> Compte:
        """Ne lève rien pour un tirage raté. Un processus tué par un signal (mémoire) est relancé une fois."""
        for essai in range(2):
            compte, signal_recu = self._essayer(s)
            if not signal_recu or self._arret:
                break
        return compte

    def _essayer(self, s: Simulation) -> tuple[Compte, bool]:
        dossier = Path(tempfile.mkdtemp(prefix="tirage-", dir=self.travail))
        debut = time.monotonic()
        try:
            reglages = {
                **s.reglages,
                "run.seed": str(s.graine),
                "run.households": str(s.foyers),
                "run.replications": "1",
                "run.last_year": str(s.derniere_annee),
                "legislation.backend": '"native"',
                "output.panel": '["persons", "pensions"]',
                "output.compression": '"none"',
            }
            commande = [str(self.binaire), "run", str(s.scenario), "--threads", "1", "--out", str(dossier / "sortie")]
            for cle, valeur in reglages.items():
                commande += ["--set", f"{cle}={valeur}"]
            with open(dossier / "journal.txt", "w+b") as journal:
                # Session à part : un Ctrl-C arrête la chaîne, sans faire passer les tirages en cours pour des échecs.
                p = subprocess.Popen(commande, stdout=journal, stderr=journal, start_new_session=True,
                                     env={**os.environ, "OMP_NUM_THREADS": "1"})
                with self._verrou:
                    self._en_cours.add(p)
                if self._arret:
                    p.kill()
                depasse = False
                try:
                    p.wait(s.delai_max_s)
                except subprocess.TimeoutExpired:
                    depasse = True
                    p.kill()
                    p.wait()
                finally:
                    with self._verrou:
                        self._en_cours.discard(p)
                duree = time.monotonic() - debut
                if p.returncode != 0:
                    journal.seek(0)
                    texte = journal.read().decode("utf-8", "replace").strip()[-500:]
                    if depasse:
                        return Compte(None, duree, f"délai de {s.delai_max_s} s dépassé"), False
                    return Compte(None, duree, f"code {p.returncode} : {texte}"), p.returncode < 0
            (sortie,) = (dossier / "sortie").iterdir()
            manifeste = json.loads((sortie / "manifest.json").read_text(encoding="utf-8"))
            if manifeste["status"] != "ok":
                raise ValueError(f"manifeste : {manifeste['status']}")
            decrit = manifeste["scenarios"][0]
            if decrit["seed"] != s.graine or decrit["households"] != s.foyers:
                raise ValueError("le manifeste ne porte pas la graine ou la taille demandées")
            lus = sorted((Path(f["path"]).name, f["sha256"]) for f in decrit["chain"] + decrit["inputs"])
            entrees = hashlib.sha256(json.dumps(lus).encode()).hexdigest()
            valeurs = calculer(sortie, s.cellules)
            return Compte(valeurs, duree, "", manifeste["code"], entrees), False
        except (ValueError, KeyError, OSError) as e:  # ArrowInvalid est une ValueError
            return Compte(None, time.monotonic() - debut, f"{type(e).__name__} : {e}"), False
        finally:
            shutil.rmtree(dossier, ignore_errors=True)

    def arreter(self) -> None:
        self._arret = True
        with self._verrou:
            for p in self._en_cours:
                p.kill()


def memoire_libre_mo() -> int:
    with open("/proc/meminfo", encoding="ascii") as f:
        return next(int(ligne.split()[1]) // 1024 for ligne in f if ligne.startswith("MemAvailable"))


def lancer_lot(moteur: Moteur, lot: list[tuple[int, Simulation]], processus: int,
               memoire_min_mo: int = 1536) -> Iterator[tuple[int, Compte]]:
    """Résultats dans l'ordre d'arrivée. Aucun lancement tant que la mémoire libre est sous `memoire_min_mo`
    et qu'un tirage tourne encore."""
    restant = iter(lot)
    with ThreadPoolExecutor(processus) as equipe:
        en_cours = {}
        try:
            epuise = False
            while True:
                while not epuise and len(en_cours) < processus and (not en_cours or memoire_libre_mo() > memoire_min_mo):
                    suivant = next(restant, None)
                    if suivant is None:
                        epuise = True
                    else:
                        en_cours[equipe.submit(moteur.simuler, suivant[1])] = suivant[0]
                if not en_cours:
                    return
                finis, _ = wait(en_cours, return_when=FIRST_COMPLETED)
                for f in finis:
                    yield en_cours.pop(f), f.result()
        except BaseException:
            moteur.arreter()
            raise
