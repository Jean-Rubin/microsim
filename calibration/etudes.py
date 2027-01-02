"""Mesures qui préparent une calibration : bruit Monte Carlo, coût, sensibilité, couverture.

  .venv/bin/python etudes.py {cout,bruit,sensibilite,couverture} --aide

Rien ici ne lit une valeur cible : seules les tolérances servent, comme unité.
"""

from __future__ import annotations

import os

for _v in ("OPENBLAS_NUM_THREADS", "OMP_NUM_THREADS", "MKL_NUM_THREADS"):
    os.environ[_v] = "1"

import argparse
import json
import shutil
import sys
import tempfile
import time
from pathlib import Path

import numpy as np

from microsim_abc.calibration import Calibration, ecrire, preparer
from microsim_abc.config import lire
from microsim_abc.moments import CALCULS, RACINE, charger_cibles, grouper
from microsim_abc.moteur import Moteur, Simulation, lancer_lot
from microsim_abc.smc import ErreurModele, alea

BINAIRE = RACINE / "build" / "release" / "microsim"
CIBLES = charger_cibles([{"nom": n} for n in CALCULS])
GROUPES = grouper(CIBLES)
MODULES = {"hasard": "hasard_cale", "valeur": "valeur_option"}
ERREUR_EN_TOLERANCES, PART_COMMUNE = 0.5, 0.5


def simuler(demandes: list[dict], processus: int, tolerer: bool = False) -> tuple[np.ndarray, list[float]]:
    """Moments par groupe de chaque demande : module, foyers, graine, scenario, reglages.

    Un échec arrête tout, sauf avec `tolerer` : sa ligne est alors omise."""
    with tempfile.TemporaryDirectory() as travail:
        moteur = Moteur(BINAIRE, Path(travail))
        lot = [(i, Simulation(RACINE / "scenarios" / d["scenario"],
                              {"departure.module": f'"{MODULES[d["module"]]}"', **d.get("reglages", {})}, d["graine"],
                              d["foyers"], 2023, [c.cellule for c in CIBLES], 600.0))
               for i, d in enumerate(demandes)]
        comptes = dict(lancer_lot(moteur, lot, processus))
    for i, c in comptes.items():
        if c.valeurs is None and not tolerer:
            raise RuntimeError(f"{demandes[i]} : {c.erreur}")
    rangs = [i for i in range(len(demandes)) if comptes[i].valeurs is not None]
    return np.array([GROUPES.matrice @ comptes[i].valeurs for i in rangs]), [comptes[i].duree_s for i in rangs]


def bruit(a) -> None:
    """Écart type Monte Carlo de chaque moment, et sa part dans la variance totale (bruit + erreur de modèle)."""
    demandes = [{"module": a.module, "foyers": a.foyers, "graine": 3_000_000_000 + r, "scenario": a.scenario}
                for r in range(a.repliques)]
    debut = time.monotonic()
    m, durees = simuler(demandes, a.processus, tolerer=True)
    e = m.std(axis=0, ddof=1)
    part = e**2 / (e**2 + (ERREUR_EN_TOLERANCES * GROUPES.tolerances) ** 2)
    print(json.dumps({"module": a.module, "foyers": a.foyers, "scenario": a.scenario, "repliques": a.repliques,
                      "echecs": a.repliques - len(m),
                      "processus": a.processus, "total_s": round(time.monotonic() - debut, 1),
                      "mediane_s": round(float(np.median(durees)), 2),
                      "moments": {n: [round(float(v), 4) for v in t] for n, t in
                                  zip(GROUPES.noms(), np.column_stack([m.mean(axis=0), e, part]))}}))


def cout(a) -> None:
    """Débit selon le nombre de processus simultanés."""
    for p in a.processus_essayes:
        demandes = [{"module": a.module, "foyers": a.foyers, "graine": 3_100_000_000 + r, "scenario": a.scenario}
                    for r in range(a.lots * p)]
        debut = time.monotonic()
        _, durees = simuler(demandes, p, tolerer=True)
        total = time.monotonic() - debut
        print(f"{a.module};{a.scenario};{a.foyers};{p};{np.median(durees):.2f};{len(demandes) / total:.2f}", flush=True)


