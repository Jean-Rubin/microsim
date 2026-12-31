#!/usr/bin/env bash
# Mesures du backend Catala (tâche 12) : docs/mesures-catala-J1.md.
#
#   scripts/bench-catala.sh [étape…]     (sans argument : toutes, dans l'ordre)
#
# Étapes :
#   env        relevé de l'environnement (matériel, système, compilateur, options)
#   build      presets release, bench-patch, bench-count, profile
#   bench      bancs mono-thread, épinglés sur un vCPU, 20 répétitions entrelacées
#   threads    N threads, avec le verrou (release) et le runtime corrigé (bench-patch)
#   procs      N processus mono-thread simultanés (débit agrégé)
#   count      allocations par ligne (bench-count, décomptes exacts)
#   sim        simulation complète à 10⁵ personnes, 1 et 6 threads (et 22 pour mémoire)
#   perf       profil perf (cpu-clock) de la simulation à 10⁵, ventilé par catégorie
#   callgrind  décompte d'instructions à 10⁴ (2020-2030), ventilé de même
#   liqperf    profil perf du banc de liquidation, ventilé par sous-champ (SamRg…)
#   borne      borne native : DecoteRg et SamRg contre leur réécriture en int64
#   mur        contrôle du débit multi-thread par la durée murale du processus
#   natif      backend natif (liquidation native) contre Catala : bancs et simulation
#   paralleles appels législatifs par tranches entre threads et fréquence de
#              catala_free_all par famille : bancs et simulation (§ 20)
#
#   j2         clôture du J2 : simulation native (1 et 6 threads) et Catala, avec la
#              réversion et les trimestres pour enfants (docs/mesures-catala-J2.md)
#   j3         clôture du J3 : les mêmes simulations, avec l'Agirc-Arrco, le minimum et
#              l'ASPA, puis HasardCale à part et un profil perf (docs/mesures-catala-J3.md)
#   j4         clôture du J4 : les mêmes mesures que j3, puis la réforme du traitement de
#              référence de la fonction publique (docs/mesures-catala-J4.md)
#   j4bis      clôture du J4 bis : les mêmes mesures que j3, puis les anciennes règles du
#              cumul maintenues après 2027 (docs/mesures-catala-J4bis.md)
#
# Données brutes : docs/mesures-catala-J1/, ou MICROSIM_BENCH_OUT (les étapes j2, j3, j4
# et j4bis écrivent toujours dans docs/mesures-catala-J2/, -J3/, -J4/ et -J4bis/). Conditions
# à respecter (WSL2) :
# secteur branché, mode Windows « Performances optimales », autres applications
# fermées ; consigner le mode dans MICROSIM_POWER_MODE (relevé par l'étape env).
set -euo pipefail

cd "$(dirname "$0")/.."
OUT=${MICROSIM_BENCH_OUT:-docs/mesures-catala-J1}
mkdir -p "$OUT"

REPS=${MICROSIM_BENCH_REPS:-20}
PIN_CPU=${MICROSIM_BENCH_CPU:-2}
SIM_REPS=${MICROSIM_SIM_REPS:-5}
SIM_HOUSEHOLDS=${MICROSIM_SIM_HOUSEHOLDS:-43000}
# Le lanceur /usr/bin/perf d'Ubuntu refuse un noyau qu'il ne connaît pas (WSL2) :
# on appelle directement le binaire de linux-tools-generic.
PERF=${PERF:-$(ls -d /usr/lib/linux-tools/*/perf 2>/dev/null | tail -1)}
COMMON=(--benchmark_repetitions="$REPS" --benchmark_enable_random_interleaving=true
        --benchmark_min_time=0.2s --benchmark_out_format=json)

step_env() {
  local f="$OUT/environnement.txt"
  {
    echo "date : $(date -u +%Y-%m-%dT%H:%M:%SZ)"
    echo "commit : $(git rev-parse HEAD)$(git diff --quiet || echo ' (modifications non commitées)')"
    echo "processeur : $(lscpu | sed -n 's/^Model name: *//p')"
    echo "vCPU : $(nproc) ; $(lscpu | grep -E '^(Thread|Core)' | tr -s ' ' | paste -sd ';')"
    echo "hyperviseur : $(lscpu | sed -n 's/^Hypervisor vendor: *//p')"
    echo "mémoire : $(free -h | awk '/^Mem/ {print $2}')"
    echo "noyau : $(uname -r)"
    if command -v wsl.exe >/dev/null; then
      echo "WSL : $(wsl.exe --version 2>/dev/null | tr -d '\0\r' | head -2 | paste -sd ';')"
    fi
    echo "cpufreq visible : $([ -d /sys/devices/system/cpu/cpu0/cpufreq ] && echo oui || echo non)"
    echo "drapeaux TSC : $(grep -o -w -E 'constant_tsc|nonstop_tsc|tsc_known_freq' /proc/cpuinfo | sort -u | paste -sd ' ')"
    echo "alimentation : schéma $(timeout 20 powercfg.exe /getactivescheme 2>/dev/null | tr -d '\r' | grep -o '([^)]*)' | tr -d '()') ; batterie (2 = secteur) : $(timeout 30 powershell.exe -NoProfile -Command '(Get-CimInstance Win32_Battery).BatteryStatus' 2>/dev/null | tr -d '\r') ; mode déclaré : ${MICROSIM_POWER_MODE:-non déclaré}"
    echo "compilateur : $(c++ --version | head -1)"
    echo "options (release) : $(grep -E '^CMAKE_CXX_FLAGS(_RELEASE)?:' build/release/CMakeCache.txt | paste -sd ' ')"
    echo "Catala : $(grep -m1 'set(MICROSIM_CATALA_VERSION' cmake/catala.cmake)"
    echo "GMP : $(grep -h -E '^#define __GNU_MP_VERSION(_MINOR|_PATCHLEVEL)? ' /usr/include/x86_64-linux-gnu/gmp.h | awk '{print $3}' | paste -sd .)"
    echo "Google Benchmark : $(grep -A2 'FetchContent_Declare(benchmark' cmake/deps.cmake | grep -o 'v[0-9.]*')"
    echo "perf : $([ -n "$PERF" ] && "$PERF" --version 2>&1 | head -1 || echo absent) ; événements matériels : $("$PERF" stat -e cycles true 2>&1 | grep -q "not supported" && echo non || echo oui)"
    echo "valgrind : $(command -v valgrind >/dev/null && valgrind --version || echo absent)"
  } | tee "$f"
}

