#include "microsim/legislation/baremes_rg.hpp"

#include <algorithm>
#include <charconv>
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

// Analyseur volontairement minimal (toml++ arrive à la tâche 10) : séparateur `;`,
// lignes vides et lignes commençant par `#` ignorées, pas de guillemets. Les sources
// citées ne contiennent donc pas de `;`.
std::vector<std::string_view> split(std::string_view line) {
    std::vector<std::string_view> out;
    std::size_t start = 0;
    while (true) {
        const std::size_t pos = line.find(';', start);
        out.push_back(line.substr(start, pos - start));
        if (pos == std::string_view::npos) {
            return out;
        }
        start = pos + 1;
    }
}

template <class Int>
std::optional<Int> parse_int(std::string_view s) {
    Int v{};
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc{} || ptr != s.data() + s.size() || s.empty()) {
        return std::nullopt;
    }
    return v;
}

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

/// Lignes de données d'un fichier, avec leur numéro (1-indexé).
struct Ligne {
    std::size_t numero;
    std::vector<std::string_view> champs;
};

std::expected<std::string, BaremeLoadError> lire(const std::filesystem::path& fichier) {
    std::ifstream in(fichier, std::ios::binary);
    if (!in) {
        return std::unexpected(BaremeLoadError{fichier, 0, "fichier illisible"});
    }
    // Lecture ligne à ligne : std::istreambuf_iterator déclenche, à -O2 avec GCC 13,
    // un faux positif de -Wnull-dereference dans <streambuf>.
    std::string texte;
    for (std::string ligne; std::getline(in, ligne);) {
        texte += ligne;
        texte += '\n';
    }
    return texte;
}

/// Découpe `texte` en lignes de données de `nb_champs` champs exactement.
std::expected<std::vector<Ligne>, BaremeLoadError> lignes(const std::filesystem::path& fichier,
                                                          std::string_view texte, std::size_t nb_champs) {
    std::vector<Ligne> out;
    std::size_t numero = 0;
    while (!texte.empty()) {
        ++numero;
        const std::size_t fin = texte.find('\n');
        std::string_view ligne = texte.substr(0, fin);
        texte = fin == std::string_view::npos ? std::string_view{} : texte.substr(fin + 1);
        if (!ligne.empty() && ligne.back() == '\r') {
            ligne.remove_suffix(1);
        }
        if (ligne.empty() || ligne.front() == '#') {
            continue;
        }
        auto champs = split(ligne);
        if (champs.size() != nb_champs) {
            return std::unexpected(BaremeLoadError{
                fichier, numero,
                std::to_string(nb_champs) + " champs attendus, " + std::to_string(champs.size()) + " trouvés"});
        }
        if (champs.back().empty()) {
            return std::unexpected(BaremeLoadError{fichier, numero, "source absente"});
        }
        out.push_back(Ligne{numero, std::move(champs)});
    }
    return out;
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
    for (const Ligne& l : *ls) {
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
    for (const Ligne& l : *ls) {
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
    return BaremesRg{std::move(*annuel), std::move(*coefficients)};
}

}  // namespace microsim::legislation
