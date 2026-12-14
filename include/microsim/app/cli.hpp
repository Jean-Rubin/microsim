#pragma once

// Commande microsim (SPEC.md § 10, tâche 10) :
//
//   microsim run <scenario.toml> [--out DIR] [--threads N] [--set clé=valeur]...
//   microsim resolve <scenario.toml> [--set clé=valeur]...
//   microsim schema
//   microsim --version | --help
//
// Codes de retour (ExitCode) : distincts pour une erreur de scénario, de
// simulation et d'écriture.

#include <iosfwd>
#include <span>
#include <string>

namespace microsim::app {

enum class ExitCode : int {
    Ok = 0,
    Usage = 1,       ///< arguments de la ligne de commande
    Scenario = 2,    ///< tout ce qui est détecté avant de simuler : TOML, schéma, --set, fichiers d'entrée, paramètres
    Simulation = 3,  ///< génération, rejeu des droits, année en échec
    Write = 4,       ///< dossier d'exécution, Parquet, manifeste
};

/// Exécute la commande ; `args` sans le nom du programme.
[[nodiscard]] int main(std::span<const std::string> args, std::ostream& out, std::ostream& err);

}  // namespace microsim::app
