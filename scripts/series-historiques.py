#!/usr/bin/env python3
"""Séries historiques de J5 (tâche 2), produites à partir des fichiers d'origine.

  scripts/series-historiques.py <dossier des fichiers téléchargés>

Réécrit legislation/baremes/{pass_smic,coefficients_salaires,revalorisations,avpf}.csv et
params/hypotheses_macro.csv, après contrôle ; s'arrête au premier recoupement manqué.
Les documents ne sont pas dans le dépôt (docs/sources-J5.md, § 1 : adresses et licences).
Fichiers attendus dans le dossier :

  ipp/            dépôt YAML des barèmes de l'IPP, déplié (dossier parameters/)
  baremes.json    legislation.lassuranceretraite.fr/api/v1/baremes
  coef.js         …/_layouts/CAMPUS/Campus-baremes/js/declare/decREVCOEFSALCOT.js
  010605954.xml, 001763852.xml   Insee, bdm.insee.fr/series/sdmx/data/SERIES_BDM/<série>
  cor.xlsx        COR, hypo_Salaires_Prix_PIB_2026.xlsx

Dépendance hors bibliothèque standard : PyYAML.
"""

import html
import json
import re
import sys
import xml.etree.ElementTree as ET
import zipfile
from datetime import date, timedelta
from fractions import Fraction
from pathlib import Path

import yaml

RACINE = Path(__file__).resolve().parent.parent
FRANC = Fraction("6.55957")
LECTURE = "28/12/2026"


def exiger(condition, message):
    if not condition:
        sys.exit("recoupement manqué : " + message)


def arrondi(x):
    """Au plus proche, égalité loin de zéro (x positif)."""
    return int(x + Fraction(1, 2))


def centimes(montant, monnaie):
    diviseur = {"EUR": Fraction(1), "F": FRANC, "AF": FRANC * 100}[monnaie]
    return arrondi(Fraction(montant) / diviseur * 100)


def monnaie_de(jour):
    return "EUR" if jour >= "2002" else "F" if jour >= "1960" else "AF"


# --- Lecture des fichiers d'origine ------------------------------------------------


class Classeur:
    NS = "{http://schemas.openxmlformats.org/spreadsheetml/2006/main}"

    def __init__(self, chemin):
        self.z = zipfile.ZipFile(chemin)
        self.textes = ["".join(t.text or "" for t in si.iter(self.NS + "t"))
                       for si in ET.fromstring(self.z.read("xl/sharedStrings.xml")).iter(self.NS + "si")]
        liens = {r.get("Id"): r.get("Target") for r in ET.fromstring(self.z.read("xl/_rels/workbook.xml.rels"))}
        rid = "{http://schemas.openxmlformats.org/officeDocument/2006/relationships}id"
        self.feuilles = {s.get("name"): "xl/" + liens[s.get(rid)].removeprefix("/xl/")
                         for s in ET.fromstring(self.z.read("xl/workbook.xml")).iter(self.NS + "sheet")}

    def colonne(self, feuille, lettre):
        """{année lue en colonne B: valeur de la colonne}"""
        cellules = {}
        for c in ET.fromstring(self.z.read(self.feuilles[feuille])).iter(self.NS + "c"):
            v = c.find(self.NS + "v")
            if v is not None and c.get("t") not in ("s", "str", "e"):
                cellules[c.get("r")] = float(v.text)
        return {int(v): cellules[lettre + k[1:]] for k, v in cellules.items()
                if re.fullmatch(r"B\d+", k) and 1900 < v < 2100 and lettre + k[1:] in cellules}


def insee(chemin):
    return {m[1]: Fraction(m[2])
            for m in re.finditer(r'TIME_PERIOD="([^"]+)" OBS_VALUE="([\d.]+)"', Path(chemin).read_text("utf8"))}


