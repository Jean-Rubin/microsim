#pragma once

// Tables de sortie, sans rien d'Arrow (tâche 10) : colonnes typées prêtes à
// écrire en Parquet (output/parquet.hpp). Les sorties sont construites ici par
// le modèle, puis écrites par le seul code qui inclut Arrow (src/output/parquet.cpp).
//
// Types Parquet/Arrow correspondants :
//   Int32Data → int32, Int64Data → int64, Float64Data → double,
//   Date32Data → date32 (jours depuis le 1970-01-01),
//   DictData → dictionary<int8, utf8>, dictionnaire complet et figé (toutes les
//   modalités de l'énumération, dans son ordre), pas seulement celles observées.

#include <cstddef>
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

namespace microsim::output {

struct Int32Data {
    std::vector<std::int32_t> v;
    friend bool operator==(const Int32Data&, const Int32Data&) = default;
};
struct Int64Data {
    std::vector<std::int64_t> v;
    friend bool operator==(const Int64Data&, const Int64Data&) = default;
};
struct Float64Data {
    std::vector<double> v;
    friend bool operator==(const Float64Data&, const Float64Data&) = default;
};
struct Date32Data {
    std::vector<std::int32_t> v;
    friend bool operator==(const Date32Data&, const Date32Data&) = default;
};
struct DictData {
    std::vector<std::int8_t> codes;
    std::vector<std::string> dictionary;
    friend bool operator==(const DictData&, const DictData&) = default;
};

using ColumnValues = std::variant<Int32Data, Int64Data, Float64Data, Date32Data, DictData>;

struct ColumnData {
    std::string name;
    ColumnValues values;
    /// Validité par ligne (1 : présente). Vide : colonne non nullable.
    std::vector<std::uint8_t> valid;

    [[nodiscard]] std::size_t size() const noexcept;
    friend bool operator==(const ColumnData&, const ColumnData&) = default;
};

struct TableData {
    std::vector<ColumnData> columns;

    [[nodiscard]] std::size_t rows() const noexcept { return columns.empty() ? 0 : columns.front().size(); }
    friend bool operator==(const TableData&, const TableData&) = default;
};

/// Ajoute les lignes de `src` à `dst` (mêmes colonnes, même ordre) ; `dst` vide
/// prend la structure de `src`. Faux si les structures diffèrent.
[[nodiscard]] bool append_rows(TableData& dst, const TableData& src);

}  // namespace microsim::output
