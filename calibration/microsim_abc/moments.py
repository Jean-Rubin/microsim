"""Cibles de calage et calcul des moments sur les sorties de `microsim run`.

Le moteur lit ces cibles (src/calibration/moments.cpp) mais ne calcule aucun moment d'usage `calage_abc` :
la définition ci-dessous est donc la seule du dépôt. Elle suit docs/sources-J5.md, § 7, ligne par ligne.
Seules les lignes `calage_abc` du fichier du dépôt peuvent entrer dans une calibration.
"""

from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path

import numpy as np
import pyarrow.compute as pc
import pyarrow.parquet as pq

RACINE = Path(__file__).resolve().parents[2]
CIBLES = RACINE / "params" / "cibles" / "moments.csv"
USAGE = "calage_abc"


class CibleInterdite(ValueError):
    """Une configuration demande un moment qui n'est pas d'usage `calage_abc`."""


@dataclass(frozen=True)
class Cellule:
    nom: str
    annee: int
    sexe: str  # femme | homme | ensemble
    age_min: int
    age_max: int

    @property
    def groupe(self) -> tuple[str, str, int, int]:
        return (self.nom, self.sexe, self.age_min, self.age_max)


@dataclass(frozen=True)
class Cible:
    cellule: Cellule
    valeur: float  # part (et non cent-millièmes)
    tolerance: float


def _lignes(fichier: Path):
    for numero, ligne in enumerate(fichier.read_text(encoding="utf-8").splitlines(), 1):
        if ligne and not ligne.startswith("#"):
            champs = ligne.split(";")
            if len(champs) != 10:
                raise ValueError(f"{fichier}, ligne {numero} : 10 colonnes attendues")
            yield champs


def charger_cibles(selection: list[dict], fichier: Path = CIBLES) -> list[Cible]:
    """Cibles demandées par `[[moments]]` : `nom`, et au besoin `sexes`, `annees`, `ages` ([[min, max], …]).

    Sans filtre, toutes les lignes `calage_abc` de ce nom. Un filtre qui vise une ligne d'un autre usage, ou
    un nom sans aucune ligne `calage_abc`, lève CibleInterdite : une ligne de validation n'entre jamais, même
    demandée explicitement, et n'est pas non plus écartée en silence.
    """
    table: dict[Cellule, tuple[str, str, float, float]] = {}
    for usage, nom, annee, sexe, amin, amax, unite, valeur, tolerance, _ in _lignes(fichier):
        table[Cellule(nom, int(annee), sexe, int(amin), int(amax))] = (usage, unite, float(valeur), float(tolerance))

    retenues: dict[Cellule, Cible] = {}
    for demande in selection:
        inconnues = set(demande) - {"nom", "sexes", "annees", "ages"}
        if "nom" not in demande or inconnues:
            raise ValueError(f"[[moments]] : clé nom obligatoire, clés inconnues : {sorted(inconnues)}")
        nom = demande["nom"]
        ages = [tuple(a) for a in demande["ages"]] if "ages" in demande else None
        candidates = [c for c in table if c.nom == nom]
        if not candidates:
            raise ValueError(f"moment inconnu : {nom}")
        if not any(table[c][0] == USAGE for c in candidates):
            usages = sorted({table[c][0] for c in candidates})
            raise CibleInterdite(f"{nom} est d'usage {', '.join(usages)} : seules les cibles {USAGE} se calibrent")
        filtres = (
            ("sexes", demande.get("sexes"), lambda c: c.sexe),
            ("annees", demande.get("annees"), lambda c: c.annee),
            ("ages", ages, lambda c: (c.age_min, c.age_max)),
        )
        for cle, voulu, lire in filtres:
            for v in voulu if voulu is not None else ():
                memes = [c for c in candidates if lire(c) == v]
                if not memes:
                    raise ValueError(f"{nom} : aucune cible pour {cle} = {v}")
                if not any(table[c][0] == USAGE for c in memes):
                    usages = sorted({table[c][0] for c in memes})
                    raise CibleInterdite(f"{nom}, {cle} = {v} : usage {', '.join(usages)}, interdit au calage")
        choisies = [c for c in candidates if all(v is None or lire(c) in v for _, v, lire in filtres)]
        permises = [c for c in choisies if table[c][0] == USAGE]
        if not permises or ("annees" in demande and len(permises) < len(choisies)):
            raise CibleInterdite(f"{nom} : ces filtres réunis visent des lignes qui ne sont pas d'usage {USAGE}")
        for c in permises:
            if c in retenues:
                raise ValueError(f"cellule demandée deux fois : {c}")
            if nom not in CALCULS:
                raise ValueError(f"{nom} : pas de calcul de ce moment dans la chaîne")
            _, unite, valeur, tolerance = table[c]
            if unite != "part":
                raise ValueError(f"{nom} : unité {unite} non prise en charge")
            retenues[c] = Cible(c, valeur / 1e5, tolerance / 1e5)
    if not retenues:
        raise ValueError("aucun moment demandé")
    return list(retenues.values())