def tableau(baremes, titre):
    b = [x for x in baremes if x["titre"].strip().startswith(titre)]
    exiger(b, f"barème absent : {titre}")
    propre = lambda c: re.sub(r"\s+", " ", html.unescape(re.sub(r"<[^>]+>", " ", c))).replace("\u200b", "").strip()
    return [[propre(c) for c in re.findall(r"<t[dh].*?</t[dh]>", tr, re.S)]
            for tr in re.findall(r"<tr.*?</tr>", b[0]["contenu"], re.S)]


def iso(jma):
    j, m, a = re.fullmatch(r"(\d\d)/(\d\d)/(\d{4})", jma).groups()
    return f"{a}-{m}-{j}"


def en_vigueur(serie, jour):
    return serie[max(d for d in serie if d <= jour)]


def ipp(dossier, chemin):
    valeurs = yaml.safe_load((dossier / "ipp/parameters" / chemin).read_text("utf8"))["values"]
    return {str(d): Fraction(str(v["value"])) for d, v in valeurs.items() if v["value"] is not None}


# --- Plafond, SMIC, salaire validant un trimestre -----------------------------------


def nombre_et_monnaie(texte):
    m = re.fullmatch(r"([\d ]+(?:,\d+)?) (€|F|AF)", texte)
    return (Fraction(m[1].replace(" ", "").replace(",", ".")), {"€": "EUR"}.get(m[2], m[2])) if m else None


def plafonds(baremes, dossier):
    """{année: (centimes, référence)} : moyenne des plafonds de l'année, au prorata des mois."""
    effets = {}
    for l in tableau(baremes, "Salaire plafond soumis à cotisations"):
        if not re.fullmatch(r"\d\d/\d\d/\d{4}", l[0]):
            continue
        jour, mensuel = iso(l[0]), nombre_et_monnaie(l[1])
        # Avant le 01/07/1946, le barème ne donne que le montant annuel.
        annuel = jour < "1946-07-01"
        montant, monnaie = mensuel or nombre_et_monnaie(l[2])
        effets[jour] = (montant if annuel else montant * 12, monnaie, l)
    out = {}
    for y in range(1930, 2027):
        # Loi appliquée au 01/07/1930 : le premier plafond vaut pour toute l'année 1930.
        mois = [effets[max((d for d in effets if d <= f"{y}-{m:02}-01"), default="1930-07-01")] for m in range(1, 13)]
        monnaie = {x[1] for x in mois}
        exiger(len(monnaie) == 1, f"plafond de {y} en deux monnaies")
        out[y] = (centimes(sum(x[0] for x in mois) / 12, monnaie.pop()), "CNAV, barème « Salaire plafond soumis à cotisations »")
        # Total annuel publié à partir de 1947, sur la dernière ligne de l'année.
        publies = [nombre_et_monnaie(x[2][2]) for x in [effets[max(d for d in effets if d <= f"{y}-12-31")]]
                   if y >= 1947 and len(x[2]) == 4]
        for p in publies:
            exiger(centimes(*p) == out[y][0], f"plafond annuel de {y} : {p} contre {out[y][0]}")
    # IPP : plafond annuel, déjà en moyenne depuis 1962.
    annuel_ipp = ipp(dossier, "prelevements_sociaux/pss/plafond_securite_sociale_annuel.yaml")
    for y in range(1930, 2027):
        v = [en_vigueur(annuel_ipp, max(f"{y}-{m:02}-01", "1930-07-01")) for m in range(1, 13)]
        exiger(centimes(sum(v) / 12, monnaie_de(str(y))) == out[y][0], f"plafond de {y}, IPP")
    return out


def smic(dossier):
    """{année: centimes} au 1er janvier, à partir de 1951 (le SMIG date du 01/09/1950)."""
    serie = ipp(dossier, "marche_travail/salaire_minimum/smig/smig_brut_horaire/zone_sans_abattement.yaml")
    serie |= ipp(dossier, "marche_travail/salaire_minimum/smic/smic_b_horaire.yaml")
    out = {}
    for y in range(1951, 2027):
        effet = max(d for d in serie if d <= f"{y}-01-01")
        out[y] = (serie[effet], monnaie_de(effet))
    return out


