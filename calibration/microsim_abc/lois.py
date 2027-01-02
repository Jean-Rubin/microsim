"""Lois a priori. Chaque paramètre est l'image x = f(z), croissante, d'une normale centrée réduite.

La chaîne travaille sur z : la loi a priori y est N(0, I) quelles que soient les lois choisies, une
proposition ne sort jamais du support, et l'ajustement par régression non plus.
"""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np


def repartition(z: np.ndarray) -> np.ndarray:
    """Φ(z), exacte à la précision machine."""
    z = np.asarray(z, dtype=float)
    return np.array([0.5 * math.erfc(-v / math.sqrt(2.0)) for v in z.ravel()]).reshape(z.shape)


@dataclass(frozen=True)
class Loi:
    """uniforme(min, max) | loguniforme(min, max) | normale(moyenne, ecart_type)
    | lognormale(mediane, ecart_log)"""

    genre: str
    a: float
    b: float

    def valeur(self, z: np.ndarray) -> np.ndarray:
        z = np.asarray(z, dtype=float)
        if self.genre == "uniforme":
            return self.a + (self.b - self.a) * repartition(z)
        if self.genre == "loguniforme":
            return np.exp(math.log(self.a) + math.log(self.b / self.a) * repartition(z))
        if self.genre == "normale":
            return self.a + self.b * z
        return self.a * np.exp(self.b * z)  # lognormale


CLES = {
    "uniforme": ("min", "max"),
    "loguniforme": ("min", "max"),
    "normale": ("moyenne", "ecart_type"),
    "lognormale": ("mediane", "ecart_log"),
}


def lire_loi(nom: str, table: dict) -> Loi:
    """Lève ValueError, en nommant le paramètre, si la description est incomplète ou incohérente."""
    genre = table.get("loi")
    if genre not in CLES:
        raise ValueError(f"paramètre {nom} : loi inconnue {genre!r}, attendu {', '.join(CLES)}")
    cles = CLES[genre]
    if set(table) != {"loi", *cles}:
        raise ValueError(f"paramètre {nom} : la loi {genre} demande exactement les clés loi, {cles[0]}, {cles[1]}")
    a, b = (table[c] for c in cles)
    if not all(isinstance(v, (int, float)) and not isinstance(v, bool) and math.isfinite(v) for v in (a, b)):
        raise ValueError(f"paramètre {nom} : bornes et moments finis attendus")
    bornee = genre in ("uniforme", "loguniforme")
    if (bornee and not a < b) or (not bornee and not b > 0) or (genre in ("loguniforme", "lognormale") and not a > 0):
        raise ValueError(f"paramètre {nom} : valeurs impossibles pour une loi {genre} ({a}, {b})")
    return Loi(genre, float(a), float(b))
