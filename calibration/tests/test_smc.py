"""L'ABC retrouve des lois a posteriori connues exactement."""

import math
import unittest
from statistics import NormalDist

import numpy as np

from jouets import Lineaire, calibrer_lineaire
from microsim_abc.lois import Loi, repartition
from microsim_abc.smc import ErreurModele, Reglages, abc_sequentiel, alea


def moments_ponderes(r):
    m = r.poids @ r.z
    return m, np.sqrt(r.poids @ (r.z - m) ** 2)


class LoiExacte(unittest.TestCase):
    def test_lineaire_gaussien(self):
        # Critère : biais de la moyenne sous 0,1 écart type a posteriori, écart type juste à 7 % près, pour
        # chacun des trois paramètres. Une bande à 90 % décalée de 0,1 écart type couvre encore 89,8 % ;
        # avec un écart type faux de 7 %, 87,4 à 92,2 %. Douze chaînes : l'erreur type mesurée sur 40 chaînes
        # (0,08 par chaîne pour le biais, 0,04 pour le rapport) laisse 0,023 et 0,012 : les seuils sont à plus de
        # quatre erreurs types.
        m = Lineaire()
        observe = m.A @ np.array([1.5, -1.0, 0.0]) + 0.3
        moyenne, v = m.exacte(observe)
        ecart = np.sqrt(np.diag(v))
        lus = [moments_ponderes(calibrer_lineaire(g, observe)) for g in range(12)]
        biais = (np.mean([a for a, _ in lus], axis=0) - moyenne) / ecart
        rapport = np.mean([b for _, b in lus], axis=0) / ecart
        self.assertLess(np.abs(biais).max(), 0.1, biais)
        self.assertLess(np.abs(rapport - 1).max(), 0.07, rapport)
        # Le troisième paramètre n'agit sur rien : il garde sa loi a priori.
        self.assertAlmostEqual(ecart[2], 1.0, places=12)

    def test_loi_bornee(self):
        # x uniforme sur [0, 1], observé 0,95 avec une erreur d'écart type 0,2 : loi a posteriori normale tronquée,
        # collée à sa borne. Mêmes seuils ; la régression y est non linéaire, et ne doit pas sortir de [0, 1].
        s, y = 0.2, 0.95
        a, b = (0 - y) / s, (1 - y) / s
        n = NormalDist()
        masse = n.cdf(b) - n.cdf(a)
        k = (n.pdf(a) - n.pdf(b)) / masse
        exacte, ecart = y + s * k, s * math.sqrt(1 + (a * n.pdf(a) - b * n.pdf(b)) / masse - k**2)
        loi = Loi("uniforme", 0.0, 1.0)
        lues = []
        for g in range(12):
            r = abc_sequentiel(1, np.array([y]), ErreurModele(np.array([s]), ["a"], 0.0),
                               Reglages(1000, 500, 3000, 400, 0.02), g,
                               lambda _, lot: {i: loi.valeur(z) for i, z in lot})
            x = loi.valeur(r.z[:, 0])
            self.assertTrue(((x >= 0) & (x <= 1)).all())
            m = r.poids @ x
            lues.append((m, math.sqrt(r.poids @ (x - m) ** 2)))
        m, e = np.mean(lues, axis=0)
        self.assertLess(abs(m - exacte), 0.1 * ecart)
        self.assertLess(abs(e / ecart - 1), 0.07)

    def test_couverture(self):
        # 150 observations tirées du modèle, paramètres tirés de la loi a priori : l'intervalle à 90 % doit
        # contenir le vrai neuf fois sur dix. Binomiale(150, 0,9) : écart type 2,4 points ; seuil à quatre écarts
        # types, 9,8 points, pour trois paramètres. L'étude longue (300 répétitions) est au compte rendu.
        m, dedans = Lineaire(), []
        for g in range(150):
            rng = alea(999, 5, g)
            z = rng.standard_normal(3)
            y = m.A @ z + m.TAU * rng.standard_normal(4) + m.ERREUR.tirer(rng)
            r = abc_sequentiel(3, y, m.ERREUR, Reglages(600, 200, 1000, 200, 0.0), 1000 + g, m.executer(g))
            dedans.append([abs(r.poids @ (r.z[:, k] <= z[k]) - 0.5) <= 0.45 for k in range(3)])
        self.assertLess(np.abs(np.mean(dedans, axis=0) - 0.9).max(), 0.098)

    def test_erreur_de_modele_elargit(self):
        m = Lineaire()
        observe = m.A @ np.array([0.5, 0.5, 0.0])
        nette = ErreurModele(np.full(4, 0.01), ["a"] * 4, 0.0)
        r = abc_sequentiel(3, observe, nette, Reglages(600, 200, 1400, 200, 0.0), 1, m.executer(1))
        large = abc_sequentiel(3, observe, m.ERREUR, Reglages(600, 200, 1400, 200, 0.0), 1, m.executer(1))
        self.assertTrue((moments_ponderes(large)[1][:2] > 1.2 * moments_ponderes(r)[1][:2]).all())


class Deroulement(unittest.TestCase):
    R = Reglages(200, 50, 400, 100, 0.0)

    def calibrer(self, executer, **options):
        m = Lineaire()
        return abc_sequentiel(3, np.ones(4), m.ERREUR, self.R, 5, executer, **options)

    def test_ordre_indifferent(self):
        direct = Lineaire().executer(2)
        r = self.calibrer(direct)
        inverse = self.calibrer(lambda e, lot: dict(reversed(direct(e, lot).items())))
        np.testing.assert_array_equal(r.z, inverse.z)
        np.testing.assert_array_equal(r.poids, inverse.poids)

    def test_echecs(self):
        direct = Lineaire().executer(2)

        def troue(periode):
            return lambda e, lot: {i: None if i % periode == 0 else v for i, v in direct(e, lot).items()}

        r = self.calibrer(troue(40))  # 2,5 %
        self.assertEqual(r.echecs, 10)
        self.assertNotIn(0, r.rangs % 40)
        with self.assertRaisesRegex(RuntimeError, "en échec"):
            self.calibrer(troue(10))

    def test_repartition(self):
        # Φ(−8) : valeur tabulée. statistics.NormalDist y perd deux chiffres, donc ne sert pas de référence.
        for z, attendu in ((-8.0, 6.220960574271785e-16), (-1.0, 0.15865525393145705), (0.0, 0.5), (2.5, 0.9937903346742238)):
            self.assertAlmostEqual(float(repartition(np.array(z))) / attendu, 1.0, places=9)

    def test_densite_du_melange(self):
        # Poids bornés par construction : l'étape 0 reste dans le mélange. Contrôle de la densité, à la main.
        from microsim_abc.smc import Etape

        e = Etape(1, np.array([[1.0], [3.0]]), np.array([0.25, 0.75]), np.array([[2.0]]))
        attendu = 0.25 * math.exp(-0.125) / 2 + 0.75 * math.exp(-1.125) / 2  # z = 0 : écarts de 0,5 et 1,5
        self.assertAlmostEqual(float(e.densite(np.zeros((1, 1)))[0]), attendu, places=12)


if __name__ == "__main__":
    unittest.main()