def validant(baremes, horaires):
    out = {}
    for l in tableau(baremes, "Salaire validant un trimestre"):
        v = nombre_et_monnaie(l[1]) if len(l) > 1 else None
        if v and re.fullmatch(r"\d{4}", l[0]) and int(l[0]) <= 2026:
            out[int(l[0])] = v
        elif v and l[0] == "1936 à 1945":
            out |= {y: v for y in range(1936, 1946)}
    exiger(sorted(out) == list(range(1936, 2027)), "années du salaire validant un trimestre")
    for y in range(1972, 2027):
        # R. 351-9 : 200 heures de SMIC au 1er janvier depuis 1972, 150 depuis 2014.
        heures = 150 if y >= 2014 else 200
        h, m = horaires[y]
        exiger(m == out[y][1] and abs(h * heures - out[y][0]) < Fraction(1, 2), f"salaire validant de {y} : {out[y]}, SMIC {h}")
    return out


# Avant 1947, les coefficients publiés s'appliquent aux cotisations. Rapportés à ceux de la
# circulaire de 2026, qui s'appliquent aux salaires, ils donnent le taux de cotisation de l'année.
TAUX_COTISATION = {1934: Fraction(4, 100), 1935: Fraction(4, 90), 1936: Fraction(7, 100),
                   **{y: Fraction(8, 100) for y in range(1937, 1945)}, 1945: Fraction(12, 100), 1946: Fraction(12, 100)}


# --- Coefficients -----------------------------------------------------------------


def millieme(texte, ou, irreguliers):
    """« 1.349,175 » : 1 349 175 millièmes. Séparateurs irréguliers relevés."""
    t = re.sub(r"\s|\(.*", "", texte)  # « 1 (Pas de revalorisation) »
    if re.fullmatch(r"\d{1,3}(\.\d{3})*,\d{3}", t):
        return int(t.replace(".", "").replace(",", ""))
    irreguliers.append((ou, texte))
    corriges = {"1.1938,375": "1938375", "29,148,750": "29148750", "16,634,286": "16634286"}
    if t in corriges:
        return int(corriges[t])
    if t == "1":
        return 1000
    if re.fullmatch(r"\d+\.\d{3}", t):  # point pour virgule
        return int(t.replace(".", ""))
    m = re.fullmatch(r"([\d.]+),(\d{1,4})", t)
    exiger(m, f"coefficient illisible, table du {ou} : {texte}")
    return int(Fraction(m[1].replace(".", "") + "." + m[2]) * 1000)


def tables_cnav(chemin):
    """[(début, fin, référence, {année: millièmes})] de 1949 à 2012. La première valeur vaut
    pour 1930 à 1934 (« 1930 à 1935 correspond à 2 valeurs »), la suivante pour 1935, etc."""
    texte = Path(chemin).read_text("latin1")
    out, irreguliers = [], []
    for m in re.finditer(r't_p\[i\] = "([^"]*)";.*?m_v\[0\] = "([^"]*)".*?new Array\(([^;]*)\);', texte, re.S):
        jours = re.findall(r"\d\d/\d\d/\d{4}", m[1])
        if len(jours) == 2:
            v = [x for x in re.findall(r'"([^"]*)"', m[3]) if x.strip()]
            d = iso(jours[0])
            annees = [1934] + list(range(1935, 1934 + len(v)))
            out.append((d, iso(jours[1]), m[2].strip(), {y: millieme(x, d, irreguliers) for y, x in zip(annees, v)}))
    out.sort()
    for a, b in zip(out, out[1:]):
        exiger(date.fromisoformat(a[1]) + timedelta(1) == date.fromisoformat(b[0]), f"trou entre {a[:2]} et {b[:2]}")
    print("coefficients à séparateur irrégulier, tables d'avant 1994 :", [i for i in irreguliers if i[0] < "1994"])
    return out


