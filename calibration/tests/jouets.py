"""Modèles jouets dont la loi a posteriori est connue exactement."""

from __future__ import annotations

import numpy as np

from microsim_abc.smc import ErreurModele, Reglages, abc_sequentiel, alea


class Lineaire:
    """z ~ N(0, I₃), moments = A z + bruit de simulation N(0, τ²) + erreur de modèle de covariance E.

    Loi a posteriori : normale, de précision I + Aᵀ (τ² I + E)⁻¹ A. Le troisième paramètre n'agit sur aucun
    moment : sa loi a posteriori est sa loi a priori.
    """

    A = np.array([[2.0, 0.5, 0.0], [0.5, 1.5, 0.0], [1.0, -1.0, 0.0], [0.3, 0.3, 0.0]])
    TAU = 0.3
    ERREUR = ErreurModele(np.array([0.4, 0.4, 0.3, 0.3]), ["a", "a", "b", "b"], 0.5)

    def covariance(self) -> np.ndarray:
        e = self.ERREUR
        memes = np.array([[float(f == g) for g in e.familles] for f in e.familles])
        commun = e.part_commune * memes * np.outer(e.ecarts_types, e.ecarts_types)
        return commun + np.diag((1 - e.part_commune) * e.ecarts_types**2 + self.TAU**2)

    def exacte(self, observe: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        p = self.A.T @ np.linalg.inv(self.covariance())
        v = np.linalg.inv(np.eye(3) + p @ self.A)
        return v @ p @ observe, v

    def executer(self, graine: int):
        def lot(_, tirages):
            return {i: self.A @ z + self.TAU * alea(graine, 7, i).standard_normal(4) for i, z in tirages}

        return lot


REGLAGES = Reglages(tirages_initiaux=1000, tirages_par_etape=500, tirages_max=3000, retenus=500, acceptation_min=0.02)


def calibrer_lineaire(graine: int, observe: np.ndarray, **options):
    m = Lineaire()
    return abc_sequentiel(3, observe, m.ERREUR, REGLAGES, graine, m.executer(graine), **options)
