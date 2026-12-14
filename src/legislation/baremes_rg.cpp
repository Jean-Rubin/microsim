#include "microsim/legislation/baremes_rg.hpp"

#include "../core/semicolon_csv.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>

namespace microsim::legislation {
namespace {

using std::chrono::day;
using std::chrono::month;
using std::chrono::year_month_day;

using csv::parse_int;

std::optional<Date> parse_date(std::string_view s) {
    if (s.size() != 10 || s[4] != '-' || s[7] != '-') {
        return std::nullopt;
    }
    const auto y = parse_int<int>(s.substr(0, 4));
    const auto m = parse_int<unsigned>(s.substr(5, 2));
    const auto d = parse_int<unsigned>(s.substr(8, 2));
    if (!y || !m || !d) {
        return std::nullopt;
    }
    const year_month_day ymd{std::chrono::year{*y}, month{*m}, day{*d}};
    if (!ymd.ok()) {
        return std::nullopt;
    }
    return std::chrono::sys_days{ymd};
}

std::expected<std::string, BaremeLoadError> lire(const std::filesystem::path& fichier) {
    auto t = csv::lire(fichier);
    if (!t) {
        return std::unexpected(BaremeLoadError{fichier, t.error().ligne, std::move(t.error().message)});
    }
    return std::move(*t);
}

std::expected<std::vector<csv::Ligne>, BaremeLoadError> lignes(const std::filesystem::path& fichier,
                                                               std::string_view texte, std::size_t nb_champs) {
    auto ls = csv::lignes(texte, {nb_champs});
    if (!ls) {
        return std::unexpected(BaremeLoadError{fichier, ls.error().ligne, std::move(ls.error().message)});
    }
    return std::move(*ls);
}

std::expected<std::vector<ValeursAnnuellesRg>, BaremeLoadError> charger_annuel(
    const std::filesystem::path& fichier) {
    const auto texte = lire(fichier);
    if (!texte) {
        return std::unexpected(texte.error());
    }
    // annee;plafond_annuel_cents;smic_horaire_cents;source_plafond;source_smic
    const auto ls = lignes(fichier, *texte, 5);
    if (!ls) {
        return std::unexpected(ls.error());
    }
    std::vector<ValeursAnnuellesRg> out;
    for (const csv::Ligne& l : *ls) {
        const auto annee = parse_int<int>(l.champs[0]);
        const auto plafond = parse_int<std::int64_t>(l.champs[1]);
        const auto smic = parse_int<std::int64_t>(l.champs[2]);
        if (!annee || !plafond || !smic || *plafond <= 0 || *smic <= 0 || l.champs[3].empty()) {
            return std::unexpected(BaremeLoadError{fichier, l.numero, "valeur invalide"});
        }
        const Year y{*annee};
        if (!out.empty() && y != out.back().annee + std::chrono::years{1}) {
            return std::unexpected(
                BaremeLoadError{fichier, l.numero, "années non consécutives ou non croissantes"});
        }
        out.push_back(ValeursAnnuellesRg{y, Cents{*plafond}, Cents{*smic}});
    }
    if (out.empty()) {
        return std::unexpected(BaremeLoadError{fichier, 0, "aucune ligne"});
    }
    return out;
}

std::expected<std::vector<TableCoefficientsRg>, BaremeLoadError> charger_coefficients(
    const std::filesystem::path& fichier) {
    const auto texte = lire(fichier);
    if (!texte) {
        return std::unexpected(texte.error());
    }
    // effet_debut;effet_fin;annee_salaire;coefficient_milliemes;source
    const auto ls = lignes(fichier, *texte, 5);
    if (!ls) {
        return std::unexpected(ls.error());
    }
    std::vector<TableCoefficientsRg> out;
    for (const csv::Ligne& l : *ls) {
        const auto debut = parse_date(l.champs[0]);
        const auto fin = parse_date(l.champs[1]);
        const auto annee = parse_int<int>(l.champs[2]);
        const auto coef = parse_int<std::int32_t>(l.champs[3]);
        if (!debut || !fin || !annee || !coef || *coef <= 0 || *fin < *debut) {
            return std::unexpected(BaremeLoadError{fichier, l.numero, "valeur invalide"});
        }
        const Year y{*annee};
        const bool nouvelle = out.empty() || out.back().effet_debut != *debut || out.back().effet_fin != *fin;
        if (nouvelle) {
            if (!out.empty() && *debut <= out.back().effet_fin) {
                return std::unexpected(
                    BaremeLoadError{fichier, l.numero, "périodes d'effet non croissantes ou chevauchantes"});
            }
            out.push_back(TableCoefficientsRg{*debut, *fin, y, {}});
        }
        TableCoefficientsRg& t = out.back();
        const auto attendue = t.premiere_annee + std::chrono::years{static_cast<int>(t.coefficients.size())};
        if (y != attendue) {
            return std::unexpected(
                BaremeLoadError{fichier, l.numero, "années de salaire non consécutives dans la période"});
        }
        t.coefficients.push_back(Coefficient{*coef});
    }
    if (out.empty()) {
        return std::unexpected(BaremeLoadError{fichier, 0, "aucune ligne"});
    }
    return out;
}

}  // namespace

const ValeursAnnuellesRg* BaremesRg::valeurs(Year annee) const noexcept {
    const auto it = std::ranges::lower_bound(annuel, annee, {}, &ValeursAnnuellesRg::annee);
    return it != annuel.end() && it->annee == annee ? &*it : nullptr;
}

const TableCoefficientsRg* BaremesRg::table(Date date_effet) const noexcept {
    for (const TableCoefficientsRg& t : coefficients) {
        if (t.effet_debut <= date_effet && date_effet <= t.effet_fin) {
            return &t;
        }
    }
    return nullptr;
}

std::optional<Coefficient> coefficient(const TableCoefficientsRg& table, Year annee) noexcept {
    const int k = static_cast<int>(annee) - static_cast<int>(table.premiere_annee);
    if (k < 0 || static_cast<std::size_t>(k) >= table.coefficients.size()) {
        return std::nullopt;
    }
    return table.coefficients[static_cast<std::size_t>(k)];
}

std::expected<BaremesRg, BaremeLoadError> charger_baremes_rg(const std::filesystem::path& dossier) {
    auto annuel = charger_annuel(dossier / "pass_smic.csv");
    if (!annuel) {
        return std::unexpected(annuel.error());
    }
    auto coefficients = charger_coefficients(dossier / "coefficients_salaires.csv");
    if (!coefficients) {
        return std::unexpected(coefficients.error());
    }
    return BaremesRg{std::move(*annuel), std::move(*coefficients), {}};
}

std::optional<Coefficient> BaremesRg::revalorisation(Year annee) const noexcept {
    const auto it = std::ranges::lower_bound(revalorisation_pensions, annee, {}, &RevalorisationPensionsRg::annee);
    if (it == revalorisation_pensions.end() || it->annee != annee) {
        return std::nullopt;
    }
    return it->coefficient;
}

std::expected<BaremesRg, BaremeLoadError> baremes_depuis_hypotheses(const BaremesRg& publies,
                                                                    const macro::IndicesMacro& indices,
                                                                    Year premiere, Year derniere) {
    using std::chrono::years;
    const auto erreur = [](std::string message) {
        return std::unexpected(BaremeLoadError{{}, 0, std::move(message)});
    };
    const ValeursAnnuellesRg* base = publies.valeurs(indices.annee_base());
    if (base == nullptr) {
        return erreur("année de base absente des valeurs publiées (pass_smic.csv)");
    }
    if (premiere > derniere || !indices.couvre(premiere - years{1}) || !indices.couvre(derniere)) {
        return erreur("indices macro trop courts pour la plage demandée");
    }
    // Coefficient en millièmes, au plus proche (égalité loin de zéro).
    const auto milliemes = [](double ratio) {
        return Coefficient{static_cast<Coefficient::rep>(std::llround(1000.0 * ratio))};
    };

    BaremesRg out;
    for (Year y = premiere; y <= derniere; y += years{1}) {
        const double iw = indices.salaire(y);
        out.annuel.push_back(ValeursAnnuellesRg{y, macro::en_euros_courants(base->plafond_annuel, iw),
                                                macro::en_euros_courants(base->smic_horaire_1er_janvier, iw)});
    }
    for (Year e = premiere + years{1}; e <= derniere; e += years{1}) {
        TableCoefficientsRg t{std::chrono::sys_days{e / std::chrono::January / 1},
                              std::chrono::sys_days{e / std::chrono::December / 31}, premiere, {}};
        const double pe = indices.prix(e - years{1});
        for (Year y = premiere; y < e; y += years{1}) {
            t.coefficients.push_back(milliemes(pe / indices.prix(y - years{1})));
        }
        out.coefficients.push_back(std::move(t));
    }
    for (Year t = premiere + years{1}; t <= derniere; t += years{1}) {
        out.revalorisation_pensions.push_back(RevalorisationPensionsRg{t, milliemes(indices.revalorisation(t))});
    }
    return out;
}

}  // namespace microsim::legislation
