"""ABC séquentiel à étapes de taille fixée, puis ajustement par régression.

Étape 0 : tirages dans la loi a priori. Une régression linéaire de z sur les moments y est estimée une fois
pour toutes : les valeurs prédites sont les statistiques résumées (Fearnhead et Prangle, 2012), une par
paramètre, et la distance est celle de Mahalanobis pour la covariance des résidus. Elle se lit en écarts
types a posteriori approchés.

Étapes suivantes : les `retenus` tirages les plus proches, toutes étapes confondues, forment le mélange de
normales d'où sortent les propositions (Beaumont et al., 2009 ; taille fixée et seuil adaptatif : Lenormand
et al., 2013). Poids d'un tirage : densité a priori / densité du mélange de toutes les étapes (mélange
déterministe, Cornuet et al., 2012). L'étape 0 étant dans le mélange, les poids sont bornés.

Erreur de modèle (Wilkinson, 2013) : chaque moment simulé reçoit un écart tiré de sa loi avant toute
comparaison. La loi a posteriori est alors celle de « cible = modèle + erreur », pas celle d'un modèle exact.

Régression finale : z sur les moments, linéaire locale, noyau d'Epanechnikov (Beaumont et al., 2002).

Reproductibilité : le tirage i ne dépend que de (graine, i) et des étapes terminées, et une étape n'est lue
que complète. Le nombre de processus et l'ordre d'arrivée des résultats ne changent donc rien.
"""

from __future__ import annotations

import math
from collections.abc import Callable
from dataclasses import dataclass, field

import numpy as np

# Flux de la chaîne : usage du tirage, puis son rang.
_PROPOSITION, _ERREUR = 0, 1


def alea(graine: int, usage: int, rang: int) -> np.random.Generator:
    return np.random.Generator(np.random.PCG64DXSM(np.random.SeedSequence(graine, spawn_key=(usage, rang))))


@dataclass(frozen=True)
class Reglages:
    tirages_initiaux: int
    tirages_par_etape: int
    tirages_max: int
    retenus: int
    acceptation_min: float  # arrêt quand la part des nouveaux tirages qui entrent parmi les retenus passe dessous

    def controler(self, parametres: int, moments: int) -> None:
        """Lève ValueError. Cinq retenus par coefficient de la régression : en dessous, elle n'apprend rien."""
        if min(self.tirages_initiaux, self.tirages_par_etape, self.retenus) < 1:
            raise ValueError("[abc] : tailles strictement positives attendues")
        if not self.retenus <= self.tirages_initiaux <= self.tirages_max:
            raise ValueError("[abc] : retenus ≤ tirages_initiaux ≤ tirages_max attendu")
        if self.retenus < 5 * (moments + 1):
            raise ValueError(f"[abc] : au moins {5 * (moments + 1)} retenus pour {moments} moments")
        if not 0 <= self.acceptation_min < 1:
            raise ValueError("[abc] : acceptation_min dans [0, 1[")
        if parametres < 1:
            raise ValueError("aucun paramètre")


@dataclass(frozen=True)
class ErreurModele:
    """Écart du modèle à la réalité, par moment : normale centrée, d'écart type `ecarts_types`. Une part
    `part_commune` de sa variance est partagée par les moments d'une même famille."""

    ecarts_types: np.ndarray
    familles: list[str]
    part_commune: float

    def tirer(self, rng: np.random.Generator) -> np.ndarray:
        noms = list(dict.fromkeys(self.familles))
        commun = rng.standard_normal(len(noms))[[noms.index(f) for f in self.familles]]
        propre = rng.standard_normal(len(self.familles))
        return self.ecarts_types * (math.sqrt(self.part_commune) * commun + math.sqrt(1 - self.part_commune) * propre)