# Paramètre : (clé, valeur TOML avec {x}, bas, centre, haut). Bas et haut : bornes d'une loi a priori large, ou,
# pour un multiplicateur du marché du travail, de moitié à double. Ce ne sont pas des estimations.
_TAUX = "departure.hasard."
_PREF = "departure.valeur."
SENSIBILITE = {
    "hasard": {
        "risque_decote_1_4": (_TAUX + "risque_decote", "[{x}, 0.01, 0.003]", 0.003, 0.03, 0.3),
        "risque_decote_5_12": (_TAUX + "risque_decote", "[0.03, {x}, 0.003]", 0.001, 0.01, 0.1),
        "risque_decote_13": (_TAUX + "risque_decote", "[0.03, 0.01, {x}]", 0.0003, 0.003, 0.03),
        "risque_taux_plein": (_TAUX + "risque_taux_plein", "{x}", 0.08, 0.35, 1.5),
        "risque_surcote": (_TAUX + "risque_surcote", "{x}", 0.02, 0.08, 0.3),
        "age_65_66": (_TAUX + "age_multiplier", "[1.0, {x}, 1.5]", 0.5, 1.2, 3.0),
        "age_67": (_TAUX + "age_multiplier", "[1.0, 1.2, {x}]", 0.5, 1.5, 4.0),
    },
    "valeur": {
        "preference_hommes": (_PREF + "preference_mediane", "[{x}, 1.8]", 1.1, 1.5, 3.0),
        "preference_femmes": (_PREF + "preference_mediane", "[1.5, {x}]", 1.1, 1.8, 3.0),
        "premier_centile": (_PREF + "preference_premier_centile", "[{x}, {x}]", 0.5, 1.0, 1.4),
        "hausse_preference": (_PREF + "hausse_preference", "{x}", 0.0, 0.01, 0.05),
        "escompte": (_PREF + "escompte", "{x}", 0.03, 0.2, 0.4),
        "aversion": (_PREF + "aversion", "{x}", 0.1, 0.5, 0.9),
        "allocation_chomage": (_PREF + "allocation_chomage", "{x}", 0.4, 0.57, 0.75),
    },
    "emploi": {
        "mobilite_50_59": ("engine.labour.age_multiplier", "[1.3, 1.0, {x}, 0.6]", 0.4, 0.8, 1.6),
        "mobilite_60": ("engine.labour.age_multiplier", "[1.3, 1.0, 0.8, {x}]", 0.3, 0.6, 1.2),
    },
}


def sensibilite(a) -> None:
    """Effet de chaque paramètre, les autres à leur défaut, mêmes graines partout (nombres aléatoires communs)."""
    parametres = {**SENSIBILITE[a.module], **SENSIBILITE["emploi"]}
    base = {"module": a.module, "foyers": a.foyers, "scenario": a.scenario}
    graines = [3_200_000_000 + r for r in range(a.repliques)]
    demandes = [{**base, "graine": g, "reglages": {cle: modele.replace("{x}", repr(x))}}
                for cle, modele, bas, _, haut in parametres.values() for x in (bas, haut) for g in graines]
    m, _ = simuler(demandes, a.processus)
    m = m.reshape(len(parametres), 2, a.repliques, -1)
    ecart = m[:, 1] - m[:, 0]
    effet, erreur = ecart.mean(axis=1), ecart.std(axis=1, ddof=1) / np.sqrt(a.repliques)
    sigma = ERREUR_EN_TOLERANCES * GROUPES.tolerances
    print("effet du passage de bas à haut, en écarts types de l'erreur de modèle ; (.) si moins de 3 erreurs types")
    print("moment;" + ";".join(parametres))
    for g, nom in enumerate(GROUPES.noms()):
        print(nom + ";" + ";".join(f"{effet[k, g] / sigma[g]:.1f}" if abs(effet[k, g]) >= 3 * erreur[k, g] else "."
                                   for k in range(len(parametres))))
    # Information, modèle linéarisé : bas et haut à ±1,645 écart type a priori. Précision a posteriori
    # I + Jᵀ Σ⁻¹ J, Σ : erreur de modèle et bruit Monte Carlo d'un tirage de cette taille.
    familles = [c[0] for c in GROUPES.cles]
    memes = np.array([[float(f == g) for g in familles] for f in familles])
    jac = (effet / 3.29).T
    bruit_mc = (m - m.mean(axis=2, keepdims=True)).reshape(-1, m.shape[-1])
    bruit_mc = bruit_mc.T @ bruit_mc / (2 * len(parametres) * (a.repliques - 1))
    cov = PART_COMMUNE * memes * np.outer(sigma, sigma) + np.diag((1 - PART_COMMUNE) * sigma**2) + np.diag(np.diag(bruit_mc))
    v = np.linalg.inv(np.eye(len(parametres)) + jac.T @ np.linalg.solve(cov, jac))
    e = np.sqrt(np.diag(v))
    print("écart type a posteriori / a priori (linéarisé) : " + ", ".join(f"{n} {s:.2f}" for n, s in zip(parametres, e)))
    r = v / np.outer(e, e)
    noms = list(parametres)
    paires = sorted(((abs(r[i, j]), r[i, j], i, j) for i in range(len(e)) for j in range(i)), reverse=True)[:5]
    print("corrélations les plus fortes : " + ", ".join(f"{noms[j]}~{noms[i]} {c:+.2f}" for _, c, i, j in paires))


