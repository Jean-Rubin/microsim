#pragma once

// microsim compare (tâche 11) : contrefactuel apparié. Une seule population
// générée et rejouée par réplication, copiée, puis simulée sous la référence et
// sous la réforme, avec les mêmes nombres aléatoires (SPEC.md § 9). Écarts
// appariés par personne dans paired/, tables usuelles avec les lignes des deux
// scénarios (colonne scenario).
//
// Les deux scénarios résolus (--set appliqués aux deux) ne doivent différer que
// par `name` et les leviers de réforme (`legislation.reforme_*.*`) : même graine, même taille, mêmes
// barèmes et hypothèses, donc même rejeu. Sinon : code 2.

#include "microsim/app/run.hpp"

#include <filesystem>
#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

namespace microsim::app {

struct CompareRequest {
    std::filesystem::path reference;
    std::filesystem::path reform;
    std::vector<std::string> sets;  ///< appliqués aux deux scénarios
    std::filesystem::path out_dir = "runs";
    std::optional<int> threads;
};

/// Progression sur `out`, erreurs sur `err`. Même résultat que `run`.
[[nodiscard]] RunResult compare(const CompareRequest& request, std::ostream& out, std::ostream& err);

/// Clés de deux formes canoniques qui diffèrent (présentes d'un seul côté ou de
/// valeurs différentes), dans l'ordre canonique, hors `name` et les leviers de réforme
/// (`legislation.reforme_*.*`).
[[nodiscard]] std::vector<std::string> forbidden_differences(const std::string& canonical_reference,
                                                             const std::string& canonical_reform);

}  // namespace microsim::app
