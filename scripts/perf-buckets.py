#!/usr/bin/env python3
"""Ventile les échantillons perf d'une simulation par catégorie (tâche 12).

Entrée (stdin) : `perf script -F ip,sym,dso` d'un enregistrement avec piles
(`perf record --call-graph fp`). Chaque échantillon est un bloc de lignes
« adresse symbole (dso) », la feuille en premier, séparé du suivant par une
ligne vide.

Catégories de la feuille, pour les échantillons « dans la législation »
(un cadre detail::run_rows dans la pile) :
  - catala_genere : fonctions des modules générés (Rg_*.o, Aa_*.o, Fp_*.o, Aspa.o) ;
  - catala_stdlib : bibliothèque standard Catala (List_*, Date_*, … .o) ;
  - catala_runtime : catala_runtime.o, dates_calc.o ;
  - gmp : libgmp ;
  - libc : libc (malloc, calloc, free, memset…), appelée par le runtime ;
  - adaptateur : objets de microsim_legislation (catala_glue, catala_backend…) ;
  - autre.
Hors législation : préparation des lots (cadre Lot* ou bilan dans la pile),
puis le reste. La part de l'adaptateur est aussi donnée famille par famille (cadre
CatalaBackend:: ou NativeBackend:: de la pile, tâche 12 du J3). L'appartenance d'un symbole à un objet vient de `nm` sur les
bibliothèques statiques passées par --lib.
"""

import argparse
import collections
import re
import subprocess
import sys


GENERATED = ("Rg_", "Aa_", "Fp_", "Aspa", "Cumul")


def symbols_by_object(libs):
    owner = {}
    for lib in libs:
        out = subprocess.run(["nm", "-A", "-C", "--defined-only", lib], capture_output=True, text=True,
                             check=True).stdout
        for line in out.splitlines():
            # bibliothèque.a:objet.o:adresse type symbole
            m = re.match(r"^[^:]+:([^:]+):\s*[0-9a-f]*\s+\w\s+(.*)$", line)
            if m:
                owner.setdefault(m.group(2), m.group(1))
    return owner


def strip_sym(sym):
    # perf ajoute « +0x… » ; on retire aussi les clones (.isra, .constprop, .part)
    sym = re.sub(r"\+0x[0-9a-f]+$", "", sym)
    return re.sub(r"\.(isra|constprop|part|cold)\.?\d*", "", sym)


def leaf_category(sym, dso, owner):
    if "libgmp" in dso:
        return "gmp"
    if "libc.so" in dso or "libc-" in dso or "ld-linux" in dso:
        return "libc"
    obj = owner.get(sym)
    if obj is None:
        # Fonctions C++ : nm -C donne la signature complète, perf aussi en général.
        for k, v in owner.items():
            if k.startswith(sym + "(") or k == sym:
                obj = v
                break
    if obj is None:
        return "autre"
    if obj.startswith(GENERATED):
        return "catala_genere"
    if obj.startswith(("catala_runtime", "dates_calc")):
        return "catala_runtime"
    if re.match(r"^(List|Date|Decimal|Money|Integer|Period|Duration|MonthYear|Stdlib)_", obj):
        return "catala_stdlib"
    if obj.startswith(("catala_", "native_", "baremes_rg", "baremes_fp")):
        return "adaptateur"
    return "autre"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--lib", action="append", default=[], help="bibliothèque statique (nm)")
    args = ap.parse_args()
    owner = symbols_by_object(args.lib)

    total = 0
    in_leg = collections.Counter()
    out_leg = collections.Counter()
    leaf_rg = collections.Counter()
    by_family = collections.defaultdict(collections.Counter)
    frames = []

    def flush():
        nonlocal total, frames
        if not frames:
            return
        total += 1
        syms = [s for s, _ in frames]
        if any("run_rows" in s for s in syms):
            sym, dso = frames[0]
            cat = leaf_category(sym, dso, owner)
            in_leg[cat] += 1
            family = next((m.group(1) for s in syms if (m := re.search(r"(?:Catala|Native)Backend::(\w+)", s))), "?")
            by_family[family][cat] += 1
            # Fonction générée la plus proche de la feuille (où va le temps de Catala).
            for s, d in frames:
                if owner.get(s, "").startswith(GENERATED):
                    leaf_rg[s] += 1
                    break
        elif any(re.search(r"\bLot[A-Z]\w*::|bilan", s) for s in syms):
            out_leg["preparation_lots"] += 1
        else:
            out_leg["reste"] += 1
        frames = []

    for line in sys.stdin:
        line = line.rstrip("\n")
        if not line.strip():
            flush()
            continue
        m = re.match(r"^\s*[0-9a-f]+\s+(.*?)\s+\((.*)\)\s*$", line)
        if m:
            frames.append((strip_sym(m.group(1)), m.group(2)))
    flush()

    leg = sum(in_leg.values())
    print(f"échantillons : {total}")
    print(f"dans la législation (run_rows dans la pile) : {leg} ({100 * leg / max(total, 1):.1f} %)")
    for cat, n in in_leg.most_common():
        print(f"  {cat:16s} {n:8d}  {100 * n / max(total, 1):5.1f} % du total  {100 * n / max(leg, 1):5.1f} % de la législation")
    for cat, n in out_leg.most_common():
        print(f"{cat:18s} {n:8d}  {100 * n / max(total, 1):5.1f} % du total")
    print("fonctions générées les plus proches de la feuille (part de la législation) :")
    for s, n in leaf_rg.most_common(15):
        print(f"  {100 * n / max(leg, 1):5.1f} %  {s}")
    print("par famille : part du total, puis de la famille passée dans l'adaptateur (avec « autre » : borne haute) :")
    for family, c in sorted(by_family.items(), key=lambda x: -sum(x[1].values())):
        n = sum(c.values())
        print(f"  {family:26s} {n:8d}  {100 * n / max(total, 1):5.1f} %  {100 * c['adaptateur'] / n:5.1f} %"
              f"  ({100 * (c['adaptateur'] + c['autre']) / n:.1f} %)")


if __name__ == "__main__":
    main()
