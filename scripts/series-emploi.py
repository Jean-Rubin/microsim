#!/usr/bin/env python3
"""Écrit params/taux_emploi.csv (J5, tâche 7), sur la sortie standard.

    series-emploi.py EEC_T207.xlsx droits-valides-eic-2017.csv

- EEC_T207.xlsx : Insee, enquête Emploi en continu 2025, séries longues, tableau T207
  (https://www.insee.fr/fr/statistiques/8977303).
- EIC 2017 : DREES, « Les droits validés au cours de la carrière », données ouvertes.
Demande openpyxl (PYTHONPATH). Les documents d'origine n'entrent pas dans le dépôt.
"""
import csv
import sys

import openpyxl

GROUPES = ["15 à 19", "20 à 24", "25 à 29", "30 à 34", "35 à 39", "40 à 44", "45 à 49", "50 à 54"]
PREMIERE, DERNIERE = 1975, 2019


def taux_insee(chemin):
    lignes = list(openpyxl.load_workbook(chemin, data_only=True).active.iter_rows(values_only=True))
    annees = next([int(c) if str(c).isdigit() else None for c in l] for l in lignes if "1975" in map(str, l))
    taux = {}
    for ligne in lignes:
        for groupe in GROUPES:
            if ligne[0] in ("Femme", "Homme") and ligne[1] and ligne[1].strip() == f"De {groupe} ans":
                for annee, valeur in zip(annees, ligne):
                    if annee:
                        taux[ligne[0].lower(), annee, groupe] = round(float(valeur) * 1000)
    return taux


def emploi_15_19_avant_1975(chemin):
    """Trimestres cotisés à la fin de l'année des 19 ans, sur les vingt possibles depuis celle des
    15 ans : générations 1942, 1946, 1950 et 1954, qui ont eu 15 à 19 ans de 1957 à 1973."""
    cumul = {}
    for generation, age, sexe, indicateur, trimestre, champ, valeur in csv.reader(open(chemin, encoding="latin-1"), delimiter=";"):
        if generation in ("1942", "1946", "1950", "1954") and age == "19" and indicateur == "Cum_trim" \
                and trimestre == "Cotisé" and champ == "Aff_avant_23ans" and sexe != "Ensemble":
            cumul.setdefault(sexe[:5].lower(), []).append(float(valeur.replace(",", ".")))
    return {s: round(100_000 * sum(v) / len(v) / 20) for s, v in cumul.items()}


taux = taux_insee(sys.argv[1])
jeunes = emploi_15_19_avant_1975(sys.argv[2])
print("""# Taux d'emploi par sexe et groupe d'âge, en cent-millièmes de la population. Règle l'accès à l'emploi des carrières
# (population/acces_emploi.hpp). Produit par scripts/series-emploi.py ; champ et limites : docs/sources-J5.md, § 10.
# 1975 à 2019 : Insee, enquête Emploi, T207. Aucune année du protocole de calage (2020 et après) n'est reprise.
# La première ligne vaut pour toutes les années d'avant 1975 : taux de 1975, sauf de 15 à 19 ans (trimestres cotisés, EIC 2017).
# Colonnes : sexe;année;15-19;20-24;25-29;30-34;35-39;40-44;45-49;50-54 ans;source""")
for sexe in ("homme", "femme"):
    for annee in range(PREMIERE - 1, DERNIERE + 1):
        valeurs = [taux[sexe, max(annee, PREMIERE), g] for g in GROUPES]
        source = "INSEE T207"
        if annee < PREMIERE:
            valeurs[0] = jeunes[sexe]
            source = "INSEE T207, 1975 ; 15-19 ans : DREES, EIC 2017".replace(" ;", ",")
        print(";".join(map(str, [sexe, annee, *valeurs, source])))
