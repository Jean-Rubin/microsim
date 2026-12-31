#!/usr/bin/env python3
"""Écrit params/demographie/ et params/cibles/alignement_insee.csv (J5, tâche 8).

    series-demographie.py 00_central.xlsx TABLE_DIP.xlsx sitconj.xlsx <racine du dépôt>

- 00_central.xlsx : Insee, projections de population de juin 2026, scénario central
  (https://www.insee.fr/fr/statistiques/8990858).
- TABLE_DIP.xlsx : Insee, tables de mortalité par diplôme, 2020-2022
  (https://www.insee.fr/fr/statistiques/8208816).
- sitconj.xlsx : Insee, population par sexe, âge et situation conjugale, tableau MAR5
  (https://www.insee.fr/fr/statistiques/8999021).
Demande openpyxl (PYTHONPATH). Les documents d'origine n'entrent pas dans le dépôt.
"""
import math
import os
import sys

import openpyxl

central, dip, conj, racine = sys.argv[1:5]
SEXES = (("homme", "H"), ("femme", "F"))
PREMIERE, DERNIERE = 1962, 2070
AGE_MAX = 110  # dernière colonne : vaut au-delà
AJUSTE = range(85, 96)  # âges qui donnent la pente des grands âges
RACCORD = 96  # à partir de cet âge, quotients prolongés
CONJ_MAX = 105


def lignes(classeur, feuille):
    return list(classeur[feuille].iter_rows(values_only=True))


def ecrire(chemin, entete, corps):
    with open(os.path.join(racine, "params", chemin), "w", encoding="utf-8") as f:
        f.write(entete.strip() + "\n" + "\n".join(corps) + "\n")


def par_age(table, annees_ligne=1):
    """{âge: {année: valeur}} : première série d'âges de la feuille seulement."""
    annees = {j: int(a) for j, a in enumerate(table[annees_ligne]) if isinstance(a, (int, float)) or str(a).isdigit()}
    out = {}
    for ligne in table[annees_ligne + 1:]:
        if ligne[0] is None or not str(ligne[0]).isdigit():
            if out:
                break
            continue
        out[int(ligne[0])] = {annees[j]: float(v) for j, v in enumerate(ligne) if j in annees and v is not None}
    return out


w = openpyxl.load_workbook(central, read_only=True, data_only=True)
quotients = {s: par_age(lignes(w, "hyp_mortalite" + c)) for s, c in SEXES}  # pour 100 000
population = {s: par_age(lignes(w, "population" + c)) for s, c in SEXES}  # âge révolu au 1er janvier
fecondite = par_age(lignes(w, "hyp_fecondite"))  # pour 10 000


def lisser(sexe, annee):
    """Quotients de l'année, par âge atteint. À partir de RACCORD ans, logit linéaire, ajusté par moindres
    carrés sur AJUSTE et borné à 0,7 : les quotients observés y sont très irréguliers, ou absents."""
    q = {a: quotients[sexe][a][annee] / 1e5 for a in range(0, RACCORD) if annee in quotients[sexe].get(a, {})}
    manquants = [a for a in range(RACCORD) if a not in q]
    assert not manquants, (sexe, annee, manquants)
    x, y = list(AJUSTE), [math.log(q[a] / (1 - q[a])) for a in AJUSTE]
    mx, my = sum(x) / len(x), sum(y) / len(y)
    pente = sum((a - mx) * (b - my) for a, b in zip(x, y)) / sum((a - mx) ** 2 for a in x)
    for a in range(RACCORD, AGE_MAX + 1):
        q[a] = min(0.7, 1 / (1 + math.exp(-(my + pente * (a - mx)))))
    return q


Q = {(s, y): lisser(s, y) for s, _ in SEXES for y in range(PREMIERE, DERNIERE + 1)}
ecrire("demographie/mortalite.csv", f"""
# Quotients de mortalité par sexe et par âge atteint dans l'année, en dix-millionièmes, France, {PREMIERE}-{DERNIERE}.
# Insee, projections de population de juin 2026, scénario central (https://www.insee.fr/fr/statistiques/8990858).
# Observés jusqu'en 2025 (2023 à 2025 provisoires), projetés ensuite. À partir de {RACCORD} ans : prolongement logistique des
# âges {AJUSTE[0]} à {AJUSTE[-1]}. Produit par scripts/series-demographie.py ; choix : docs/sources-J5.md, § 11.
# Colonnes : sexe;année;quotient de 0 à {AGE_MAX} ans ({AGE_MAX + 1} colonnes, la dernière vaut au-delà);source""",
       [";".join([s, str(y), *(str(round(Q[s, y][a] * 1e7)) for a in range(AGE_MAX + 1)), "Insee"])
        for s, _ in SEXES for y in range(PREMIERE, DERNIERE + 1)])

# --- Mortalité relative par diplôme, 2020-2022
w = openpyxl.load_workbook(dip, read_only=True, data_only=True)
corps = []
for s, c in SEXES:
    for ligne in lignes(w, f"FE - {c} - 2020_2022"):
        if ligne[0] is not None and str(ligne[0]).isdigit() and 30 <= int(ligne[0]) <= 100:
            sup, bac, cap, brevet, sans = (float(ligne[k]) for k in (1, 4, 7, 10, 13))
            v = ((sans + brevet) / 2, (cap + bac) / 2, sup)
            corps.append(";".join([s, ligne[0] if isinstance(ligne[0], str) else str(int(ligne[0])),
                                   *(str(round(x * 100)) for x in v), "Insee 8208816"]))