@dataclass
class Etape:
    """Loi de proposition d'une étape : N(0, I) si `centres` est vide, mélange de normales sinon."""

    taille: int
    centres: np.ndarray | None = None
    poids: np.ndarray | None = None
    cholesky: np.ndarray | None = None

    def proposer(self, rng: np.random.Generator, dimension: int) -> np.ndarray:
        if self.centres is None:
            return rng.standard_normal(dimension)
        k = min(int(np.searchsorted(np.cumsum(self.poids), rng.random(), side="right")), len(self.poids) - 1)
        return self.centres[k] + self.cholesky @ rng.standard_normal(dimension)

    def densite(self, z: np.ndarray) -> np.ndarray:
        """À (2π)^(−d/2) près, commun à toutes les étapes."""
        if self.centres is None:
            return np.exp(-0.5 * (z**2).sum(axis=1))
        inverse = np.linalg.inv(self.cholesky)
        u, c = z @ inverse.T, self.centres @ inverse.T
        d2 = (u**2).sum(axis=1)[:, None] + (c**2).sum(axis=1)[None, :] - 2.0 * u @ c.T
        return np.exp(-0.5 * np.maximum(d2, 0.0)) @ self.poids / np.prod(np.diag(self.cholesky))


@dataclass
class Resultat:
    z: np.ndarray            # tirages a posteriori ajustés, échelle normale
    poids: np.ndarray        # somme 1
    z_brut: np.ndarray       # avant régression
    rangs: np.ndarray        # rang du tirage de chaque ligne
    moments: np.ndarray      # moments simulés bruités des retenus
    seuil: float
    taille_efficace: float
    tirages: int
    echecs: int
    inflation: float
    etapes: list[dict] = field(default_factory=list)

    def quantiles(self, x: np.ndarray, niveaux) -> np.ndarray:
        return quantiles_ponderes(x, self.poids, niveaux)


def quantiles_ponderes(x: np.ndarray, poids: np.ndarray, niveaux) -> np.ndarray:
    ordre = np.argsort(x, kind="stable")
    cumul = np.cumsum(poids[ordre]) - 0.5 * poids[ordre]
    return np.interp(niveaux, cumul / poids.sum(), x[ordre])


class _Resume:
    """Statistiques résumées apprises à l'étape 0, et distance à l'observation."""

    def __init__(self, z: np.ndarray, s: np.ndarray, observe: np.ndarray):
        self.centre, self.echelle = s.mean(axis=0), s.std(axis=0)
        self.echelle[self.echelle == 0] = 1.0
        x = self._base(s)
        self.coef, *_ = np.linalg.lstsq(x, z, rcond=None)
        residus = z - x @ self.coef
        covariance = residus.T @ residus / max(len(z) - x.shape[1], 1)
        self.metrique = np.linalg.inv(covariance + 1e-10 * np.eye(z.shape[1]))
        self.observe = self._base(observe[None, :]) @ self.coef

    def _base(self, s: np.ndarray) -> np.ndarray:
        return np.column_stack([np.ones(len(s)), (s - self.centre) / self.echelle])

    def distance(self, s: np.ndarray) -> np.ndarray:
        e = self._base(s) @ self.coef - self.observe
        return np.sqrt(np.einsum("ij,jk,ik->i", e, self.metrique, e))


def _ajuster(z: np.ndarray, s: np.ndarray, poids: np.ndarray, observe: np.ndarray) -> tuple[np.ndarray, float]:
    """z ajusté à l'observation, et facteur appliqué aux résidus.

    Les résidus d'une régression à p régresseurs sous-estiment la dispersion, et la moyenne prédite a sa
    propre erreur : on les dilate de √((1 + h) n/(n − p)), n taille efficace, h levier de l'observation.
    """
    echelle = s.std(axis=0)
    utiles = echelle > 0
    x = np.column_stack([np.ones(len(s)), (s[:, utiles] - observe[utiles]) / echelle[utiles]])
    racine = np.sqrt(poids)[:, None]
    coef, _, rang, _ = np.linalg.lstsq(racine * x, racine * z, rcond=None)
    n = 1.0 / (poids**2).sum()
    levier = float(np.linalg.pinv((racine * x).T @ (racine * x))[0, 0]) / n
    inflation = math.sqrt((1.0 + levier) * n / max(n - rang, 1.0))
    return coef[0] + inflation * (z - x @ coef), inflation


