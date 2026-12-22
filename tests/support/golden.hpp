#pragma once

// Sorties de référence de la non-régression (SPEC.md § 12, point 6 ; tâche 1 de J2).
//
// Ce qui est figé dans tests/golden/ : le contenu décodé des fichiers Parquet de
// `microsim run` et de `microsim compare`, en texte, sur les vrais scénarios du
// dépôt réduits à une petite population. Pas les octets Parquet, qui dépendent
// de la version d'Arrow, ni les colonnes flottantes, qui dépendent du dernier
// bit de libm : une ligne `#` les nomme en tête de fichier.
//
// Sans Catch2 : partagé par le test (app/test_golden.cpp), qui ne fait que lire
// tests/golden/, et par la commande de régénération (golden_main.cpp).

#include "microsim/output/table_data.hpp"
#include "microsim/scenario/scenario.hpp"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace microsim::testing {

/// Commande à citer quand la référence ne correspond plus.
inline constexpr std::string_view kRegenCommand = "scripts/regen-golden.sh";

/// Dossiers de tests/golden/ écrits par la régénération.
inline constexpr std::string_view kGoldenRunDir = "run-reference";
inline constexpr std::string_view kGoldenCompareDir = "compare-aod_plus_1an";

/// Une table en texte : lignes `#` pour les colonnes flottantes, en-tête, puis
/// une ligne par ligne de table. Séparateur `;`, dates ISO, libellés des
/// énumérations, champ vide pour une valeur absente. Les colonnes de `omit`
/// sont écartées ; elles doivent exister (erreur sinon).
[[nodiscard]] std::expected<std::string, std::string> golden_text(const output::TableData& table,
                                                                  std::span<const std::string_view> omit = {});

/// Différences ligne à ligne, sans tenir compte des décalages : lignes de
/// `expected` absentes de `actual` (« - ») et lignes de `actual` absentes de
/// `expected` (« + »), avec leur numéro (1-indexé) dans leur texte. Au plus
/// `max_lines` lignes de chaque sorte, puis le total. Vide si les textes sont
/// identiques ; un simple changement d'ordre est signalé.
[[nodiscard]] std::string golden_diff(std::string_view expected, std::string_view actual, std::size_t max_lines = 20);

struct GoldenFile {
    std::string name;  ///< relatif à tests/golden/
    std::string text;
};

/// Lance `run` et `compare` avec ce backend (dossier temporaire, un thread) et
/// rend les tables figées en texte. Erreur si une exécution échoue, ou si elle
/// écrit une table Parquet qui n'est ni figée ni écartée nommément.
[[nodiscard]] std::expected<std::vector<GoldenFile>, std::string> golden_outputs(scenario::BackendKind backend);

/// tests/golden/ dans les sources.
[[nodiscard]] std::filesystem::path golden_dir();

}  // namespace microsim::testing
