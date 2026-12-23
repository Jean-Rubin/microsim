#!/usr/bin/env python3
"""Coût de compilation du registre des modules (tâche 4).

Génère un registre synthétique valide de N modules sur K colonnes, puis
chronomètre sa compilation avec les options exactes d'un répertoire de build
(lues dans compile_commands.json, commande de tests/engine/test_registry.cpp).
Trois versions de la même unité de traduction sont chronométrées :
  - « direct » : mêmes tables, mêmes modules, appelés à la main l'un après
    l'autre, sans registre ;
  - « registre » : les mêmes modules dans un Schedule vérifié, exécutés par un
    Scheduler ;
  - « emplacement » : le registre, dont le dernier module devient un
    OneOf<module, jumeau> (J3, tâche 3). Deux combinaisons sont vérifiées.
L'écart entre les deux premières est le coût propre du registre (vérifications et exécuteur). Le corps
des modules, les tables et les vues sont dans les deux.

Registre généré :
  - K colonnes réparties sur 4 tables, toutes initiales ;
  - module i dans l'étape i mod 6 ; il écrit 2 colonnes qui n'ont pas d'autre
    écrivain, et en lit 4 : Reads si leur écrivain tourne plus tôt ou n'existe
    pas, ReadsLagged s'il tourne plus tard, jamais une colonne écrite dans sa
    propre étape ;
  - run() demande une vue sur chaque colonne déclarée ;
  - un Scheduler instancié et run_year appelé.

Usage : scripts/registry-compile-time.py [--build-dir build/dev] [--repeat 3]
                                          [--sizes 4x20,15x100,30x100,60x200]
"""

import argparse
import json
import random
import shlex
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
N_TABLES = 4
N_STAGES = 6
STAGES = ["Transitions", "DatedEvents", "Alignment", "AnnualSummary", "Legislation", "Retirement"]


def generate(n_modules: int, n_columns: int, seed: int = 1, direct: bool = False, slot: bool = False) -> str:
    rng = random.Random(seed)
    out = [
        '#include "microsim/engine/schedule.hpp"',
        '#include "microsim/table/table_set.hpp"',
        "namespace gen {",
        "using namespace microsim;",
    ]
    if n_modules == 0:
        out.append("}")
        return "\n".join(out) + "\n"

    ids = ["PersonId", "HouseholdId", "UnionId", "EpisodeId"]
    for t in range(N_TABLES):
        out.append(f"struct T{t} {{ using row_id = {ids[t]}; }};")
    table_of = [c % N_TABLES for c in range(n_columns)]
    for c in range(n_columns):
        out.append(f"struct C{c} : Column<T{table_of[c]}, Cents> {{}};")
    for t in range(N_TABLES):
        cols = ", ".join(f"C{c}" for c in range(n_columns) if table_of[c] == t)
        out.append(f"using Table{t} = Table<T{t}, {cols}>;")
    tables = ", ".join(f"Table{t}" for t in range(N_TABLES))
    out.append(f"using Store = TableSet<TypeList<{tables}>>;")

    stage_of = [i % N_STAGES for i in range(n_modules)]
    writer = {}  # colonne -> module
    free = list(range(n_columns))
    rng.shuffle(free)
    writes = []
    for i in range(n_modules):
        w = [free.pop() for _ in range(min(2, len(free)))]
        for c in w:
            writer[c] = i
        writes.append(w)

    for i in range(n_modules):
        s = stage_of[i]
        reads, lagged = [], []
        candidates = list(range(n_columns))
        rng.shuffle(candidates)
        for c in candidates:
            if len(reads) + len(lagged) == 4:
                break
            if c in writes[i]:
                continue
            if c not in writer or stage_of[writer[c]] < s:
                reads.append(c)
            elif stage_of[writer[c]] > s:
                lagged.append(c)
        parts = []
        for name, lst in (("Reads", reads), ("ReadsLagged", lagged), ("Writes", writes[i])):
            if lst:
                parts.append(f"{name}<{', '.join(f'C{c}' for c in lst)}>")
        body = [f"(void)v.template read<C{c}>();" for c in reads + lagged]
        body += [f"(void)v.template write<C{c}>();" for c in writes[i]]
        names = [f"M{i}", "Twin"] if slot and i == n_modules - 1 else [f"M{i}"]
        for name in names:
            out.append(
                f"struct {name} {{ using access = Access<{', '.join(parts)}>; "
                f"void run(View<access, Store> v, const YearContext&) const noexcept {{ {' '.join(body)} }} }};"
            )

    steps = []
    for s in range(N_STAGES):
        mods = [
            f"OneOf<M{i}, Twin>" if slot and i == n_modules - 1 else f"M{i}"
            for i in range(n_modules)
            if stage_of[i] == s
        ]
        if mods:
            steps.append(f"Step<Stage::{STAGES[s]}, {', '.join(mods)}>")
    initial = ", ".join(f"C{c}" for c in range(n_columns))
    if direct:
        calls = " ".join(f"M{i}{{}}.run(View<M{i}::access, Store>{{store}}, ctx);" for i in range(n_modules))
        out.append(f"void run(Store& store, const YearContext& ctx) {{ {calls} }}")
    else:
        out.append(f"using S = Schedule<Initial<{initial}>, {', '.join(steps)}>;")
        out.append("static_assert(ValidSchedule<S>);")
        out.append(
            "void run(Store& store, const YearContext& ctx) { const Scheduler<S, Store> s{}; s.run_year(store, ctx); }"
        )
    out.append("}  // namespace gen")
    return "\n".join(out) + "\n"