def couverture(a) -> None:
    """Calibrations complètes sur des observations simulées, paramètres tirés dans la loi a priori.

    L'étape 0 est la même pour toutes (même graine) : son journal est repris du premier dossier. Chaque
    répétition interrompue se reprend en relançant la même commande.
    """
    texte = a.configuration.read_text(encoding="utf-8").split("[observation]")[0]
    gabarit = lire(texte, a.configuration.resolve().parent)
    initiaux = gabarit.abc.tirages_initiaux
    a.dossier.mkdir(parents=True, exist_ok=True)
    reference = a.dossier / "rep-0000"
    for r in range(a.premiere, a.premiere + a.repetitions):
        dossier = a.dossier / f"rep-{r:04d}"
        if (dossier / "resultats.json").exists():
            continue
        if not dossier.exists():
            vrai = gabarit.valeurs(alea(a.graine, 3, r).standard_normal(len(gabarit.parametres)))
            observation = ("[observation]\nvaleurs = { " + ", ".join(f"{n} = {v!r}" for n, v in vrai.items())
                           + f" }}\ngraine_modele = {4_000_000_000 + r}\ngraine_erreur = {r}\n")
            provisoire = a.configuration.with_name(f".couverture-{os.getpid()}.toml")
            try:
                provisoire.write_text(texte + observation, encoding="utf-8")
                preparer(provisoire, dossier, BINAIRE)
            finally:
                provisoire.unlink(missing_ok=True)
            if r and (reference / "resultats.json").exists():
                lignes = [ligne for ligne in (reference / "tirages.jsonl").read_text(encoding="utf-8").splitlines(True)
                          if 0 <= json.loads(ligne)["rang"] < initiaux]
                ecrire(dossier / "tirages.jsonl", "".join(lignes))
        try:
            Calibration(dossier, a.processus, dire=lambda _: None).executer()
        except RuntimeError as e:  # loi a priori restreinte aux paramètres dont les moments sont définis
            if "observation simulée en échec" not in str(e):
                raise
            print(f"répétition {r} écartée : {e}", flush=True)
            continue
        (dossier / "microsim").unlink()  # 24 Mo par répétition ; son empreinte reste
        print(f"répétition {r} terminée", flush=True)


def bilan(a) -> None:
    """Couverture des intervalles, sur les dossiers terminés."""
    rangs, largeurs = [], []
    for f in sorted(a.dossier.glob("rep-*/resultats.json")):
        d = json.loads(f.read_text(encoding="utf-8"))["parametres"]
        rangs.append([p["rang_du_vrai"] for p in d.values()])
        largeurs.append([p["ecart_type_sur_a_priori"] for p in d.values()])
    u, n = np.array(rangs), len(rangs)
    print(f"{n} répétitions ; paramètres : {', '.join(d)}")
    print(f"écart type a posteriori / a priori, moyenne : {np.mean(largeurs, axis=0).round(2)}")
    for niveau in (0.5, 0.8, 0.9, 0.95):
        dedans = np.abs(u - 0.5) <= niveau / 2
        # Erreur type de la moyenne : par répétition, car les paramètres d'une même répétition sont liés.
        print(f"{niveau:.0%} : {dedans.mean(axis=0).round(3)} (erreur type {np.sqrt(niveau * (1 - niveau) / n):.3f}) ; "
              f"ensemble {dedans.mean():.3f} ± {dedans.mean(axis=1).std(ddof=1) / np.sqrt(n):.3f}")
    print(f"rang moyen du vrai (0,5 attendu) : {u.mean(axis=0).round(3)} (erreur type {1 / np.sqrt(12 * n):.3f})")


