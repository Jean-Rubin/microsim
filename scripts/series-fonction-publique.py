#!/usr/bin/env python3
"""Séries passées de la fonction publique (J5, tâche 4) : point d'indice, minimum garanti, revalorisation.

  scripts/series-fonction-publique.py <dossier parameters/ des barèmes YAML de l'IPP>

Réécrit legislation/baremes/{point_indice,minimum_garanti,revalorisations_fp}.csv après contrôle ;
s'arrête au premier recoupement manqué. Les lignes déjà sourcées (point depuis 2004, minimum depuis
avril 2013) gardent leur texte. Sources et recoupements : docs/sources-J5.md, § 4.

Dépendance hors bibliothèque standard : PyYAML.
"""

import re
import sys
from fractions import Fraction
from pathlib import Path

import yaml

RACINE = Path(__file__).resolve().parent.parent
BAREMES = RACINE / "legislation/baremes"
FRANC = Fraction("6.55957")


def exiger(condition, message):
    if not condition:
        sys.exit("recoupement manqué : " + message)


def arrondi(x):
    """Au plus proche, égalité loin de zéro (x positif)."""
    return int(x + Fraction(1, 2))


def lire(nom):
    """Lignes d'un barème, sans les commentaires."""
    return [l.split(";") for l in (BAREMES / nom).read_text("utf8").splitlines() if l and l[0] != "#"]


def ecrire(nom, entete, lignes):
    texte = "".join(f"# {l}\n" for l in entete.strip().splitlines()) + "".join(l + "\n" for l in lignes)
    (BAREMES / nom).write_text(texte, "utf8")


def ipp(dossier, chemin):
    valeurs = yaml.safe_load((dossier / chemin).read_text("utf8"))["values"]
    return {str(d): Fraction(str(v["value"])) for d, v in valeurs.items() if v["value"] is not None}