@dataclass(frozen=True)
class Groupes:
    """Règle de décision du protocole : on compare des moyennes sur les années, par (moment, sexe, âges)."""

    cles: list[tuple[str, str, int, int]]
    matrice: np.ndarray  # groupes × cellules, chaque ligne de somme 1
    cibles: np.ndarray
    tolerances: np.ndarray

    def noms(self) -> list[str]:
        return [f"{n}:{s}" + ("" if (a, b) == (0, 120) else f":{a}-{b}") for n, s, a, b in self.cles]


def grouper(cibles: list[Cible]) -> Groupes:
    cles = list(dict.fromkeys(c.cellule.groupe for c in cibles))
    m = np.array([[float(c.cellule.groupe == k) for c in cibles] for k in cles])
    m /= m.sum(axis=1, keepdims=True)
    return Groupes(cles, m, m @ [c.valeur for c in cibles], m @ [c.tolerance for c in cibles])


# --- Calcul sur les sorties -----------------------------------------------------------------------------------

_SEXES = {"femme": "female", "homme": "male"}
_EMPLOIS = ("employment_private", "employment_fp_sedentaire", "employment_fp_active")


def _colonne(table, nom: str) -> np.ndarray:
    c = table[nom]
    return (c.cast("string") if str(c.type).startswith("dictionary") else c).to_numpy()


def _annee(table, nom: str) -> np.ndarray:
    """Année d'une colonne de dates ; 0 pour une date absente."""
    return pc.fill_null(pc.year(table[nom]), 0).to_numpy()