def banque(a) -> None:
    """Couverture du rejet et de la régression seuls, sur une banque commune : beaucoup de répétitions.

    La banque est l'étape 0 d'une calibration ; `--repetitions` autres tirages de la loi a priori servent
    d'observations, chacun avec son erreur de modèle.
    """
    from microsim_abc.smc import Reglages, abc_sequentiel

    c = lire(a.configuration.read_text(encoding="utf-8").split("[observation]")[0], a.configuration.resolve().parent)
    d, n = len(c.parametres), a.banque + a.repetitions
    z = np.array([alea(a.graine, 0, i).standard_normal(d) for i in range(n)])
    cache = a.dossier / f"banque-{c.sha256[:12]}-{a.graine}-{n}.npy"
    if not cache.exists():
        a.dossier.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory() as travail:
            lot = [(i, Simulation(c.scenario, c.reglages(c.valeurs(z[i])), i, c.foyers, c.derniere_annee,
                                  [x.cellule for x in c.cibles], c.delai_max_s)) for i in range(n)]
            comptes = dict(lancer_lot(Moteur(BINAIRE, Path(travail)), lot, a.processus))
        absent = [np.nan] * len(c.cibles)
        np.save(cache, np.array([comptes[i].valeurs or absent for i in range(n)]))
    s = np.load(cache) @ c.groupes.matrice.T
    reglages = Reglages(a.banque, 1, a.banque, a.retenus, 0.0)
    erreur = ErreurModele(c.erreur.ecarts_types, c.erreur.familles, c.erreur.part_commune)
    rate = np.isnan(s[:, 0])
    print(f"tirages en échec : {rate[:a.banque].sum()} de la banque, {rate[a.banque:].sum()} observations écartées")
    u, largeurs = [], []
    for r in range(a.banque, n):
        if rate[r]:
            continue
        observe = s[r] + erreur.tirer(alea(a.graine, 2, r))
        res = abc_sequentiel(d, observe, erreur, reglages, a.graine, lambda _, lot: {i: None if rate[i] else s[i] for i, _ in lot})
        u.append([float(res.poids @ (res.z[:, k] <= z[r, k])) for k in range(d)])
        largeurs.append(np.sqrt(res.poids @ (res.z - res.poids @ res.z) ** 2))
    sortie = a.dossier / "banque"
    shutil.rmtree(sortie, ignore_errors=True)
    for r, (ui, li) in enumerate(zip(u, largeurs)):
        (sortie / f"rep-{r:04d}").mkdir(parents=True)
        ecrire(sortie / f"rep-{r:04d}" / "resultats.json", json.dumps({"parametres": {
            p: {"rang_du_vrai": x, "ecart_type_sur_a_priori": float(w)} for p, x, w in zip(c.parametres, ui, li)}}))
    a.dossier = sortie
    bilan(a)


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sous = p.add_subparsers(required=True)
    for nom, f in (("bruit", bruit), ("cout", cout), ("sensibilite", sensibilite)):
        s = sous.add_parser(nom, help=f.__doc__.splitlines()[0])
        s.set_defaults(faire=f)
        s.add_argument("module", choices=MODULES)
        s.add_argument("--foyers", type=int, required=True)
        s.add_argument("--scenario", default="reference.toml")
        s.add_argument("--processus", type=int, default=8)
        s.add_argument("--repliques", type=int, default=48)
        s.add_argument("--processus-essayes", type=int, nargs="+", default=[1, 4, 8, 12, 16])
        s.add_argument("--lots", type=int, default=3)
    for nom, f in (("couverture", couverture), ("bilan", bilan), ("banque", banque)):
        s = sous.add_parser(nom, help=f.__doc__.splitlines()[0])
        s.set_defaults(faire=f)
        s.add_argument("dossier", type=Path)
        s.add_argument("--configuration", type=Path, default=Path(__file__).parent / "configurations/controle-hasard.toml")
        s.add_argument("--repetitions", type=int, default=100)
        s.add_argument("--premiere", type=int, default=0)
        s.add_argument("--graine", type=int, default=77)
        s.add_argument("--processus", type=int, default=8)
        s.add_argument("--banque", type=int, default=4000)
        s.add_argument("--retenus", type=int, default=400)
    a = p.parse_args()
    a.faire(a)
    return 0


if __name__ == "__main__":
    sys.exit(main())