step_build() {
  for p in release bench-patch bench-count profile; do
    cmake --preset "$p" >/dev/null
    cmake --build --preset "$p" --target microsim_bench microsim_sim_profile
  done
}

step_bench() {
  # Mono-thread, épinglé : tout sauf le passage à N threads.
  taskset -c "$PIN_CPU" build/release/bench/microsim_bench "${COMMON[@]}" \
    --benchmark_filter=-Liquidation_threads --benchmark_out="$OUT/bench-release.json"
}

step_threads() {
  for b in release bench-patch; do
    "build/$b/bench/microsim_bench" --benchmark_repetitions=10 --benchmark_min_time=0.5s \
      --benchmark_out_format=json --benchmark_filter=Liquidation_threads \
      --benchmark_out="$OUT/threads-$b.json"
  done
}

step_procs() {
  local f="$OUT/processus.txt"
  : > "$f"
  for n in 1 2 4 6 8 12 16 22; do
    local dir
    dir=$(mktemp -d)
    for ((k = 0; k < n; k++)); do
      build/release/bench/microsim_bench --benchmark_filter='^BM_Liquidation/1024$' \
        --benchmark_min_time=5s --benchmark_out_format=json --benchmark_out="$dir/$k.json" >/dev/null 2>&1 &
    done
    wait
    python3 -c '
import json, sys, glob
r = [json.load(open(f))["benchmarks"][0]["items_per_second"] for f in glob.glob(sys.argv[2] + "/*.json")]
print(f"{sys.argv[1]} processus : débit agrégé {sum(r):.0f} lignes/s ; par processus min {min(r):.0f} max {max(r):.0f}")
' "$n" "$dir" | tee -a "$f"
    rm -rf "$dir"
  done
}

step_count() {
  build/bench-count/bench/microsim_bench --benchmark_min_time=1x --benchmark_out_format=json \
    --benchmark_filter=-Liquidation_threads --benchmark_out="$OUT/allocations.json"
}

step_sim() {
  for t in 1 6; do
    build/release/bench/microsim_sim_profile --households "$SIM_HOUSEHOLDS" --threads "$t" \
      --repetitions "$SIM_REPS" --json "$OUT/sim-1e5-threads$t.json"
  done
  build/release/bench/microsim_sim_profile --households "$SIM_HOUSEHOLDS" --threads 22 \
    --repetitions 1 --json "$OUT/sim-1e5-threads22.json"
  # Surcoût des pointeurs de cadre (preset profile) : même simulation, une fois.
  build/profile/bench/microsim_sim_profile --households "$SIM_HOUSEHOLDS" --threads 1 \
    --repetitions 1 --json "$OUT/sim-1e5-profile.json"
}