assert len(corps) == 2 * 71
ecrire("demographie/mortalite_diplome.csv", """
# Quotients de mortalité par sexe, âge et diplôme, en dix-millionièmes, France hors Mayotte, 2020-2022.
# Insee, tables de mortalité par catégorie sociale et par diplôme (https://www.insee.fr/fr/statistiques/8208816).
# Seuls leurs rapports servent. Trois classes du modèle, moyennes simples : sans diplôme et brevet ou CEP ; CAP ou BEP et
# baccalauréat ; supérieur au baccalauréat. Produit par scripts/series-demographie.py.
# Colonnes : sexe;âge;aucun;secondaire;supérieur;source""", corps)

# --- Fécondité
ages = range(15, 51)
ecrire("demographie/fecondite.csv", f"""
# Naissances pour 100 000 femmes, par âge atteint dans l'année, France, {PREMIERE}-{DERNIERE}.
# Insee, projections de population de juin 2026, scénario central (https://www.insee.fr/fr/statistiques/8990858).
# Produit par scripts/series-demographie.py. Colonnes : année;taux de 15 à 50 ans (36 colonnes);source""",
       [";".join([str(y), *(str(round(fecondite.get(a, {}).get(y, 0) * 10)) for a in ages), "Insee"])
        for y in range(PREMIERE, DERNIERE + 1)])

# --- Situation conjugale au 1/1/2020
w = openpyxl.load_workbook(conj, read_only=True, data_only=True)
effectifs = {}
for ligne in lignes(w, "2020")[4:]:
    a = str(ligne[1] if ligne[1] is not None else "").split(" ")[0]
    if a.isdigit():
        for s, k in (("homme", 3), ("femme", 10)):
            v = [None if str(x) == "nd" else int(x) for x in ligne[k:k + 7]]
            effectifs[s, int(a)] = v
corps = []
for s, _ in SEXES:
    connu = max(a for (t, a), v in effectifs.items() if t == s and None not in v)
    part = lambda a, k: effectifs[s, a][k] / effectifs[s, a][0]
    for a in range(CONJ_MAX + 1):
        v = effectifs[s, a]
        if None in v:  # non diffusé : la part des veufs continue sa pente des cinq derniers âges, 95 % au plus
            pente = (part(connu, 4) - part(connu - 5, 4)) / 5
            veufs = min(0.95, part(connu, 4) + pente * (a - connu))
            reste = (1 - veufs) / (1 - part(connu, 4))
            parts = [veufs if k == 4 else part(connu, k) * reste for k in range(1, 7)]
            v = [v[0], *(round(v[0] * p) for p in parts)]
        corps.append(";".join(map(str, [s, a, *v[1:], "Insee MAR5" if None not in effectifs[s, a] else "prolongé"])))
ecrire("demographie/situation_conjugale.csv", """
# Population par sexe, âge révolu et situation conjugale au 1er janvier 2020, France.
# Insee, tableau MAR5 (https://www.insee.fr/fr/statistiques/8999021). Aux grands âges, où elle n'est pas diffusée, la
# répartition est prolongée (source « prolongé »). Dernier âge : 105 ans ou plus.
# Produit par scripts/series-demographie.py.
# Colonnes : sexe;âge;mariés;pacsés;union libre;veufs;divorcés;célibataires;source""", corps)

# --- Cibles d'alignement
BANDES = [(1, 34), (35, 49), (50, 59), (60, 64), (65, 69), (70, 74), (75, 79), *((a, a) for a in range(80, 96)), (96, 120)]
MERES = [(15, 19), *((a, a) for a in range(20, 41)), (41, 50)]
corps = []
for y in range(2020, DERNIERE + 1):
    # Au 1er janvier, l'âge atteint dans l'année est l'âge révolu plus un.
    for s, _ in SEXES:
        for lo, hi in BANDES:
            n = {a: population[s].get(a - 1, {}).get(y, 0) for a in range(lo, min(hi, AGE_MAX) + 1)}
            taux = sum(n[a] * Q[s, y][a] for a in n) / sum(n.values())
            corps.append(f"{y};deces;{s};{lo};{hi};taux;{taux:.7f};Insee")
    for lo, hi in MERES:
        n = {a: population["femme"][a - 1][y] for a in range(lo, hi + 1)}
        # Les nés de l'année ne sont exposés à aucun risque : la cible ne compte que ceux qui la finissent.
        survie = 1 - (105 * Q["homme", y][0] + 100 * Q["femme", y][0]) / 205
        taux = sum(n[a] * fecondite.get(a, {}).get(y, 0) for a in n) / sum(n.values()) / 1e4 * survie
        corps.append(f"{y};naissance;femme;{lo};{hi};taux;{taux:.7f};Insee")
ecrire("cibles/alignement_insee.csv", """
# Cibles d'alignement des décès et des naissances, 2020-2070, par bandes d'âges atteints dans l'année.
# Insee, projections de population de juin 2026, scénario central (https://www.insee.fr/fr/statistiques/8990858).
# Mêmes quotients et mêmes taux que params/demographie/, regroupés avec la population de l'Insee de l'année : à 10^5
# personnes, chaque bande attend au moins six décès environ. Naissances : nettes des décès de l'année de naissance.
# Produit par scripts/series-demographie.py. Format : engine/alignment_targets.hpp.""", corps)
