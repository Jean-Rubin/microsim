#pragma once

// Lecture commune des barèmes de legislation/baremes/*.csv et de params/ : en-tête privé,
// partagé par baremes_rg.cpp et baremes_fp.cpp.

#include "microsim/legislation/baremes_rg.hpp"

#include "../core/semicolon_csv.hpp"

#include <chrono>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace microsim::legislation::baremes_csv {

using csv::parse_int;

inline std::optional<Date> parse_date(std::string_view s) {
    if (s.size() != 10 || s[4] != '-' || s[7] != '-') {
        return std::nullopt;
    }
    const auto y = parse_int<int>(s.substr(0, 4));
    const auto m = parse_int<unsigned>(s.substr(5, 2));
    const auto d = parse_int<unsigned>(s.substr(8, 2));
    if (!y || !m || !d) {
        return std::nullopt;
    }
    const std::chrono::year_month_day ymd{Year{*y}, std::chrono::month{*m}, std::chrono::day{*d}};
    if (!ymd.ok()) {
        return std::nullopt;
    }
    return std::chrono::sys_days{ymd};
}

inline std::expected<std::string, BaremeLoadError> lire(const std::filesystem::path& fichier) {
    auto t = csv::lire(fichier);
    if (!t) {
        return std::unexpected(BaremeLoadError{fichier, t.error().ligne, std::move(t.error().message)});
    }
    return std::move(*t);
}

inline std::expected<std::vector<csv::Ligne>, BaremeLoadError> lignes(const std::filesystem::path& fichier,
                                                               std::string_view texte, std::size_t nb_champs) {
    auto ls = csv::lignes(texte, {nb_champs});
    if (!ls) {
        return std::unexpected(BaremeLoadError{fichier, ls.error().ligne, std::move(ls.error().message)});
    }
    return std::move(*ls);
}

/// Série datée au jour : date_effet;valeur;source. Chaque ligne donne une `Ligne{date, valeur}`.
template <class Ligne, class Valeur>
std::expected<std::vector<Ligne>, BaremeLoadError> charger_serie_datee(const std::filesystem::path& fichier) {
    const auto texte = lire(fichier);
    if (!texte) {
        return std::unexpected(texte.error());
    }
    const auto ls = lignes(fichier, *texte, 3);
    if (!ls) {
        return std::unexpected(ls.error());
    }
    std::vector<Ligne> out;
    for (const csv::Ligne& l : *ls) {
        const auto effet = parse_date(l.champs[0]);
        const auto valeur = parse_int<typename Valeur::rep>(l.champs[1]);
        if (!effet || !valeur || *valeur <= 0 || l.champs[2].empty()) {
            return std::unexpected(BaremeLoadError{fichier, l.numero, "valeur invalide"});
        }
        if (!out.empty() && *effet <= out.back().effet) {
            return std::unexpected(BaremeLoadError{fichier, l.numero, "dates d'effet non croissantes"});
        }
        out.push_back(Ligne{*effet, Valeur{*valeur}});
    }
    if (out.empty()) {
        return std::unexpected(BaremeLoadError{fichier, 0, "aucune ligne"});
    }
    return out;
}

}  // namespace microsim::legislation::baremes_csv