step_perf() {
  local backend=${1:-catala} data
  data=$(mktemp --suffix=.perf.data)
  # perf_event_paranoid = 2 sous WSL2 : événement et piles en espace utilisateur seulement.
  "$PERF" record -e cpu-clock:u -F 999 --call-graph fp --user-callchains -o "$data" -- \
    build/profile/bench/microsim_sim_profile --households "$SIM_HOUSEHOLDS" --threads 1 --repetitions 1 \
    --backend "$backend" --json /dev/null
  "$PERF" script -i "$data" -F ip,sym,dso 2>/dev/null |
    python3 scripts/perf-buckets.py --lib build/profile/libmicrosim_catala_c.a \
      --lib build/profile/libmicrosim_legislation.a | tee "$OUT/perf.txt"
  rm -f "$data"
}

step_callgrind() {
  local d
  d=$(mktemp -d)
  valgrind --tool=callgrind --callgrind-out-file="$d/cg.out" \
    build/profile/bench/microsim_sim_profile --households 4300 --last-year 2030 --threads 1 --json /dev/null
  # Pas d'échantillonnage : chaque instruction est comptée. On reconstruit des
  # « piles » à partir des coûts inclusifs de callgrind_annotate --inclusive.
  # Les 400 premières lignes suffisent (fonctions triées par coût inclusif).
  # (Fichier intermédiaire : sous pipefail, `| head` ferait échouer l'étape par SIGPIPE.)
  callgrind_annotate --inclusive=yes --threshold=100 "$d/cg.out" > "$d/annotate.txt"
  head -n 400 "$d/annotate.txt" > "$OUT/callgrind.txt"
  rm -rf "$d"
}

step_liqperf() {
  local data
  data=$(mktemp --suffix=.perf.data)
  taskset -c "$PIN_CPU" "$PERF" record -e cpu-clock:u -F 1999 --call-graph fp --user-callchains -o "$data" -- \
    build/profile/bench/microsim_bench '--benchmark_filter=^BM_Liquidation/1024$' --benchmark_min_time=10s
  "$PERF" script -i "$data" -F ip,sym 2>/dev/null | python3 scripts/perf-liquidation.py | tee "$OUT/liquidation-perf.txt"
  rm -f "$data"
}

step_borne() {
  taskset -c "$PIN_CPU" build/release/bench/microsim_bench "${COMMON[@]}" \
    '--benchmark_filter=^BM_(Sam|Decote)_etape' --benchmark_out="$OUT/borne-native.json"
}

# Google Benchmark divise les lignes par la moyenne des temps réels des threads :
# avec un verrou non équitable, les threads finissent l'un après l'autre et le
# débit affiché est surestimé. La différence de durée murale entre 120 et 20
# itérations fixées par thread donne le vrai débit (préparation des données exclue).
step_mur() {
  local f="$OUT/threads-controle-mur.csv"
  echo "build,threads,iterations,mur_s,affiche" > "$f"
  for b in release bench-patch; do
    for t in 6 22; do
      for it in 20 120; do
        local s e r
        s=$(date +%s.%N)
        r=$("build/$b/bench/microsim_bench" "--benchmark_filter=^BM_Liquidation_threads/real_time/threads:$t\$" \
              --benchmark_min_time="${it}x" 2>/dev/null | grep -o 'items_per_second=[^ ]*' | cut -d= -f2)
        e=$(date +%s.%N)
        echo "$b,$t,$it,$(echo "$e - $s" | bc),$r" | tee -a "$f"
      done
    done
  done
  python3 -c '
import csv, sys
rows = list(csv.DictReader(open(sys.argv[1])))
for b in ("release", "bench-patch"):
    for t in ("6", "22"):
        m = {r["iterations"]: float(r["mur_s"]) for r in rows if r["build"] == b and r["threads"] == t}
        lignes = 100 * int(t) * 256
        print(f"{b}, {t} threads : {lignes / (m["120"] - m["20"]):.0f} lignes/s réelles")
' "$f"
}

# Backend natif (décision de la tâche 12) : liquidation native contre Catala,
# au banc (mêmes lots, entrelacés) et en simulation complète ; Catala relancé
# dans la même séance pour un rapport mesuré dans les mêmes conditions.
step_natif() {
  taskset -c "$PIN_CPU" build/release/bench/microsim_bench "${COMMON[@]}" \
    '--benchmark_filter=^BM_Liquidation(_natif)?/(1|64|1024|10000)$|^BM_Liquidation_classe' \
    --benchmark_out="$OUT/natif-liquidation.json"
  for t in 1 6; do
    build/release/bench/microsim_sim_profile --backend native --households "$SIM_HOUSEHOLDS" --threads "$t" \
      --repetitions "$SIM_REPS" --json "$OUT/natif-sim-1e5-threads$t.json"
  done
  build/release/bench/microsim_sim_profile --backend catala --households "$SIM_HOUSEHOLDS" --threads 1 \
    --repetitions 3 --json "$OUT/natif-sim-1e5-catala-controle.json"
}

