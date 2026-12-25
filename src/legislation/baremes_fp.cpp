#include "microsim/legislation/baremes_fp.hpp"

#include "baremes_csv.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <iterator>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

namespace microsim::legislation {
namespace {

using namespace baremes_csv;
using std::chrono::months;
using std::chrono::years;

/// Lit `fichier` et passe chaque ligne de `nb_champs` champs à `lire_ligne`, qui renvoie un
/// message d'erreur, ou une chaîne vide si la ligne est acceptée.
template <class LireLigne>
std::expected<void, BaremeLoadError> parcourir(const std::filesystem::path& fichier, std::size_t nb_champs,
                                               LireLigne lire_ligne) {
    const auto texte = lire(fichier);
    if (!texte) {
        return std::unexpected(texte.error());
    }
    const auto ls = lignes(fichier, *texte, nb_champs);
    if (!ls) {
        return std::unexpected(ls.error());
    }
    if (ls->empty()) {
        return std::unexpected(BaremeLoadError{fichier, 0, "aucune ligne"});
    }
    for (const csv::Ligne& l : *ls) {
        if (std::string message = lire_ligne(l.champs); !message.empty()) {
            return std::unexpected(BaremeLoadError{fichier, l.numero, std::move(message)});
        }
    }
    return {};
}

using Champs = std::vector<std::string_view>;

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
struct StatistiqueVersant {
    Count effectif;
    Cents salaire_brut;  ///< primes comprises
    Cents traitement_brut;
};

/// a / b en cent-millièmes, au plus proche (égalité vers le haut). a >= 0, b > 0.
Taux rapport(std::int64_t a, std::int64_t b) noexcept {
    return Taux{static_cast<Taux::rep>((a * 200'000 + b) / (2 * b))};
}

}  // namespace

std::expected<std::vector<LigneParametresFp>, BaremeLoadError> charger_parametres_fp(
    const std::filesystem::path& fichier) {
    std::vector<LigneParametresFp> out;
    // categorie;effet_debut;ne_a_partir_du;age_ouverture;duree;age_annulation;age_surcote;source
    const auto lu = parcourir(fichier, 8, [&out](const Champs& c) -> std::string {
        const bool active = c[0] == "active";
        const auto effet = parse_date(c[1]);
        const auto naissance = parse_date(c[2]);
        const auto ouverture = parse_int<int>(c[3]);
        const auto duree = parse_int<Trimestres::rep>(c[4]);
        const auto annulation = parse_int<int>(c[5]);
        const auto surcote = parse_int<int>(c[6]);
        if ((!active && c[0] != "sedentaire") || !effet || !naissance || !ouverture || !duree || !annulation ||
            !surcote || *ouverture <= 0 || *duree <= 0) {
            return "valeur invalide";
        }
        if (*annulation < *ouverture || *surcote < *ouverture) {
            return "âge d'annulation ou de surcote inférieur à l'âge d'ouverture";
        }
        const LigneParametresFp ligne{
            active ? CategorieFp::Active : CategorieFp::Sedentaire, *effet, *naissance,
            ParametresFp{months{*ouverture}, Trimestres{*duree}, months{*annulation}, months{*surcote}}};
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
    if (de_categorie.empty()) {
        return std::nullopt;
    }
    const auto apres = std::ranges::upper_bound(de_categorie, effet, {}, &LigneParametresFp::effet_debut);
    const Date redaction =
        apres == de_categorie.begin() ? de_categorie.front().effet_debut : std::prev(apres)->effet_debut;
    const auto generations = std::ranges::equal_range(de_categorie, redaction, {}, &LigneParametresFp::effet_debut);
    const auto it = std::ranges::upper_bound(generations, naissance, {}, &LigneParametresFp::ne_a_partir_du);
    return (it == generations.begin() ? it : std::prev(it))->parametres;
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

std::expected<PartsFp, BaremeLoadError> charger_parts_fp(const std::filesystem::path& fichier) {
    std::array<std::optional<StatistiqueVersant>, 3> versants;
    // versant;effectif;salaire_brut_mensuel_cents;traitement_brut_mensuel_cents;source
    const auto lu = parcourir(fichier, 5, [&versants](const Champs& c) -> std::string {
        constexpr std::array<std::string_view, 3> kNoms{"fpe", "fpt", "fph"};
        const auto nom = std::ranges::find(kNoms, c[0]);
        const auto effectif = parse_int<Count::rep>(c[1]);
        const auto salaire = parse_int<Cents::rep>(c[2]);
        const auto traitement = parse_int<Cents::rep>(c[3]);
        if (nom == kNoms.end() || !effectif || !salaire || !traitement || *effectif <= 0 || *traitement <= 0 ||
            *salaire < *traitement) {
            return "valeur invalide";
        }
        const auto k = static_cast<std::size_t>(std::distance(kNoms.begin(), nom));
        if (versants[k]) {
            return "versant déjà lu";
        }
        versants[k] = StatistiqueVersant{Count{*effectif}, Cents{*salaire}, Cents{*traitement}};
        return {};
    });
    if (!lu) {
        return std::unexpected(lu.error());
    }
    if (!versants[0] || !versants[1] || !versants[2]) {
        return std::unexpected(BaremeLoadError{fichier, 0, "versant absent"});
    }
    const StatistiqueVersant &etat = *versants[0], &territoriale = *versants[1], &hospitaliere = *versants[2];
    const std::int64_t cnracl = territoriale.effectif.value() + hospitaliere.effectif.value();
    // Sommes pondérées par les effectifs : au plus 10^7 agents × 10^6 centimes × 2·10^5.
    const auto somme = [&](auto montant) {
        return territoriale.effectif.value() * (territoriale.*montant).value() +
               hospitaliere.effectif.value() * (hospitaliere.*montant).value();
    };
    const std::int64_t salaires = somme(&StatistiqueVersant::salaire_brut);
    const std::int64_t traitements = somme(&StatistiqueVersant::traitement_brut);
    return PartsFp{rapport(etat.effectif.value(), etat.effectif.value() + cnracl),
                   rapport((etat.salaire_brut - etat.traitement_brut).value(), etat.salaire_brut.value()),
                   rapport(salaires - traitements, salaires)};
}

}  // namespace microsim::legislation
