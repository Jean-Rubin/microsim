#pragma once

// Écriture et relecture Parquet (tâche 10). Rien d'Arrow dans cet en-tête : la
// bibliothèque n'apparaît que dans src/output/parquet.cpp.
//
// Déterminisme, à deux niveaux (docs/plan-J1.md, tâche 10) :
//   - contenu décodé : même schéma, mêmes lignes dans le même ordre, mêmes
//     valeurs au bit près. Exigé toujours ;
//   - octets : exigé en plus à réglages épinglés, qui sont tous fixés ici :
//     version d'Arrow (créateur « parquet-cpp-arrow version … »), écriture sur un
//     seul thread, groupes de lignes, compression et niveau, encodage par
//     dictionnaire et statistiques par défaut d'Arrow, pas d'index de pages ni
//     de filtre de Bloom, métadonnées sans horodatage.

#include "microsim/output/table_data.hpp"
#include "microsim/scenario/scenario.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace microsim::output {

/// Niveau zstd, fixé : il fait partie des réglages épinglés.
inline constexpr int kZstdLevel = 3;

struct WriterSettings {
    scenario::Compression compression = scenario::Compression::Zstd;
    std::uint32_t row_group_rows = 1U << 20U;
    /// Métadonnées clé-valeur du fichier, dans cet ordre. Jamais d'horodatage.
    std::vector<std::pair<std::string, std::string>> metadata;
};

/// Version de la bibliothèque d'écriture (manifeste).
[[nodiscard]] std::string arrow_version();

/// Écrit `table` dans `file` (créé, jamais écrasé : erreur s'il existe).
[[nodiscard]] std::expected<void, std::string> write_parquet(const TableData& table, const std::filesystem::path& file,
                                                             const WriterSettings& settings);

/// Relit un fichier écrit par write_parquet (contenu décodé). Les métadonnées
/// clé-valeur sont renvoyées à part.
struct ReadBack {
    TableData table;
    std::vector<std::pair<std::string, std::string>> metadata;
};
[[nodiscard]] std::expected<ReadBack, std::string> read_parquet(const std::filesystem::path& file);

}  // namespace microsim::output