def abc_sequentiel(
    dimension: int,
    observe: np.ndarray,
    erreur: ErreurModele,
    reglages: Reglages,
    graine: int,
    executer: Callable[[int, list[tuple[int, np.ndarray]]], dict[int, np.ndarray | None]],
    echecs_max: float = 0.05,
    suivre: Callable[[dict], None] = lambda etape: None,
) -> Resultat:
    """`executer(étape, [(rang, z), …])` rend les moments simulés par rang, None pour un échec."""
    observe = np.asarray(observe, dtype=float)
    reglages.controler(dimension, len(observe))
    etapes: list[Etape] = []
    journal: list[dict] = []
    z = np.empty((0, dimension))
    s = np.empty((0, len(observe)))
    melange = np.empty(0)  # Σ_t n_t q_t(z_i)
    resume: _Resume | None = None
    rangs = np.empty(0, dtype=int)
    while True:
        numero = len(etapes)
        if numero == 0:
            etape = Etape(reglages.tirages_initiaux)
        else:
            _, garde, poids, _ = _retenir(z, resume.distance(s), melange, reglages.retenus)
            centre = poids @ z[garde]
            covariance = (poids[:, None] * (z[garde] - centre)).T @ (z[garde] - centre)
            cholesky = np.linalg.cholesky(2.0 * covariance + 1e-12 * np.eye(dimension))
            etape = Etape(min(reglages.tirages_par_etape, reglages.tirages_max - sum(e.taille for e in etapes)),
                          z[garde], poids, cholesky)
        premier = sum(e.taille for e in etapes)
        lot = [(i, etape.proposer(alea(graine, _PROPOSITION, i), dimension))
               for i in range(premier, premier + etape.taille)]
        obtenus = executer(numero, lot)
        reussis = [(i, zi) for i, zi in lot if obtenus[i] is not None]
        etapes.append(etape)
        total = premier + etape.taille
        nb_echecs = total - len(z) - len(reussis)
        if nb_echecs > echecs_max * total:
            raise RuntimeError(f"{nb_echecs} tirages en échec sur {total} : au-delà du maximum admis ({echecs_max:.0%})")

        z_neuf = np.array([zi for _, zi in reussis]).reshape(-1, dimension)
        s_neuf = np.array([np.asarray(obtenus[i]) + erreur.tirer(alea(graine, _ERREUR, i)) for i, _ in reussis])
        melange = np.concatenate([melange + etape.taille * etape.densite(z),
                                  sum(e.taille * e.densite(z_neuf) for e in etapes)])
        z, s = np.vstack([z, z_neuf]), np.vstack([s, s_neuf])
        rangs = np.concatenate([rangs, np.array([i for i, _ in reussis], dtype=int)])
        if resume is None:
            resume = _Resume(z, s, observe)
        distances = resume.distance(s)
        seuil, garde, poids, efficace = _retenir(z, distances, melange, reglages.retenus)
        acceptes = float((distances[-len(z_neuf):] <= seuil).mean()) if len(z_neuf) else 0.0
        journal.append({"etape": numero, "tirages": etape.taille, "echecs": etape.taille - len(reussis),
                        "seuil": seuil, "acceptation": acceptes, "taille_efficace": efficace})
        suivre(journal[-1])
        if total >= reglages.tirages_max or (numero > 0 and acceptes < reglages.acceptation_min):
            break

    noyau = poids * np.maximum(1.0 - (distances[garde] / seuil) ** 2, 0.0) if seuil > 0 else poids
    noyau = noyau / noyau.sum()
    utiles = noyau > 0
    garde, noyau = garde[utiles], noyau[utiles]
    z_ajuste, inflation = _ajuster(z[garde], s[garde], noyau, observe)
    return Resultat(z_ajuste, noyau, z[garde], rangs[garde], s[garde], seuil, 1.0 / float((noyau**2).sum()),
                    total, nb_echecs, inflation, journal)


def _retenir(z: np.ndarray, distances: np.ndarray, melange: np.ndarray, nombre: int):
    """Les `nombre` plus proches, toutes étapes confondues : seuil, lignes, poids de somme 1, taille efficace."""
    garde = np.sort(np.argsort(distances, kind="stable")[:nombre])
    poids = np.exp(-0.5 * (z[garde] ** 2).sum(axis=1)) / melange[garde]
    poids = poids / poids.sum()
    return float(distances[garde].max()), garde, poids, 1.0 / float((poids**2).sum())
