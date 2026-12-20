#!/usr/bin/env python3
"""Tableaux des mesures du backend Catala (tâche 12) à partir des JSON bruts.

  scripts/bench-tables.py bench docs/mesures-catala-J1/bench-release.json
  scripts/bench-tables.py threads docs/mesures-catala-J1/threads-release.json [autre.json]
  scripts/bench-tables.py count docs/mesures-catala-J1/allocations.json
  scripts/bench-tables.py sim docs/mesures-catala-J1/sim-1e5-threads1.json

Pour chaque banc : médiane, écart absolu médian (MAD) et coefficient de
variation (CV = écart type / moyenne) du coût par ligne sur les répétitions,
minimum et maximum. Un CV > 5 % est marqué « ⚠ ».
"""

import collections
import json
import statistics
import sys


def per_row(path):
    """Coût par ligne (s) de chaque répétition, par banc."""
    data = json.load(open(path))
    runs = collections.OrderedDict()
    for b in data["benchmarks"]:
        if b.get("run_type") != "iteration" or b.get("error_occurred") or b.get("skipped"):
            continue
        runs.setdefault(b["run_name"], []).append(b)
    return data.get("context", {}), runs


def fmt_time(s):
    if s >= 1e-3:
        return f"{s * 1e3:.2f} ms"
    if s >= 1e-6:
        return f"{s * 1e6:.2f} µs"
    return f"{s * 1e9:.1f} ns"


def stats(values):
    med = statistics.median(values)
    mad = statistics.median(abs(v - med) for v in values)
    cv = statistics.pstdev(values) / statistics.mean(values) if len(values) > 1 else 0.0
    return med, mad, cv, min(values), max(values)


def table_bench(path):
    ctx, runs = per_row(path)
    print(f"<!-- {path} ; {ctx.get('date', '')} ; {ctx.get('num_cpus', '')} CPU ; "
          f"build {ctx.get('library_build_type', '')} -->")
    print("| Banc | n | médiane / ligne | MAD | CV | min | max |")
    print("| :- | -: | -: | -: | -: | -: | -: |")
    for name, rs in runs.items():
        v = [r["s_par_ligne"] for r in rs]
        med, mad, cv, lo, hi = stats(v)
        warn = " ⚠" if cv > 0.05 else ""
        print(f"| `{name}` | {len(v)} | {fmt_time(med)} | {fmt_time(mad)} | {100 * cv:.1f} %{warn} | "
              f"{fmt_time(lo)} | {fmt_time(hi)} |")


def table_threads(paths):
    print("| Construction | Threads | débit médian (lignes/s) | efficacité | CV |")
    print("| :- | -: | -: | -: | -: |")
    for path in paths:
        _, runs = per_row(path)
        base = None
        rows = []
        for name, rs in runs.items():
            t = rs[0]["threads"]
            v = [r["items_per_second"] for r in rs]
            med, _, cv, _, _ = stats(v)
            rows.append((t, med, cv))
        rows.sort()
        base = rows[0][1]
        for t, med, cv in rows:
            print(f"| {path.split('/')[-1]} | {t} | {med:,.0f} | {med / (base * t):.2f} | {100 * cv:.1f} % |"
                  .replace(",", " "))


def table_count(path):
    _, runs = per_row(path)
    print("| Banc | appels à catala_malloc / ligne | octets / ligne | blocs de 16 Kio / ligne |")
    print("| :- | -: | -: | -: |")
    for name, rs in runs.items():
        r = rs[0]
        if "malloc_par_ligne" not in r:
            continue
        print(f"| `{name}` | {r['malloc_par_ligne']:.1f} | {r['octets_par_ligne']:.0f} | {r['blocs_par_ligne']:.4f} |")


def table_sim(path):
    d = json.load(open(path))
    callers, families = d["callers"], d["families"]
    reps = d["repetitions"]
    print(f"<!-- {path} : {d['households']} foyers, {d['threads']} thread(s), {len(reps)} répétition(s) -->")
    sim = [r["simulate_s"] for r in reps]
    leg = [sum(r["legislation_s"][1]) + sum(r["legislation_s"][2]) for r in reps]
    share = [l / s for l, s in zip(leg, sim)]
    replay = [r["replay_s"] for r in reps]
    leg_replay = [sum(r["legislation_s"][0]) for r in reps]
    print(f"personnes à T0 : {reps[0]['persons_t0']} ; en fin : {reps[0]['persons_end']}")
    print(f"simulation : médiane {statistics.median(sim):.2f} s (min {min(sim):.2f}, max {max(sim):.2f})")
    print(f"législation dans la simulation : médiane {statistics.median(leg):.2f} s ; "
          f"part p : médiane {100 * statistics.median(share):.1f} % (min {100 * min(share):.1f}, "
          f"max {100 * max(share):.1f})")
    print(f"rejeu : médiane {statistics.median(replay):.2f} s ; législation {statistics.median(leg_replay):.2f} s "
          f"({100 * statistics.median(l / r for l, r in zip(leg_replay, replay)):.1f} %)")
    print()
    print("| Appelant | Famille | temps médian (s) | lots | lignes | µs / ligne |")
    print("| :- | :- | -: | -: | -: | -: |")
    for c, cn in enumerate(callers):
        for f, fn in enumerate(families):
            t = statistics.median(r["legislation_s"][c][f] for r in reps)
            rows = reps[0]["legislation_rows"][c][f]
            if rows == 0:
                continue
            print(f"| {cn} | {fn} | {t:.3f} | {reps[0]['legislation_batches'][c][f]} | {rows} | "
                  f"{1e6 * t / rows:.2f} |")


def main():
    kind, paths = sys.argv[1], sys.argv[2:]
    if kind == "bench":
        table_bench(paths[0])
    elif kind == "threads":
        table_threads(paths)
    elif kind == "count":
        table_count(paths[0])
    elif kind == "sim":
        table_sim(paths[0])
    else:
        sys.exit(f"type inconnu : {kind}")


if __name__ == "__main__":
    main()
