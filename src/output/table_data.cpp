#include "microsim/output/table_data.hpp"

namespace microsim::output {

std::size_t ColumnData::size() const noexcept {
    return std::visit(
        [](const auto& d) -> std::size_t {
            if constexpr (std::is_same_v<std::decay_t<decltype(d)>, DictData>) {
                return d.codes.size();
            } else {
                return d.v.size();
            }
        },
        values);
}

bool append_rows(TableData& dst, const TableData& src) {
    if (dst.columns.empty()) {
        dst = src;
        return true;
    }
    if (dst.columns.size() != src.columns.size()) {
        return false;
    }
    for (std::size_t i = 0; i < src.columns.size(); ++i) {
        ColumnData& d = dst.columns[i];
        const ColumnData& s = src.columns[i];
        if (d.name != s.name || d.values.index() != s.values.index() || d.valid.empty() != s.valid.empty()) {
            return false;
        }
    }
    for (std::size_t i = 0; i < src.columns.size(); ++i) {
        ColumnData& d = dst.columns[i];
        const ColumnData& s = src.columns[i];
        const bool ok = std::visit(
            [&](auto& dv) {
                using D = std::decay_t<decltype(dv)>;
                const D& sv = std::get<D>(s.values);
                if constexpr (std::is_same_v<D, DictData>) {
                    if (dv.dictionary != sv.dictionary) {
                        return false;
                    }
                    dv.codes.insert(dv.codes.end(), sv.codes.begin(), sv.codes.end());
                } else {
                    dv.v.insert(dv.v.end(), sv.v.begin(), sv.v.end());
                }
                return true;
            },
            d.values);
        if (!ok) {
            return false;
        }
        d.valid.insert(d.valid.end(), s.valid.begin(), s.valid.end());
    }
    return true;
}

}  // namespace microsim::output