def main():
    dossier = Path(sys.argv[1])

    # Traitement annuel de l'indice majoré 100, en centimes d'euro : cent fois la valeur du point.
    point = {}
    for jour, v in ipp(dossier, "marche_travail/remuneration_dans_fonction_publique/point_indice.yaml").items():
        diviseur = 1 if jour >= "2002" else FRANC if jour >= "1960" else FRANC * 100
        point[jour] = v / diviseur * 10_000
    recentes = [l for l in lire("point_indice.csv") if l[0] >= "2004"]
    for l in recentes:
        exiger(abs(point[l[0]] - int(l[1])) <= 100, f"point d'indice du {l[0]}")
    ecrire("point_indice.csv", """
Traitement brut annuel afférent à l'indice majoré 100 (décret n° 85-1148, art. 3) : la valeur du
point d'indice en est le centième. En centimes, par date d'effet du texte : une ligne vaut jusqu'à la suivante.
Avant 2004 : barèmes de l'IPP, point_indice.yaml, convertis en euros (6,55957 F ; anciens francs jusqu'en 1959).
Contrôle : 227 points au 01/01/2004 donnent la valeur initiale du minimum garanti (L. 17 CPCMR).
La simulation ne lit pas ce fichier : le traitement du modèle suit le salaire moyen. En sont tirés, par
scripts/series-fonction-publique.py, le minimum garanti (minimum_garanti.csv) et la revalorisation des
pensions (revalorisations_fp.csv) d'avant 2004.
Colonnes : date_effet;traitement_annuel_indice_100_cents;source
""", [f"{d};{arrondi(v)};IPP, point_indice.yaml" for d, v in sorted(point.items()) if d < "2004"]
           + [";".join(l) for l in recentes])

    # Revalorisation des pensions, en cent-millièmes.
    revalo = []
    avant = None
    for jour, v in sorted(point.items()):
        if avant is not None and "1955" <= jour < "2004":
            revalo.append((jour, arrondi(v / avant * 100_000), "rapport des valeurs du point (point_indice.csv)"))
        avant = v
    revalo.append(("2004-01-01", 101_500, "L. 16 CPCMR (rédaction de 2004) — IPP, revalorisation_pension_servie.yaml"))
    servies = ipp(dossier, "retraites/secteur_public/pension_civile/revalorisation_pension_servie.yaml")
    exiger(servies["2004-01-01"] == Fraction("1.015"), "revalorisation du 01/01/2004")
    rg = {l[0]: int(l[1]) for l in lire("revalorisations.csv")}
    # L'IPP donne un coefficient par année : le produit de ceux du régime général. Celui de septembre 2008
    # n'y compte que pour quatre mois sur douze ; celui de juillet 2022 y manque.
    for jour, v in servies.items():
        if "2005" <= jour < "2022":
            attendu = Fraction(1)
            for d, taux in rg.items():
                if d[:4] == jour[:4]:
                    mois = 4 if d == "2008-09-01" else 12
                    attendu *= 1 + (Fraction(taux, 100_000) - 1) * mois / 12
            exiger(v == attendu, f"revalorisation de {jour[:4]}, IPP et CNAV")
    # De 1985 à 2003, le point et la série de l'IPP, réformes statutaires comprises, s'écartent peu.
    ecart = Fraction(1)
    for jour, v in servies.items():
        if "1986" <= jour < "2004":
            ecart *= v
    fin_2003 = max((d, v) for d, v in point.items() if d < "2004")[1]
    fin_1985 = max((d, v) for d, v in point.items() if d < "1986")[1]
    exiger(abs(ecart / (fin_2003 / fin_1985) - 1) < Fraction(2, 100), "péréquation de 1985 à 2003")
    revalo += [(d, v, "comme le régime général (L. 161-23-1 CSS) : revalorisations.csv") for d, v in rg.items() if d >= "2005"]
    ecrire("revalorisations_fp.csv", """
Revalorisations des pensions de la fonction publique (L. 16 CPCMR), à chaque date d'effet, en
cent-millièmes (101 000 = +1 %). Écrit par scripts/series-fonction-publique.py.
Avant 2004 : péréquation, la pension suit la valeur du point d'indice, à la date de chaque hausse. Les
réformes statutaires, qui relevaient l'indice de certains retraités, ne sont pas reprises (EAD-078).
Rien avant 1955 : la valeur lue pour 1954 est inférieure à celle de 1951.
Au 01/01/2004 : 1,5 % sur les prix, au lieu de la hausse du point de 0,5 % du même jour.
Depuis 2005 : mêmes dates et mêmes taux que le régime général, de 2005 à 2021 recoupés avec l'IPP.
2020 : 1,010 jusqu'à 2 000 € de pension totale ; au-delà, voir revalorisation_2020.csv.
Colonnes : effet;pensions;source
""", [f"{d};{v};{s}" for d, v, s in revalo])

    # Minimum garanti d'une pension de quarante ans : 227 points.
    publiees = [l for l in lire("minimum_garanti.csv") if l[0] >= "2013-04"]
    lignes = [f"{d};{arrondi(v * 227 / 100)};calculé : 227 points d'indice (point_indice.csv)"
              for d, v in sorted(point.items()) if d < "2004"]
    montant = Fraction(1_197_557)
    exiger(abs(point["2004-01-01"] * 227 / 100 - montant) < 1, "minimum garanti du 01/01/2004")
    lignes.append(f"2004-01-01;{montant};L. 17 CPCMR : 227 points au 01/01/2004")
    for jour, taux, _ in revalo:
        if jour >= "2005":
            montant = montant * taux / 100_000
            if jour >= "2013-04":
                exiger(abs(montant - int(publiees[0][1])) < 50, "minimum garanti du 01/04/2013")
                break
            lignes.append(f"{jour};{arrondi(montant)};calculé : valeur de 2004 et revalorisations_fp.csv")
    ecrire("minimum_garanti.csv", """
Minimum garanti de la fonction publique (L. 17 CPCMR ; décret n° 2003-1306, art. 22) : montant annuel
entier, pour 40 ans de services effectifs. Valeur de l'indice majoré 227 au 01/01/2004 (227 × 52,7558 € =
11 975,57 €), revalorisée comme les pensions (L. 16 CPCMR, L. 161-23-1 CSS).
Seule la valeur de 2026 est lue dans un document publié. De 2013 à 2025 : valeur de 2026 × rapport des
valeurs de reversion_minimum.csv, qui suit les mêmes coefficients (à 0,50 € près). De 2004 à 2012 : valeur de
2004 revalorisée ; elle retrouve celle d'avril 2013 à 0,15 € près. Contrôles : 1 354,16 € par mois en 2025
(DREES) et 1 248,33 € au 01/07/2022 (COR).
Avant 2004 : 227 points à la valeur du jour. La règle (Fp_liquidation) en prend 216 / 227 avant 2004, 217 en
2004… : l'indice majoré de l'année.
Montants en centimes, par date d'effet : une ligne vaut jusqu'à la suivante.
Règle, projection et contrôles : docs/sources-J4.md § 4 et 7, docs/sources-J5.md § 4.
Colonnes : date_effet;montant_annuel_cents;source
""", lignes + [";".join(l) for l in publiees])


main()