def compile_command(build_dir: Path) -> list[str]:
    db = json.loads((build_dir / "compile_commands.json").read_text())
    for entry in db:
        if entry["file"].endswith("tests/engine/test_registry.cpp"):
            args = shlex.split(entry["command"])
            break
    else:
        sys.exit(f"test_registry.cpp absent de {build_dir}/compile_commands.json")
    # On retire ccache, la sortie, les dépendances et le fichier source.
    cleaned, skip = [], False
    for a in args:
        if skip:
            skip = False
            continue
        if a.endswith("ccache"):
            continue
        if a in ("-o", "-MT", "-MF", "-c"):
            skip = True
            continue
        if a == "-MD":
            continue
        cleaned.append(a)
    return cleaned + ["-o", "/dev/null", "-c"]


def time_compile(cmd: list[str], source: Path, repeat: int) -> float:
    best = float("inf")
    for _ in range(repeat):
        t0 = time.perf_counter()
        r = subprocess.run(cmd + [str(source)], capture_output=True, text=True, cwd=ROOT)
        dt = time.perf_counter() - t0
        if r.returncode != 0:
            sys.exit(f"échec de compilation :\n{r.stderr[:4000]}")
        best = min(best, dt)
    return best


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--build-dir", default="build/dev")
    ap.add_argument("--repeat", type=int, default=5)
    ap.add_argument("--sizes", default="4x20,15x100,30x100,60x100,30x200,60x200")
    args = ap.parse_args()

    cmd = compile_command(ROOT / args.build_dir)
    sizes = [tuple(int(x) for x in s.split("x")) for s in args.sizes.split(",")]
    print(f"compilateur : {cmd[0]} ; build : {args.build_dir} ; meilleur de {args.repeat} essais")
    print("modules  colonnes  déclarations  direct (s)  registre (s)  écart (s)  emplacement (s)")
    with tempfile.TemporaryDirectory() as tmp:
        for n, k in sizes:
            times = []
            for version in ("direct", "registre", "emplacement"):
                src = Path(tmp) / f"gen_{n}_{k}_{version}.cpp"
                src.write_text(generate(n, k, direct=version == "direct", slot=version == "emplacement"))
                times.append(time_compile(cmd, src, args.repeat))
            decls = 6 * n  # au plus 4 lectures et 2 écritures par module
            print(f"{n:7d}  {k:8d}  {decls:12d}  {times[0]:10.2f}  {times[1]:12.2f}  {times[1] - times[0]:9.2f}  {times[2]:15.2f}")


if __name__ == "__main__":
    main()
