#pragma once

// microsim run (tâche 10) : charge le scénario, génère et rejoue la population,
// simule chaque réplication, écrit les sorties Parquet et le manifeste dans un
// dossier d'exécution qui n'écrase jamais une exécution précédente.

#include "microsim/app/cli.hpp"
#include "microsim/app/manifest.hpp"

#include <filesystem>
#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

namespace microsim::app {

struct RunRequest {
    std::filesystem::path scenario;
    std::vector<std::string> sets;
    std::filesystem::path out_dir = "runs";
    std::optional<int> threads;  ///< absent : défaut d'OpenMP
};

struct RunResult {
    ExitCode code = ExitCode::Ok;
    std::filesystem::path run_dir;  ///< vide si aucun dossier n'a été créé
    toml::table manifest;           ///< contenu de manifest.json, vide sans dossier
};

/// Progression sur `out`, erreurs sur `err`.
[[nodiscard]] RunResult run(const RunRequest& request, std::ostream& out, std::ostream& err);

}  // namespace microsim::app
