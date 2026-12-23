// Écriture et relecture Parquet : seul fichier qui inclut Arrow (tâche 10).
// Réglages épinglés et niveaux de déterminisme : output/parquet.hpp.

#include "microsim/output/parquet.hpp"

#include <arrow/api.h>
#include <arrow/io/file.h>
#include <arrow/util/key_value_metadata.h>
#include <parquet/arrow/reader.h>
#include <parquet/arrow/writer.h>
#include <parquet/exception.h>
#include <parquet/properties.h>

#include <exception>
#include <memory>
#include <system_error>

namespace microsim::output {

namespace fs = std::filesystem;

namespace {

/// Construit un tableau Arrow à partir d'un vecteur de valeurs et d'une validité facultative.
template <class Builder, class T>
arrow::Result<std::shared_ptr<arrow::Array>> build(const std::vector<T>& v, const std::vector<std::uint8_t>& valid) {
    Builder b;
    // Table sans ligne : v.data() peut être nul, et Arrow le passerait à memcpy.
    if (!v.empty()) {
        ARROW_RETURN_NOT_OK(b.AppendValues(v.data(), static_cast<std::int64_t>(v.size()), valid.empty() ? nullptr : valid.data()));
    }
    std::shared_ptr<arrow::Array> out;
    ARROW_RETURN_NOT_OK(b.Finish(&out));
    return out;
}

arrow::Result<std::shared_ptr<arrow::Array>> to_arrow(const ColumnData& c, std::shared_ptr<arrow::DataType>& type) {
    return std::visit(
        [&](const auto& d) -> arrow::Result<std::shared_ptr<arrow::Array>> {
            using D = std::decay_t<decltype(d)>;
            if constexpr (std::is_same_v<D, Int32Data>) {
                type = arrow::int32();
                return build<arrow::Int32Builder>(d.v, c.valid);
            } else if constexpr (std::is_same_v<D, Int64Data>) {
                type = arrow::int64();
                return build<arrow::Int64Builder>(d.v, c.valid);
            } else if constexpr (std::is_same_v<D, Float64Data>) {
                type = arrow::float64();
                return build<arrow::DoubleBuilder>(d.v, c.valid);
            } else if constexpr (std::is_same_v<D, Date32Data>) {
                type = arrow::date32();
                return build<arrow::Date32Builder>(d.v, c.valid);
            } else {
                type = arrow::dictionary(arrow::int8(), arrow::utf8());
                ARROW_ASSIGN_OR_RAISE(auto indices, build<arrow::Int8Builder>(d.codes, c.valid));
                arrow::StringBuilder sb;
                ARROW_RETURN_NOT_OK(sb.AppendValues(d.dictionary));
                std::shared_ptr<arrow::Array> dict;
                ARROW_RETURN_NOT_OK(sb.Finish(&dict));
                return arrow::DictionaryArray::FromArrays(type, indices, dict);
            }
        },
        c.values);
}

arrow::Status write_impl(const TableData& table, const fs::path& file, const WriterSettings& settings) {
    arrow::FieldVector fields;
    arrow::ArrayVector arrays;
    for (const ColumnData& c : table.columns) {
        std::shared_ptr<arrow::DataType> type;
        ARROW_ASSIGN_OR_RAISE(auto array, to_arrow(c, type));
        fields.push_back(arrow::field(c.name, type, /*nullable=*/!c.valid.empty()));
        arrays.push_back(std::move(array));
    }
    std::vector<std::string> keys;
    std::vector<std::string> values;
    for (const auto& [k, v] : settings.metadata) {
        keys.push_back(k);
        values.push_back(v);
    }
    auto schema = arrow::schema(fields, arrow::key_value_metadata(keys, values));
    auto t = arrow::Table::Make(schema, arrays, static_cast<std::int64_t>(table.rows()));

    parquet::WriterProperties::Builder props;
    if (settings.compression == scenario::Compression::Zstd) {
        props.compression(parquet::Compression::ZSTD)->compression_level(kZstdLevel);
    } else {
        props.compression(parquet::Compression::UNCOMPRESSED);
    }
    props.max_row_group_length(settings.row_group_rows);
    props.disable_write_page_index();
    parquet::ArrowWriterProperties::Builder arrow_props;
    arrow_props.store_schema()->set_use_threads(false);

    ARROW_ASSIGN_OR_RAISE(auto sink, arrow::io::FileOutputStream::Open(file.string()));
    ARROW_RETURN_NOT_OK(parquet::arrow::WriteTable(*t, arrow::default_memory_pool(), sink, settings.row_group_rows,
                                                   props.build(), arrow_props.build()));
    return sink->Close();
}

template <class ArrowArray, class D>
void copy_values(const arrow::Array& a, D& d) {
    const auto& typed = static_cast<const ArrowArray&>(a);
    d.v.assign(typed.raw_values(), typed.raw_values() + typed.length());
}

arrow::Result<ColumnData> from_arrow(const std::string& name, const arrow::Array& a, bool nullable) {
    ColumnData c{name, Int32Data{}, {}};
    if (nullable) {
        c.valid.resize(static_cast<std::size_t>(a.length()));
        for (std::int64_t i = 0; i < a.length(); ++i) {
            c.valid[static_cast<std::size_t>(i)] = a.IsValid(i) ? 1 : 0;
        }
    }
    switch (a.type_id()) {
        case arrow::Type::INT32: {
            Int32Data d;
            copy_values<arrow::Int32Array>(a, d);
            c.values = std::move(d);
            break;
        }
        case arrow::Type::INT64: {
            Int64Data d;
            copy_values<arrow::Int64Array>(a, d);
            c.values = std::move(d);
            break;
        }
        case arrow::Type::DOUBLE: {
            Float64Data d;
            copy_values<arrow::DoubleArray>(a, d);
            c.values = std::move(d);
            break;
        }
        case arrow::Type::DATE32: {
            Date32Data d;
            copy_values<arrow::Date32Array>(a, d);
            c.values = std::move(d);
            break;
        }
        case arrow::Type::DICTIONARY: {
            const auto& da = static_cast<const arrow::DictionaryArray&>(a);
            if (da.indices()->type_id() != arrow::Type::INT8 || da.dictionary()->type_id() != arrow::Type::STRING) {
                return arrow::Status::TypeError("dictionnaire attendu : int8 → utf8");
            }
            DictData d;
            const auto& idx = static_cast<const arrow::Int8Array&>(*da.indices());
            d.codes.assign(idx.raw_values(), idx.raw_values() + idx.length());
            const auto& dict = static_cast<const arrow::StringArray&>(*da.dictionary());
            for (std::int64_t i = 0; i < dict.length(); ++i) {
                d.dictionary.emplace_back(dict.GetView(i));
            }
            c.values = std::move(d);
            break;
        }
        default:
            return arrow::Status::TypeError("type de colonne inattendu : ", a.type()->ToString());
    }
    return c;
}

/// Lecteur qui fait tout dans le thread appelant. Par défaut (pre_buffer), Arrow
/// lit par son pool d'entrées-sorties : comme il n'est pas instrumenté
/// (cmake/arrow.cmake), TSan ne voit pas ses décréments de compteurs de
/// références et prend la libération d'un tampon par le dernier détenteur pour
/// une course. Sans thread d'Arrow, aucune suppression TSan n'est nécessaire.
arrow::Result<std::unique_ptr<parquet::arrow::FileReader>> open_reader(
    std::shared_ptr<arrow::io::RandomAccessFile> input) {
    parquet::ArrowReaderProperties props;
    props.set_use_threads(false);
    props.set_pre_buffer(false);
    parquet::arrow::FileReaderBuilder builder;
    ARROW_RETURN_NOT_OK(builder.Open(std::move(input)));
    return builder.memory_pool(arrow::default_memory_pool())->properties(props)->Build();
}

arrow::Result<ReadBack> read_impl(const fs::path& file) {
    ARROW_ASSIGN_OR_RAISE(auto input, arrow::io::ReadableFile::Open(file.string()));
    ARROW_ASSIGN_OR_RAISE(auto reader, open_reader(std::move(input)));
    ARROW_ASSIGN_OR_RAISE(std::shared_ptr<arrow::Table> table, reader->ReadTable());
    ARROW_ASSIGN_OR_RAISE(table, table->CombineChunks());
    ReadBack out;
    for (int i = 0; i < table->num_columns(); ++i) {
        const auto& field = table->schema()->field(i);
        const auto& chunked = table->column(i);
        std::shared_ptr<arrow::Array> array;
        if (chunked->num_chunks() == 0) {
            ARROW_ASSIGN_OR_RAISE(array, arrow::MakeEmptyArray(field->type()));
        } else {
            array = chunked->chunk(0);
        }
        ARROW_ASSIGN_OR_RAISE(auto col, from_arrow(field->name(), *array, field->nullable()));
        out.table.columns.push_back(std::move(col));
    }
    if (const auto kv = reader->parquet_reader()->metadata()->key_value_metadata()) {
        for (std::int64_t i = 0; i < kv->size(); ++i) {
            if (kv->key(i) != "ARROW:schema") {
                out.metadata.emplace_back(kv->key(i), kv->value(i));
            }
        }
    }
    return out;
}

}  // namespace

std::string arrow_version() {
    return ARROW_VERSION_STRING;
}

std::expected<void, std::string> write_parquet(const TableData& table, const fs::path& file,
                                               const WriterSettings& settings) {
    std::error_code ec;
    if (fs::exists(file, ec)) {
        return std::unexpected("le fichier existe déjà : " + file.string());
    }
    for (const ColumnData& c : table.columns) {
        if (c.size() != table.rows() || (!c.valid.empty() && c.valid.size() != table.rows())) {
            return std::unexpected("colonnes de longueurs différentes : " + c.name);
        }
    }
    try {
        const arrow::Status st = write_impl(table, file, settings);
        if (!st.ok()) {
            return std::unexpected(file.string() + " : " + st.ToString());
        }
    } catch (const std::exception& e) {  // parquet::ParquetException
        return std::unexpected(file.string() + " : " + e.what());
    }
    return {};
}

std::expected<ReadBack, std::string> read_parquet(const fs::path& file) {
    try {
        auto r = read_impl(file);
        if (!r.ok()) {
            return std::unexpected(file.string() + " : " + r.status().ToString());
        }
        return std::move(r).ValueUnsafe();
    } catch (const std::exception& e) {  // parquet::ParquetException
        return std::unexpected(file.string() + " : " + e.what());
    }
}

}  // namespace microsim::output
