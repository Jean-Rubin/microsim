#include "microsim/legislation/baremes_fp.hpp"

#include "baremes_csv.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <iterator>
#include <ranges>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

namespace microsim::legislation {
namespace {

using namespace baremes_csv;
using std::chrono::months;
using std::chrono::years;

std::expected<std::vector<ValeursRafpDatees>, BaremeLoadError> charger_valeurs_rafp(
    const std::filesystem::path& fichier) {
    std::vector<ValeursRafpDatees> out;
    // date_effet;acquisition;service;source
    const auto lu = parcourir(fichier, 4, [&out](const Champs& c) -> std::string {
        const auto effet = parse_date(c[0]);
        const auto acquisition = parse_int<ValeurPointRafp::rep>(c[1]);
        const auto service = parse_int<ValeurPointRafp::rep>(c[2]);
        if (!effet || !acquisition || !service || *service <= 0 || *acquisition <= *service) {
            return "valeur invalide";
        }
        if (!out.empty() && *effet <= out.back().effet) {
            return "dates d'effet non croissantes";
        }
        out.push_back(ValeursRafpDatees{*effet, ValeurPointRafp{*acquisition}, ValeurPointRafp{*service}});
        return {};
    });
    if (!lu) {
        return std::unexpected(lu.error());
    }
    return out;
}

/// Les trois tables de rafp_coefficients.csv, dans `b`.
std::expected<void, BaremeLoadError> charger_coefficients_rafp(const std::filesystem::path& fichier, BaremesRafp& b) {
    // table;age;coefficient_milliemes;source
    auto lu = parcourir(fichier, 4, [&b](const Champs& c) -> std::string {
        std::vector<CoefficientAge>* table = c[0] == "majoration"         ? &b.majoration
                                             : c[0] == "capital"          ? &b.capital
                                             : c[0] == "capital_conjoint" ? &b.capital_conjoint
                                                                          : nullptr;
        const auto age = parse_int<int>(c[1]);
        const auto coefficient = parse_int<Coefficient::rep>(c[2]);
        if (table == nullptr || !age || !coefficient || *age <= 0 || *coefficient <= 0) {
            return "valeur invalide";
        }
        if (!table->empty() && years{*age} <= table->back().age) {
            return "âges non croissants";
        }
        table->push_back(CoefficientAge{years{*age}, Coefficient{*coefficient}});
        return {};
    });
    if (lu && (b.majoration.empty() || b.capital.empty() || b.capital_conjoint.empty())) {
        return std::unexpected(BaremeLoadError{fichier, 0, "table absente"});
    }
    return lu;
}

/// Une ligne de params/fonction_publique.csv : moyennes mensuelles par fonctionnaire.
/// Par trimestre : au-delà, vingt trimestres de décote rendraient la pension négative.
constexpr Taux::rep kMinorationMaximum = 5'000;

/// a / b en cent-millièmes, au plus proche (égalité vers le haut). a >= 0, b > 0.
Taux rapport(std::int64_t a, std::int64_t b) noexcept {
    return Taux{static_cast<Taux::rep>((a * 200'000 + b) / (2 * b))};
}

}  // namespace

std::expected<std::vector<LigneParametresFp>, BaremeLoadError> charger_parametres_fp(
    const std::filesystem::path& fichier) {
    std::vector<LigneParametresFp> out;
    // categorie;effet_debut;ne_a_partir_du;age_ouverture;duree;age_annulation;age_surcote;minoration;source
    const auto lu = parcourir(fichier, 9, [&out](const Champs& c) -> std::string {
        const bool active = c[0] == "active";
        const auto effet = parse_date(c[1]);
        const auto naissance = parse_date(c[2]);
        const auto ouverture = parse_int<int>(c[3]);
        const auto duree = parse_int<Trimestres::rep>(c[4]);
        const auto annulation = parse_int<int>(c[5]);
        const auto surcote = parse_int<int>(c[6]);
        const auto minoration = parse_int<Taux::rep>(c[7]);
        if ((!active && c[0] != "sedentaire") || !effet || !naissance || !ouverture || !duree || !annulation ||
            !surcote || !minoration || *ouverture <= 0 || *duree <= 0 || *minoration < 0 ||
            *minoration > kMinorationMaximum) {
            return "valeur invalide";
        }
        if (*annulation < *ouverture || *surcote < *ouverture) {
            return "âge d'annulation ou de surcote inférieur à l'âge d'ouverture";
        }
        const LigneParametresFp ligne{
            active ? CategorieFp::Active : CategorieFp::Sedentaire, *effet, *naissance,
            ParametresFp{months{*ouverture}, Trimestres{*duree}, months{*annulation}, months{*surcote},
                         Taux{*minoration}}};
        const auto cle = [](const LigneParametresFp& l) {
            return std::tuple{l.categorie, l.effet_debut, l.ne_a_partir_du};
        };
        if (!out.empty() && cle(ligne) <= cle(out.back())) {
            return "lignes non croissantes (catégorie, date d'effet, naissance)";
        }
        out.push_back(ligne);
        return {};
    });
    if (!lu) {
        return std::unexpected(lu.error());
    }
    return out;
}

std::optional<ParametresFp> parametres_fp(std::span<const LigneParametresFp> lignes, CategorieFp categorie,
                                          Date naissance, Date effet) noexcept {
    const auto de_categorie = std::ranges::equal_range(lignes, categorie, {}, &LigneParametresFp::categorie);
    const auto apres = std::ranges::upper_bound(de_categorie, effet, {}, &LigneParametresFp::effet_debut);
    // En remontant : les générations de la dernière rédaction, puis de la précédente.
    const auto en_vigueur = std::ranges::subrange(de_categorie.begin(), apres) | std::views::reverse;
    const auto it = std::ranges::find_if(
        en_vigueur, [naissance](const LigneParametresFp& l) { return l.ne_a_partir_du <= naissance; });
    return it == en_vigueur.end() ? std::nullopt : std::optional{it->parametres};
}

std::optional<ValeursRafpDatees> valeurs_rafp_en_vigueur(std::span<const ValeursRafpDatees> serie, Date d) noexcept {
    const auto it = std::ranges::upper_bound(serie, d, {}, &ValeursRafpDatees::effet);
    return it == serie.begin() ? std::nullopt : std::optional{*std::prev(it)};
}

Coefficient coefficient_rafp(std::span<const CoefficientAge> table, months age) noexcept {
    assert(!table.empty());
    const auto apres = std::ranges::upper_bound(table, age, {}, &CoefficientAge::age);
    if (apres == table.begin()) {
        return table.front().coefficient;
    }
    if (apres == table.end()) {
        return table.back().coefficient;
    }
    const CoefficientAge& avant = *std::prev(apres);
    const std::int64_t intervalle = months{apres->age - avant.age}.count();
    const std::int64_t ecoule = (age - months{avant.age}).count();
    const std::int64_t milliemes = avant.coefficient.value() * (intervalle - ecoule) + apres->coefficient.value() * ecoule;
    // Centième le plus proche, égalité vers le haut, puis retour en millièmes.
    return Coefficient{static_cast<Coefficient::rep>((milliemes + 5 * intervalle) / (10 * intervalle) * 10)};
}

months age_en_mois(Date naissance, Date d) noexcept {
    const std::chrono::year_month_day n{naissance};
    const std::chrono::year_month_day e{d};
    const months ecoules = e.year() / e.month() - n.year() / n.month();
    return e.day() < n.day() ? ecoules - months{1} : ecoules;
}

std::expected<BaremesRafp, BaremeLoadError> charger_baremes_rafp(const std::filesystem::path& dossier) {
    BaremesRafp b;
    auto valeurs = charger_valeurs_rafp(dossier / "rafp_valeurs_point.csv");
    if (!valeurs) {
        return std::unexpected(valeurs.error());
    }
    if (const auto lu = charger_coefficients_rafp(dossier / "rafp_coefficients.csv", b); !lu) {
        return std::unexpected(lu.error());
    }
    b.valeurs = std::move(*valeurs);
    return b;
}

std::expected<BaremesFp, BaremeLoadError> charger_baremes_fp(const std::filesystem::path& dossier) {
    BaremesFp b;
    auto parametres = charger_parametres_fp(dossier / "fp_ages_durees.csv");
    if (!parametres) {
        return std::unexpected(parametres.error());
    }
    auto minimum = charger_serie_datee<MontantDateRg, Cents>(dossier / "minimum_garanti.csv");
    if (!minimum) {
        return std::unexpected(minimum.error());
    }
    auto point = charger_serie_datee<MontantDateRg, Cents>(dossier / "point_indice.csv");
    if (!point) {
        return std::unexpected(point.error());
    }
    auto rafp = charger_baremes_rafp(dossier);
    if (!rafp) {
        return std::unexpected(rafp.error());
    }
    b.parametres = std::move(*parametres);
    b.minimum_garanti = std::move(*minimum);
    b.point_indice = std::move(*point);
    b.rafp = std::move(*rafp);
    return b;
}

PartsFp PartsFp::uniformes(Taux sre, Taux primes_sre, Taux primes_cnracl) noexcept {
    PartsFp p;
    p.sre.fill(sre);
    p.groupes[versant_index(VersantFp::Etat)].fill({Groupe{Taux{100'000}, primes_sre}, Groupe{}});
    p.groupes[versant_index(VersantFp::TerritorialHospitalier)].fill(
        {Groupe{Taux{100'000}, primes_cnracl}, Groupe{}});
    return p;
}

double PartsFp::part_sre(Diploma d, int generation) const noexcept {
    const double p = sre[diplome_index(d)].value() / 100'000.0;
    if (cotes_sre.empty()) {
        return p;
    }
    double k = cotes_sre.back().multiplicateur.value() / 1000.0;
    if (generation <= cotes_sre.front().generation) {
        k = cotes_sre.front().multiplicateur.value() / 1000.0;
    } else {
        for (std::size_t i = 1; i < cotes_sre.size(); ++i) {
            const Cote &a = cotes_sre[i - 1], &b = cotes_sre[i];
            if (generation < b.generation) {
                const double f = static_cast<double>(generation - a.generation) / (b.generation - a.generation);
                k = ((1.0 - f) * a.multiplicateur.value() + f * b.multiplicateur.value()) / 1000.0;
                break;
            }
        }
    }
    return p * k / (1.0 - p + p * k);
}

std::expected<PartsFp, BaremeLoadError> charger_parts_fp(const std::filesystem::path& fichier) {
    PartsFp p;
    // Effectifs lus, par régime, diplôme et groupe.
    std::array<std::array<std::array<std::int64_t, 2>, PartsFp::kDiplomes>, 2> effectifs{};
    // regime;diplome;effectif;primes;source, ou cote_sre;generation;multiplicateur;0;source
    const auto lu = parcourir(fichier, 5, [&](const Champs& c) -> std::string {
        if (c[0] == "cote_sre") {
            const auto generation = parse_int<int>(c[1]);
            const auto k = parse_int<Coefficient::rep>(c[2]);
            if (!generation || !k || *k <= 0 || *k > 100'000 || c[3] != "0") {
                return "valeur invalide";
            }
            if (!p.cotes_sre.empty() && p.cotes_sre.back().generation >= *generation) {
                return "générations non croissantes";
            }
            p.cotes_sre.push_back({*generation, Coefficient{*k}});
            return {};
        }
        const auto effectif = parse_int<Count::rep>(c[2]);
        const auto primes = parse_int<Taux::rep>(c[3]);
        if ((c[0] != "sre" && c[0] != "cnracl") || (c[1] != "superieur" && c[1] != "autre") || !effectif || !primes ||
            *effectif <= 0 || *effectif > 100'000'000 || *primes < 0 || *primes >= 100'000) {
            return "valeur invalide";
        }
        const auto v = PartsFp::versant_index(c[0] == "sre" ? VersantFp::Etat : VersantFp::TerritorialHospitalier);
        const std::size_t d = c[1] == "superieur" ? 1U : 0U;
        auto& lus = effectifs[v][d];
        const std::size_t g = lus[0] == 0 ? 0U : 1U;
        if (lus[g] != 0) {
            return "plus de deux groupes pour ce régime et ce diplôme";
        }
        lus[g] = *effectif;
        p.groupes[v][d][g].primes = Taux{*primes};
        return {};
    });
    if (!lu) {
        return std::unexpected(lu.error());
    }
    for (std::size_t d = 0; d < PartsFp::kDiplomes; ++d) {
        std::array<std::int64_t, 2> total{};
        for (std::size_t v = 0; v < 2; ++v) {
            total[v] = effectifs[v][d][0] + effectifs[v][d][1];
            if (total[v] == 0) {
                return std::unexpected(BaremeLoadError{fichier, 0, "régime ou diplôme absent"});
            }
            p.groupes[v][d][0].part = rapport(effectifs[v][d][0], total[v]);
            p.groupes[v][d][1].part = Taux{100'000} - p.groupes[v][d][0].part;
        }
        p.sre[d] = rapport(total[PartsFp::versant_index(VersantFp::Etat)], total[0] + total[1]);
    }
    return p;
}

}  // namespace microsim::legislation
