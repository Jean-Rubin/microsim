"""Description déclarative d'une calibration (TOML). Format : calibration/README.md."""

from __future__ import annotations

import hashlib
import json
import re
import tomllib
from dataclasses import dataclass
from pathlib import Path

import numpy as np

from .lois import Loi, lire_loi
from .moments import CIBLES, Cible, Groupes, charger_cibles, grouper
from .smc import ErreurModele, Reglages

PARAMETRES_MAX = 12  # docs/plan-J5.md, tâche 14

# Clés du scénario que la chaîne règle elle-même.
CLES_RESERVEES = ("name", "run.", "output.", "legislation.backend")
_NOM = re.compile(r"[a-z][a-z0-9_]*")
_CHAMP = re.compile(r"\{([^{}]*)\}")


class ConfigurationInvalide(ValueError):
    pass


@dataclass(frozen=True)
class Simulee:
    """Observation simulée par le modèle lui-même, à paramètres connus (contrôle de la chaîne)."""

    valeurs: dict[str, float]
    graine_modele: int
    graine_erreur: int


@dataclass(frozen=True)
class Configuration:
    nom: str
    graine: int
    graine_modele: int
    scenario: Path
    foyers: int
    derniere_annee: int
    surcouches: dict[str, str]
    parametres: dict[str, Loi]
    cibles: list[Cible]
    groupes: Groupes
    erreur: ErreurModele
    abc: Reglages
    echecs_max: float
    delai_max_s: float
    simulee: Simulee | None
    sha256: str

    def valeurs(self, z: np.ndarray) -> dict[str, float]:
        return {n: float(loi.valeur(zi)) for (n, loi), zi in zip(self.parametres.items(), z, strict=True)}

    def reglages(self, valeurs: dict[str, float]) -> dict[str, str]:
        """Clés du scénario et valeurs TOML d'un tirage."""
        textes = {n: repr(float(v)) for n, v in valeurs.items()}
        return {cle: _CHAMP.sub(lambda m: textes[m.group(1)], modele) for cle, modele in self.surcouches.items()}


def _table(t: dict, nom: str, attendues: set[str], facultatives: set[str] = frozenset()) -> dict:
    sous = t.get(nom)
    if not isinstance(sous, dict):
        raise ConfigurationInvalide(f"table [{nom}] obligatoire")
    manquantes, inconnues = attendues - set(sous), set(sous) - attendues - facultatives
    if manquantes or inconnues:
        raise ConfigurationInvalide(f"[{nom}] : clés manquantes {sorted(manquantes)}, inconnues {sorted(inconnues)}")
    return sous


def lire(texte: str, dossier: Path, cibles: Path = CIBLES) -> Configuration:
    """`dossier` : celui du fichier, d'où partent ses chemins relatifs. Lève ValueError."""
    t = tomllib.loads(texte)
    inconnues = set(t) - {"nom", "graine", "graine_modele", "modele", "surcouches", "parametres", "moments",
                          "erreur_modele", "abc", "execution", "observation"}
    if inconnues:
        raise ConfigurationInvalide(f"clés inconnues : {sorted(inconnues)}")
    nom = t.get("nom", "")
    if not re.fullmatch(r"[a-z0-9_-]+", nom):
        raise ConfigurationInvalide("nom : lettres minuscules, chiffres, tirets")
    graines = [t.get("graine"), t.get("graine_modele", 0)]
    if not all(type(g) is int and 0 <= g < 2**32 for g in graines):
        raise ConfigurationInvalide("graine (obligatoire) et graine_modele : entiers de 32 bits")

    modele = _table(t, "modele", {"scenario", "foyers"})
    scenario = (dossier / modele["scenario"]).resolve()
    if not scenario.is_file():
        raise ConfigurationInvalide(f"scénario introuvable : {scenario}")
    if type(modele["foyers"]) is not int or modele["foyers"] < 1:
        raise ConfigurationInvalide("modele.foyers : entier positif")

    parametres = {n: lire_loi(n, loi) for n, loi in _table(t, "parametres", set(), set(t.get("parametres", {}))).items()}
    if not 1 <= len(parametres) <= PARAMETRES_MAX:
        raise ConfigurationInvalide(f"de 1 à {PARAMETRES_MAX} paramètres, {len(parametres)} décrits")
    if mauvais := [n for n in parametres if not _NOM.fullmatch(n)]:
        raise ConfigurationInvalide(f"noms de paramètres invalides : {mauvais}")
    surcouches = t.get("surcouches", {})
    if not all(isinstance(v, str) for v in surcouches.values()):
        raise ConfigurationInvalide('[surcouches] : "clé.du.scenario" = "valeur TOML, {parametre} remplacé"')
    for cle in surcouches:
        if any(cle == r or (r.endswith(".") and cle.startswith(r)) for r in CLES_RESERVEES):
            raise ConfigurationInvalide(f"surcouche {cle} : réglée par la chaîne")
    utilises = {m for v in surcouches.values() for m in _CHAMP.findall(v)}
    if utilises != set(parametres):
        raise ConfigurationInvalide("paramètres décrits et paramètres utilisés par [surcouches] diffèrent : "
                                    f"{sorted(utilises ^ set(parametres))}")

    demandes = t.get("moments")
    if not isinstance(demandes, list) or not demandes:
        raise ConfigurationInvalide("au moins une table [[moments]]")
    liste = charger_cibles(demandes, cibles)
    groupes = grouper(liste)

    e = _table(t, "erreur_modele", {"ecart_type_en_tolerances", "part_commune"})
    if not e["ecart_type_en_tolerances"] > 0 or not 0 <= e["part_commune"] <= 1:
        raise ConfigurationInvalide("[erreur_modele] : écart type strictement positif, part commune dans [0, 1]. "
                                    "Une erreur nulle suppose le modèle exact")
    erreur = ErreurModele(groupes.tolerances * e["ecart_type_en_tolerances"], [c[0] for c in groupes.cles],
                          float(e["part_commune"]))

    abc = Reglages(**_table(t, "abc", set(Reglages.__dataclass_fields__)))
    abc.controler(len(parametres), len(groupes.cles))
    execution = _table(t, "execution", {"echecs_max", "delai_max_s"})
    if not 0 <= execution["echecs_max"] < 1 or not execution["delai_max_s"] > 0:
        raise ConfigurationInvalide("[execution] : echecs_max dans [0, 1[, delai_max_s positif")

    simulee = None
    if "observation" in t:
        o = _table(t, "observation", {"valeurs", "graine_modele", "graine_erreur"})
        if set(o["valeurs"]) != set(parametres):
            raise ConfigurationInvalide("[observation] : une valeur par paramètre")
        simulee = Simulee({n: float(o["valeurs"][n]) for n in parametres}, o["graine_modele"], o["graine_erreur"])
        rang = (simulee.graine_modele - graines[1]) % 2**32
        if rang < abc.tirages_max:
            raise ConfigurationInvalide("[observation] : graine_modele déjà prise par un tirage de la chaîne")

    empreinte = hashlib.sha256(json.dumps(t, sort_keys=True, ensure_ascii=False).encode()).hexdigest()
    return Configuration(nom, graines[0], graines[1], scenario, modele["foyers"],
                         max(c.cellule.annee for c in liste), surcouches, parametres, liste, groupes, erreur, abc,
                         float(execution["echecs_max"]), float(execution["delai_max_s"]), simulee, empreinte)


def charger(fichier: Path) -> Configuration:
    return lire(fichier.read_text(encoding="utf-8"), fichier.resolve().parent)