class Sorties:
    """Colonnes utiles d'un dossier d'exécution (docs/scenarios.md, « Dossier d'exécution »)."""

    PANEL = ("persons", "pensions")

    def __init__(self, dossier: Path):
        def lire(chemin, colonnes):
            return pq.read_table(dossier / chemin, columns=colonnes, use_threads=False)

        a = lire("aggregates.parquet", ["year", "sex", "generation", "alive_end", "retraites"])
        self.agregats = {c: _colonne(a, c) for c in a.column_names}
        s = lire("states.parquet", ["year", "sex", "generation", "state", "persons"])
        self.etats = {c: _colonne(s, c) for c in s.column_names}
        pe = lire("panel/persons/rep-0000.parquet", ["id", "depart_anticipe", "date_depart", "inaptitude"])
        po = lire("panel/pensions/rep-0000.parquet",
                  ["person_id", "regime", "kind", "start", "base_amount", "base_amount_taux_plein", "surcote_amount"])
        rg = po.filter(pc.and_(pc.equal(po["regime"].cast("string"), "rg"),
                               pc.equal(po["kind"].cast("string"), "droit_propre")))
        self.rg = {c: _colonne(rg, c) for c in ("base_amount", "base_amount_taux_plein", "surcote_amount")}
        self.rg["annee"] = _annee(rg, "start")
        # Les identifiants sont des indices stables : la ligne i de persons est la personne i.
        ids = pe["id"].to_numpy()
        if not np.array_equal(ids, np.arange(len(ids))):
            raise ValueError("panel/persons : identifiants non consécutifs")
        titulaire = rg["person_id"].to_numpy()
        anticipe = pc.fill_null(pc.equal(pe["depart_anticipe"].cast("string"), "carriere_longue"), False)
        depart = pc.fill_null(pe["date_depart"].cast("int32"), -(2**31)).to_numpy()
        # Départ pour carrière longue dont la pension du régime général s'ouvre ce jour-là.
        self.rg["carriere_longue"] = (anticipe.to_numpy(zero_copy_only=False)[titulaire]
                                      & (depart[titulaire] == rg["start"].cast("int32").to_numpy()))
        # Départ pour inaptitude au travail, que la source compte à part (docs/sources-J5.md, § 7). Un inapte parti
        # pour carrière longue n'en est pas un ; un ex-invalide non plus.
        inapte = pc.equal(pe["inaptitude"].cast("string"), "inapte").to_numpy(zero_copy_only=False)
        self.rg["inapte"] = inapte[titulaire] & ~anticipe.to_numpy(zero_copy_only=False)[titulaire]


def _part(numerateur, denominateur) -> float:
    return float(numerateur) / float(denominateur) if denominateur else float("nan")


def _champ(t: dict, c: Cellule, annee: int) -> np.ndarray:
    age = annee - t["generation"]  # âge atteint dans l'année
    m = (t["year"] == annee) & (age >= c.age_min) & (age <= c.age_max)
    return m if c.sexe == "ensemble" else m & (t["sex"] == _SEXES[c.sexe])


def _taux_retraites(s: Sorties, c: Cellule) -> float:
    m = _champ(s.agregats, c, c.annee)
    return _part(s.agregats["retraites"][m].sum(), s.agregats["alive_end"][m].sum())


def _taux_emploi(s: Sorties, c: Cellule) -> float:
    def au_31_decembre(annee):
        m = _champ(s.etats, c, annee)
        n = s.etats["persons"]
        return _part(n[m & np.isin(s.etats["state"], _EMPLOIS)].sum(), n[m].sum())

    return 0.5 * (au_31_decembre(c.annee) + au_31_decembre(c.annee - 1))


def _flux_rg(critere):
    def calcul(s: Sorties, c: Cellule) -> float:
        if (c.sexe, c.age_min, c.age_max) != ("ensemble", 0, 120):
            raise ValueError(f"{c.nom} : publié pour l'ensemble seulement")
        m = (s.rg["annee"] == c.annee) & ~s.rg["inapte"]
        return _part((critere(s.rg) & m).sum(), m.sum())

    return calcul


CALCULS = {
    "taux_retraites": _taux_retraites,
    "taux_emploi": _taux_emploi,
    "part_carriere_longue_rg": _flux_rg(lambda p: p["carriere_longue"]),
    "part_decote_rg": _flux_rg(lambda p: p["base_amount"] < p["base_amount_taux_plein"]),
    "part_surcote_rg": _flux_rg(lambda p: p["surcote_amount"] > 0),
}


def calculer(dossier: Path, cellules: list[Cellule]) -> list[float]:
    """Valeur de chaque cellule. Lève ValueError si l'une n'est pas définie (aucune personne dans le champ)."""
    s = Sorties(dossier)
    valeurs = [CALCULS[c.nom](s, c) for c in cellules]
    indefinis = [c for c, v in zip(cellules, valeurs) if not np.isfinite(v)]
    if indefinis:
        raise ValueError(f"moment sans effectif : {indefinis[0]} ({len(indefinis)} au total)")
    return valeurs
