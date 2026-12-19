#pragma once

// Manifeste d'une exécution (SPEC.md § 10, tâche 10) : manifest.json, écrit en
// dernier dans le dossier d'exécution. Un dossier sans manifeste est une
// exécution interrompue.
//
// Champs (clés triées à l'écriture) :
//   format_version, microsim_version, status ("ok", "simulation_error",
//   "write_error"), error (si status != "ok") ;
//   run        : directory, started_at, finished_at (UTC, ISO 8601),
//                duration_seconds, threads ;
//   scenarios  : [{ name, sha256, short_hash, chain [{path, sha256}], sets,
//                inputs [{key, path, sha256}], seed, replications, households,
//                persons_t0 (par réplication) }] — un pour `run`, deux pour
//                `compare` (référence puis réforme) ;
//   paired     : [] pour `run` ; pour `compare` (tâche 11), une entrée
//                { reference, scenario, persons (somme sur les réplications),
//                diagnostics { none, at_reference_departure, legislation_only,
//                other } : effectifs de divergence_kind, files [chemins] } ;
//   code       : git_commit, git_dirty, git_diff_sha256 (état à la construction) ;
//   toolchain  : compiler_id, compiler_version, build_type, compile_options,
//                catala, gmp, arrow, tomlplusplus, libstdcxx, openmp ;
//   outputs    : [{ path, rows, sha256 }], dans l'ordre d'écriture.
//
// Seuls run.started_at, run.finished_at, run.duration_seconds, run.threads et
// run.directory diffèrent entre deux exécutions identiques (kVolatileRunFields).

#include "microsim/scenario/load.hpp"

#include <toml++/toml.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace microsim::app {

struct OutputFile {
    std::string path;  ///< relatif au dossier d'exécution
    std::uint64_t rows = 0;
    std::string sha256;
};

/// Un scénario simulé et ses effectifs à T0.
struct ManifestScenario {
    const scenario::ResolvedScenario* resolved = nullptr;
    std::vector<std::uint64_t> persons_t0;  ///< par réplication
};

/// Écarts appariés d'une comparaison (tâche 11).
struct ManifestPaired {
    std::string reference;
    std::string scenario;
    std::int64_t persons = 0;
    std::array<std::int64_t, 4> diagnostics{};  ///< indice : DivergenceKind
    std::vector<std::string> files;
};

struct ManifestData {
    std::vector<ManifestScenario> scenarios;
    std::vector<ManifestPaired> paired;
    std::string directory;  ///< nom du dossier d'exécution
    std::string started_at;
    std::string finished_at;
    double duration_seconds = 0.0;
    int threads = 1;
    std::string status = "ok";
    std::string error;
    std::vector<OutputFile> outputs;
};

/// Champs de la table `run` propres à une exécution : exclus des comparaisons.
inline constexpr std::array<std::string_view, 5> kVolatileRunFields{"directory", "started_at", "finished_at",
                                                                    "duration_seconds", "threads"};

[[nodiscard]] toml::table manifest_table(const ManifestData& data);

/// Texte JSON du manifeste (clés triées, déterministe).
[[nodiscard]] std::string manifest_json(const toml::table& manifest);

/// Instant courant, UTC, ISO 8601 à la seconde (2026-12-14T19:42:36Z).
[[nodiscard]] std::string utc_now();

}  // namespace microsim::app
