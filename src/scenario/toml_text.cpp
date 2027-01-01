#include "microsim/scenario/toml_text.hpp"

#include <cstdio>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <utility>

namespace microsim::scenario::toml_text {

namespace {

bool is_bare(const std::string& k) {
    return !k.empty() && std::ranges::all_of(k, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
    });
}

std::string key_text(const std::string& k) {
    return is_bare(k) ? k : quote(k);
}

std::string render(const Value& value);

std::string render_inline_table(const Table& t) {
    std::vector<std::pair<std::string, std::string>> items;
    for (const Entry& e : t.entries) {
        if (e.value) {
            items.emplace_back(e.key, render(*e.value));
        }
    }
    std::ranges::sort(items);
    if (items.empty()) {
        return "{}";
    }
    std::string s = "{ ";
    for (std::size_t i = 0; i < items.size(); ++i) {
        s += (i == 0 ? "" : ", ") + key_text(items[i].first) + " = " + items[i].second;
    }
    return s + " }";
}

std::string render(const Value& value) {
    return std::visit(
        [](const auto& x) -> std::string {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, std::int64_t>) {
                return std::to_string(x);
            } else if constexpr (std::is_same_v<T, bool>) {
                return x ? "true" : "false";
            } else if constexpr (std::is_same_v<T, double>) {
                return format_double(x);
            } else if constexpr (std::is_same_v<T, std::string>) {
                return quote(x);
            } else if constexpr (std::is_same_v<T, LocalDate>) {
                char buf[16];
                std::snprintf(buf, sizeof buf, "%04d-%02u-%02u", static_cast<int>(x.year), x.month, x.day);
                return buf;
            } else if constexpr (std::is_same_v<T, std::shared_ptr<Array>>) {
                std::string s = "[";
                for (std::size_t i = 0; i < x->size(); ++i) {
                    s += (i == 0 ? "" : ", ") + render((*x)[i]);
                }
                return s + "]";
            } else {
                return render_inline_table(*x);
            }
        },
        value.v);
}

const Table* as_table(const Value& v) {
    const auto* p = std::get_if<std::shared_ptr<Table>>(&v.v);
    return p != nullptr ? p->get() : nullptr;
}

void flatten(const Table& t, std::vector<std::string>& path,
             std::vector<std::pair<std::vector<std::string>, std::string>>& lines) {
    for (const Entry& e : t.entries) {
        if (!e.value) {
            continue;
        }
        path.push_back(e.key);
        if (const Table* sub = as_table(*e.value)) {
            flatten(*sub, path, lines);
        } else {
            lines.emplace_back(path, render(*e.value));
        }
        path.pop_back();
    }
}

std::string join_path(const std::vector<std::string>& path) {
    std::string s;
    for (std::size_t i = 0; i < path.size(); ++i) {
        s += (i == 0 ? "" : ".") + key_text(path[i]);
    }
    return s;
}

/// Petite table (deux feuilles au plus, aucune sous-table) : écrite en ligne
/// dans le scénario commenté, comme les intervalles {min, max}.
bool is_small_table(const Table& t) {
    return t.entries.size() <= 2 && std::ranges::all_of(t.entries, [](const Entry& e) {
               return e.value && as_table(*e.value) == nullptr;
           });
}

/// Sous-table écrite comme une section [a.b].
const Table* section_of(const Entry& e) {
    const Table* sub = e.value ? as_table(*e.value) : nullptr;
    return sub != nullptr && !is_small_table(*sub) ? sub : nullptr;
}

void write_commented(const Table& t, std::vector<std::string>& path, std::string& out) {
    // Feuilles d'abord (TOML impose les clés d'une table avant ses sous-tables).
    for (const Entry& e : t.entries) {
        if (section_of(e) != nullptr) {
            continue;
        }
        const bool inline_table = e.value && as_table(*e.value) != nullptr;
        out += "# " + e.doc + " — " + (inline_table ? std::string{"table"} : e.type) + "\n";
        if (e.value) {
            out += key_text(e.key) + " = " + render(*e.value) + "\n";
        } else {
            out += "# " + key_text(e.key) + " =\n";
        }
    }
    for (const Entry& e : t.entries) {
        const Table* sub = section_of(e);
        if (sub == nullptr) {
            continue;
        }
        path.push_back(e.key);
        out += "\n# " + e.doc + "\n[" + join_path(path) + "]\n";
        write_commented(*sub, path, out);
        path.pop_back();
    }
}

}  // namespace

std::string format_double(double x) {
    if (std::isnan(x)) {
        return "nan";
    }
    if (std::isinf(x)) {
        return x > 0 ? "inf" : "-inf";
    }
    std::array<char, 64> buf{};
    const auto [end, ec] = std::to_chars(buf.data(), buf.data() + buf.size(), x);
    std::string s{buf.data(), end};
    if (s.find_first_of(".e") == std::string::npos) {
        s += ".0";
    }
    return s;
}

std::string quote(const std::string& s) {
    std::string out = "\"";
    for (const char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (u < 0x20 || u == 0x7F) {
            static constexpr std::string_view kHex = "0123456789ABCDEF";
            out += "\\u00";
            out += kHex[u >> 4U];
            out += kHex[u & 0xFU];
        } else {
            out += c;
        }
    }
    return out + "\"";
}

std::string canonical(const Table& root) {
    std::vector<std::pair<std::vector<std::string>, std::string>> lines;
    std::vector<std::string> path;
    flatten(root, path, lines);
    std::ranges::sort(lines, {}, [](const auto& l) -> const std::vector<std::string>& { return l.first; });
    std::string out;
    for (const auto& [p, v] : lines) {
        out += join_path(p) + " = " + v + "\n";
    }
    return out;
}

std::string commented(const Table& root) {
    std::string out =
        "# Scénario par défaut complet (microsim schema). Généré depuis les descripteurs\n"
        "# C++ (include/microsim/scenario/describe.hpp) : ne pas modifier à la main.\n\n";
    std::vector<std::string> path;
    write_commented(root, path, out);
    return out;
}

}  // namespace microsim::scenario::toml_text