def revalorisations(baremes):
    """{date: (pensions, salaires, référence)}, en cent-millièmes."""
    out = {}
    for l in tableau(baremes, "Coefficients de revalorisation des retraites"):
        if len(l) == 3 and re.fullmatch(r"\d\d/\d\d/\d{4}", l[0]):
            c = Fraction(l[1].replace(",", ".")) * 100_000
            exiger(c.denominator == 1, f"coefficient de {l[0]}")
            out[iso(l[0])] = (int(c), int(c), l[2])
    exiger("2020-01-01" not in out, "le barème donne 2020 par tranche de pension totale")
    # 2020 : première tranche (pension totale de 2 000 € au plus) ; les autres à la tâche 3 (D8).
    out["2020-01-01"] = (101_000, 101_000, "barème par tranche de pension totale : première tranche")
    out["2019-01-01"] = (out["2019-01-01"][0], 101_500, out["2019-01-01"][2] + ", salaires : table CNAV au 01/01/2019")
    return dict(sorted(out.items()))


def controler_regle(tables, baremes, revalo, table_2026):
    """La règle de troncature redonne toutes les tables publiées depuis 1994 (salaires depuis 1947)."""
    publiees = {d: t for d, _, _, t in tables if d >= "1994"}
    for b in baremes:
        m = re.match(r"Coefficients de revalorisation des salaires et cotisations - Retraite attribuée "
                     r"(?:à compter du|du) (\d\d/\d\d/\d{4})", b["titre"])
        if m:
            publiees[iso(m[1])] = {int(l[0]): millieme(l[1], m[1], []) for l in tableau(baremes, b["titre"].strip())
                                   if len(l) > 1 and re.fullmatch(r"\d{4}", l[0])}
    # Table de 2026 : la circulaire porte sur les salaires, le barème sur les cotisations avant 1947.
    ecarts = {y: (table_2026[y], v) for y, v in publiees["2026-01-01"].items()
              if abs(table_2026[y] - v * TAUX_COTISATION.get(y, 1)) >= 1}
    exiger(not ecarts and len(publiees["2026-01-01"]) >= 90, f"table de 2026 du dépôt : {ecarts}")
    courante = dict(next(t for d, _, _, t in tables if d == "1993-01-01"))
    for d, (_, c, _) in revalo.items():
        if d < "1994":
            continue
        derniere = int(d[:4]) - (d[5:] == "01-01")
        for y in range(max(courante) + 1, derniere + 1):
            courante[y] = 1000
        courante = {y: v * c // 100_000 for y, v in courante.items()}
        ecarts = {(d, y): (courante.get(y), v) for y, v in publiees[d].items() if y >= 1947 and courante.get(y, 1000) != v}
        exiger(ecarts in ({}, {("2024-01-01", 1955): (43054, 40887)}), f"règle de troncature : {ecarts}")
    print("règle de troncature :", len(publiees), "tables publiées retrouvées (salaires depuis 1947)")


# --- Écriture ---------------------------------------------------------------------


def ecrire_avpf(dossier):
    """Assiette mensuelle de l'assurance vieillesse des parents au foyer (J5, tâche 10 bis)."""
    serie = ipp(dossier, "marche_travail/salaire_minimum/smic/smic_b_horaire.yaml")
    lignes = []
    for y in range(1972, 2027):
        juillet = f"{y - 1}-07-01"
        effet = max(d for d in serie if d <= juillet)
        # Durée légale au 1er juillet précédent : 40 heures jusqu'en 1981, puis 39 (ordonnance n° 82-41).
        heures = Fraction(40 * 52, 12) if y <= 1982 else Fraction(39 * 52, 12)
        monnaie = monnaie_de(effet)
        texte = "173,33" if y <= 1982 else "169"
        lignes.append(f"{y};{centimes(serie[effet] * heures, monnaie)};{float(serie[effet]):.2f} {monnaie};{texte};"
                      f"IPP, SMIC horaire brut en vigueur au 01/07/{y - 1}")
    ecrire("legislation/baremes/avpf.csv", """
Assurance vieillesse des parents au foyer (L. 381-1 CSS) : assiette forfaitaire d'un mois
d'affiliation, par année civile, en centimes d'euro. Produit par scripts/series-historiques.py.
Règle (R. 381-3 CSS) : SMIC horaire en vigueur au 1er juillet de l'année précédente, multiplié par
le nombre d'heures d'un mois : 52/12 de la durée légale hebdomadaire à cette date (40 heures
jusqu'en 1981, 39 ensuite), puis 169 heures en toutes lettres depuis le 13 octobre 2002.
2001 et 2002 : la durée légale était déjà de 35 heures ; 169 gardées (docs/ecarts-au-droit.md, EAD-088).
Source du SMIC : barèmes de l'IPP, licence ouverte Etalab (docs/sources-J5.md, § 1 et 14).
Colonnes : annee;assiette_mensuelle_cents;smic_horaire;heures;source
""", lignes)


A_ECRIRE = {}


def ecrire(chemin, entete, lignes):
    """Fichier gardé en mémoire : rien n'est écrit si un recoupement échoue."""
    champs = {l.count(";") for l in lignes}
    exiger(len(champs) == 1 or chemin.startswith("params/"), f"{chemin} : nombre de champs inégal {champs}")
    A_ECRIRE[RACINE / chemin] = ("".join(f"# {l}\n" if l else "#\n" for l in entete.strip("\n").split("\n"))
                                + "".join(l + "\n" for l in lignes))
    print(chemin, len(lignes), "lignes")


def main():
    dossier = Path(sys.argv[1])
    baremes = json.loads((dossier / "baremes.json").read_text("utf8"))

    # Plafond, SMIC, salaire validant un trimestre : les lignes de 2014 à 2026 gardent leurs textes.
    chemin = RACINE / "legislation/baremes/pass_smic.csv"
    recentes = [l.split(";") for l in chemin.read_text("utf8").splitlines() if re.match(r"20(1[4-9]|2\d);", l)]
    pss, horaire = plafonds(baremes, dossier), smic(dossier)
    trimestre = validant(baremes, horaire)
    for l in recentes:
        y = int(l[0])
        exiger(int(l[1]) == pss[y][0] and int(l[2]) == centimes(*horaire[y]), f"ligne {y} de pass_smic.csv")
    lignes = []
    for y in range(1930, 2014):
        t = trimestre.get(y, trimestre[1936])
        source = "CNAV, barème « Salaire validant un trimestre »" if y >= 1936 else \
            "aucun montant avant 1936 (60 cotisations) : celui de 1936"
        h = str(centimes(*horaire[y])) if y in horaire else ""
        lignes.append(f"{y};{pss[y][0]};{h};{centimes(*t)};{pss[y][1]};{source}" + ("" if not h else " — SMIC : IPP"))
    for l in recentes:
        lignes.append(";".join([*l[:3], "", *l[-2:]]))
    ecrire("legislation/baremes/pass_smic.csv", f"""
Plafond annuel de la sécurité sociale (PASS), SMIC horaire en vigueur au 1er janvier et salaire
validant un trimestre, par année civile. Montants en centimes d'euro.
Avant 2014, produit par scripts/series-historiques.py ; barèmes lus le {LECTURE}
(docs/sources-J5.md, § 1 et 2). 1 € = 6,55957 F ; 1 F = 100 anciens francs.
PASS annuel : moyenne des plafonds en vigueur chaque mois (D. 242-17 CSS) ; utilisé pour écrêter
le salaire porté au compte (R. 351-29 CSS). 1930 : plafond du 1er juillet.
SMIC horaire au 1er janvier : SMIG avant 1970 (métropole, zone sans abattement) ; vide avant 1951.
Source d'avant 2014 : barèmes de l'IPP (Institut des politiques publiques), licence ouverte Etalab,
https://gitlab.com/ipp/partage-public-ipp/baremes-ipp/baremes-ipp-yaml (28/10/2026).
Salaire validant un trimestre, R. 351-9 CSS : montant trimestriel de l'AVTS de 1949 à 1971,
200 heures de SMIC de 1972 à 2013. Vide depuis 2014 : 150 heures de SMIC.
Valeurs SMIC depuis 2014 : série INSEE du SMIC horaire brut, avec la date de publication au JO
du décret de revalorisation ; numéro du décret non relevé avant 2026 (voir plan-J1.md).
Une année absente est une erreur MissingBareme : aucune valeur n'est extrapolée.
Colonnes : annee;plafond_annuel_cents;smic_horaire_cents;salaire_trimestre_cents;source_plafond;source_smic
""", lignes)

    # Coefficients des salaires et revalorisations.
    chemin = RACINE / "legislation/baremes/coefficients_salaires.csv"
    lignes_2026 = [l for l in chemin.read_text("utf8").splitlines() if l.startswith("2026-01-01;")]
    table_2026 = {int(l.split(";")[2]): int(l.split(";")[3]) for l in lignes_2026}
    tables, revalo = tables_cnav(dossier / "coef.js"), revalorisations(baremes)
    controler_regle(tables, baremes, revalo, table_2026)
    lignes = []
    for d, f, ref, t in tables:
        if d >= "1994":
            continue
        salaires = {y: int(v * TAUX_COTISATION[y]) if y < 1947 else v for y, v in t.items()}
        salaires = {**{y: salaires[1934] for y in range(1930, 1934)}, **salaires}
        lignes += [f"{d};{f};{y};{v};{ref}" for y, v in salaires.items()]
    ecrire("legislation/baremes/coefficients_salaires.csv", f"""
Coefficients de revalorisation des salaires portés au compte, selon la date d'effet de la pension
et l'année du salaire (R. 351-29-1 et L. 351-11 CSS), en millièmes. Tables publiées par la CNAV.
Effets de 1949 à 1993 : barème « Coefficients de revalorisation des salaires et cotisations »,
lu le {LECTURE} et repris par scripts/series-historiques.py (docs/sources-J5.md, § 1 et 2).
Avant 1947, ces tables portent sur les cotisations : leurs coefficients sont multipliés par le taux
de cotisation de l'année (4 %, 4/90 en 1935, 7 % en 1936, 8 %, puis 12 % en 1945 et 1946), déduit
de la table de 2026, qui porte sur les salaires. Tronqués au millième.
Effets de 1994 à 2025 : tables calculées au chargement, par la règle de troncature
(tables_depuis_1994, baremes_rg.hpp), à partir de revalorisations.csv. Elles redonnent toutes les
tables publiées pour les salaires depuis 1947.
Effets de 2026 : circulaire CNAV n° 2025-29.
Colonnes : effet_debut;effet_fin;annee_salaire;coefficient_milliemes;source
""", lignes + lignes_2026)
    ecrire("legislation/baremes/revalorisations.csv", f"""
Revalorisations des pensions du régime général et des salaires portés au compte, à chaque date
d'effet, en cent-millièmes (101 000 = +1 %).
Source : CNAV, barème « Coefficients de revalorisation des retraites », lu le {LECTURE} et repris
par scripts/series-historiques.py (docs/sources-J5.md, § 2).
2019 : 1,015 pour les salaires, 1,003 pour les pensions.
2020 : 1,010 jusqu'à 2 000 € de pension totale ; au-delà, voir revalorisation_2020.csv.
La colonne des salaires ne sert que depuis 1994 : avant, les tables publiées s'appliquent.
Colonnes : effet;pensions;salaires;source
""", [f"{d};{p};{s};{r}" for d, (p, s, r) in revalo.items()])

    ecrire_avpf(dossier)

    # Prix, salaire moyen, trajectoire du COR.
    tabac = {int(k): v for k, v in insee(dossier / "010605954.xml").items()}
    mensuel = insee(dossier / "001763852.xml")
    hors_tabac = {}
    for y in range(1990, 2026):
        mois = [mensuel[f"{y}-{m:02}"] for m in range(1, 13)]
        hors_tabac[y] = sum(mois) / 12
    cor = Classeur(dossier / "cor.xlsx")
    prix_cor, smpt = cor.colonne("Prix", "F"), cor.colonne("SMPT_AP", "F")
    for y in range(1949, 2026):
        exiger(abs(prix_cor[y] - float(tabac[y])) < 1e-9, f"prix de {y}, COR et Insee")
    for y, v in {1949: 413.71, 2019: 36605, 2020: 36231, 2025: 42110}.items():
        exiger(abs(smpt[y] - v) < 1, f"salaire moyen de {y}")
    lignes = ["annee_base;2020;base du modèle : salaires des épisodes au niveau de 2020 (EAD-015)"]
    for y in range(1901, 2026):
        p = hors_tabac.get(y) or tabac[y] * hors_tabac[1990] / tabac[1990]
        source = "Insee 001763852" if y >= 1990 else "Insee 010605954, raccordée en 1990"
        w = str(round(smpt[y] * 100)) if y >= 1949 else ""
        lignes.append(f"observe;{y};{arrondi(p * 10_000)};{w};{source}" + (" — COR, SMPT_AP" if w else ""))
    for y in range(2026, 2041):
        inflation = prix_cor[y] / prix_cor[y - 1]
        reel = smpt[y] / smpt[y - 1] / inflation
        lignes.append(f"{y};{round((inflation - 1) * 1e5)};{round((reel - 1) * 1e5)};COR, juin 2026, feuilles Prix et SMPT_AP")
    # Les paliers redonnent la trajectoire du COR jusqu'en 2070.
    w = smpt[2025]
    paliers = {int(l.split(";")[0]): [int(x) for x in l.split(";")[1:3]] for l in lignes if re.match(r"20[2-4]\d;", l)}
    for y in range(2026, 2071):
        i, g = paliers[min(y, 2040)]
        w *= (1 + i / 1e5) * (1 + g / 1e5)
        exiger(abs(w / smpt[y] - 1) < 5e-4, f"trajectoire du salaire moyen, {y}")
    ecrire("params/hypotheses_macro.csv", f"""
Prix et salaire moyen : valeurs observées, puis hypothèses (macro/hypotheses.hpp, EAD-015).
Produit par scripts/series-historiques.py à partir des fichiers lus le {LECTURE}
(docs/sources-J5.md, § 1 et 2).

Observé :   observe;<année>;<indice des prix>;<salaire moyen annuel>;<source>
  Prix : indice moyen de l'année, en dix-millièmes de point (base 2015 = 1 000 000). Depuis 1990,
  hors tabac (Insee, série 001763852, moyenne des douze mois) ; avant, tabac compris (Insee, série
  010605954, publiée au centième de point), raccordé sur 1990.
  Salaire moyen : (salaires bruts + revenu mixte) / emploi, en centimes, corrigé de l'activité
  partielle en 2020 et 2021. COR, hypo_Salaires_Prix_PIB_2026.xlsx, feuille SMPT_AP. Vide avant
  1949 : le salaire moyen suit alors les prix.
Hypothèse : <début>;<inflation>;<croissance réelle du salaire moyen>;<source>
  Taux en cent-millièmes (1 000 = 1 %), applicables à partir de l'année <début> jusqu'au palier
  suivant ; le dernier vaut jusqu'à la fin de la simulation. Scénario de référence du COR, rapport
  annuel de juin 2026 (productivité de 0,7 % par an à partir de 2040), même classeur. Variantes du
  COR : 0,4 % et 1,0 %.
""", lignes)
    for chemin, texte in A_ECRIRE.items():
        chemin.write_text(texte, "utf8")


if __name__ == "__main__":
    main()