# Appels législatifs répartis entre threads (lots_rg.cpp) et kRowsPerFree par
# famille (catala_glue.hpp) : mêmes simulations que l'étape natif, fichiers
# distincts pour garder les données brutes de la mesure précédente.
step_paralleles() {
  taskset -c "$PIN_CPU" build/release/bench/microsim_bench "${COMMON[@]}" \
    '--benchmark_filter=^BM_(Acquisition|Liquidation)_free/' \
    --benchmark_out="$OUT/paralleles-free.json"
  for t in 1 6; do
    build/release/bench/microsim_sim_profile --backend native --households "$SIM_HOUSEHOLDS" --threads "$t" \
      --repetitions "$SIM_REPS" --json "$OUT/paralleles-sim-1e5-threads$t.json"
  done
  build/release/bench/microsim_sim_profile --backend catala --households "$SIM_HOUSEHOLDS" --threads 1 \
    --repetitions 3 --json "$OUT/paralleles-sim-1e5-catala-controle.json"
}

# Clôture d'un jalon : part de chaque famille dans la simulation complète.
#   simulations_de_cloture <dossier de sortie>
simulations_de_cloture() {
  OUT=$1
  mkdir -p "$OUT"
  step_env
  for t in 1 6; do
    build/release/bench/microsim_sim_profile --backend native --households "$SIM_HOUSEHOLDS" --threads "$t" \
      --repetitions "$SIM_REPS" --json "$OUT/sim-1e5-native-threads$t.json"
  done
  build/release/bench/microsim_sim_profile --backend catala --households "$SIM_HOUSEHOLDS" --threads 1 \
    --repetitions 3 --json "$OUT/sim-1e5-catala-threads1.json"
}

# Clôture du J2 : familles ajoutées, enfants et réversion.
step_j2() { simulations_de_cloture docs/mesures-catala-J2; }

# Clôture depuis le J3 : HasardCale à part (le garde-fou porte sur TauxPlein, le module de
# la référence), puis un profil perf.
#   cloture_complete <dossier de sortie>
cloture_complete() {
  simulations_de_cloture "$1"
  local d
  d=$(mktemp -d)
  printf 'extends = "%s"\nname = "hasard_cale"\n\n[departure]\nmodule = "hasard_cale"\n' \
    "$PWD/scenarios/reference.toml" > "$d/hasard_cale.toml"
  build/release/bench/microsim_sim_profile --scenario "$d/hasard_cale.toml" --backend native \
    --households "$SIM_HOUSEHOLDS" --threads 1 --repetitions 3 --json "$OUT/sim-1e5-hasard-cale-threads1.json"
  rm -rf "$d"
  # Critère D (part de l'adaptateur), famille par famille : preset profile, rejeu compris.
  cmake --preset profile >/dev/null
  cmake --build --preset profile --target microsim_sim_profile
  step_perf native
}

# Clôture du J3 : familles ajoutées, Agirc-Arrco, minimum et ASPA.
step_j3() { cloture_complete docs/mesures-catala-J3; }

# Clôture du J4 : familles ajoutées, fonction publique et RAFP. La liquidation publique ne lit
# le traitement de chaque année que sous la réforme du traitement de référence : à part.
step_j4() {
  cloture_complete docs/mesures-catala-J4
  build/release/bench/microsim_sim_profile --scenario scenarios/fp_traitement_reference.toml --backend native \
    --households "$SIM_HOUSEHOLDS" --threads 1 --repetitions 3 --json "$OUT/sim-1e5-fp-traitement-threads1.json"
  build/release/bench/microsim_sim_profile --scenario scenarios/fp_traitement_reference.toml --backend catala \
    --households "$SIM_HOUSEHOLDS" --threads 1 --repetitions 1 --json "$OUT/sim-1e5-fp-traitement-catala-threads1.json"
}

# Clôture du J4 bis : familles ajoutées, cumul, seconde pension et retraite progressive, et les
# carrières longues dans les liquidations. Le contrefactuel du jalon change le nombre de lignes de
# ces familles (plus de cumuls intégraux, donc de secondes pensions) : à part.
step_j4bis() {
  cloture_complete docs/mesures-catala-J4bis
  build/release/bench/microsim_sim_profile --scenario scenarios/cumul_anciennes_regles.toml --backend native \
    --households "$SIM_HOUSEHOLDS" --threads 1 --repetitions 3 --json "$OUT/sim-1e5-cumul-anciennes-threads1.json"
}

steps=("$@")
if [ ${#steps[@]} -eq 0 ]; then
  steps=(env build bench threads procs count sim perf callgrind liqperf borne mur)
fi
for s in "${steps[@]}"; do
  echo "=== $s ==="
  "step_$s"
done
