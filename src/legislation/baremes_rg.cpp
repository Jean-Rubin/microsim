#include "microsim/legislation/baremes_rg.hpp"

#include "../core/semicolon_csv.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <span>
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

std::expected<std::vector<MontantDateRg>, BaremeLoadError> charger_montants_dates(
    const std::filesystem::path& fichier) {
    return charger_serie_datee<MontantDateRg, Cents>(fichier);
}

/// Série datée de deux montants, le second au moins égal au premier :
/// minimum_contributif.csv (simple, majoré) et aspa.csv (seul, couple).
template <class Ligne>
std::expected<std::vector<Ligne>, BaremeLoadError> charger_deux_montants(const std::filesystem::path& fichier) {
    const auto texte = lire(fichier);
    if (!texte) {
        return std::unexpected(texte.error());
    }
    const auto ls = lignes(fichier, *texte, 4);
    if (!ls) {
        return std::unexpected(ls.error());
    }
    std::vector<Ligne> out;
    for (const csv::Ligne& l : *ls) {
        const auto effet = parse_date(l.champs[0]);
        const auto premier = parse_int<std::int64_t>(l.champs[1]);
        const auto second = parse_int<std::int64_t>(l.champs[2]);
        if (!effet || !premier || !second || *premier <= 0 || *second < *premier || l.champs[3].empty()) {
            return std::unexpected(BaremeLoadError{fichier, l.numero, "valeur invalide"});
        }
        if (!out.empty() && *effet <= out.back().effet) {
            return std::unexpected(BaremeLoadError{fichier, l.numero, "dates d'effet non croissantes"});
        }
        out.push_back(Ligne{*effet, Cents{*premier}, Cents{*second}});
    }
    if (out.empty()) {
        return std::unexpected(BaremeLoadError{fichier, 0, "aucune ligne"});
    }
    return out;
}

/// Convention du COR pour la valeur d'achat du point (rapport de juin 2026, p. 62 ;
/// docs/sources-J3.md, § 6) : à partir de cette année, croissance du salaire moyen
/// diminuée de ce nombre de points.
constexpr Year kDebutConventionPoint{2038};
constexpr double kSousIndexationPoint = 0.0086;
/// Valeur de service : même convention à partir de 2038 ; de 2027 à 2037, un autre écart
/// au salaire moyen.
constexpr double kSousIndexationServiceAvant2038 = 0.0116;

}  // namespace

std::optional<Cents> montant_en_vigueur(std::span<const MontantDateRg> serie, Date d) noexcept {
    const auto it = std::ranges::upper_bound(serie, d, {}, &MontantDateRg::effet);
    return it == serie.begin() ? std::nullopt : std::optional<Cents>{std::prev(it)->montant};
}

std::optional<MinimumContributifDate> minimum_en_vigueur(std::span<const MinimumContributifDate> serie,
                                                         Date d) noexcept {
    const auto it = std::ranges::upper_bound(serie, d, {}, &MinimumContributifDate::effet);
    return it == serie.begin() ? std::nullopt : std::optional<MinimumContributifDate>{*std::prev(it)};
}

std::optional<AspaDatee> aspa_en_vigueur(std::span<const AspaDatee> serie, Date d) noexcept {
    const auto it = std::ranges::upper_bound(serie, d, {}, &AspaDatee::effet);
    return it == serie.begin() ? std::nullopt : std::optional<AspaDatee>{*std::prev(it)};
}

std::optional<ValeurPoint> valeur_point_en_vigueur(std::span<const ValeurPointDatee> serie, Date d) noexcept {
    const auto it = std::ranges::upper_bound(serie, d, {}, &ValeurPointDatee::effet);
    return it == serie.begin() ? std::nullopt : std::optional<ValeurPoint>{std::prev(it)->valeur};
}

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
    auto minimum = charger_montants_dates(dossier / "reversion_minimum.csv");
    if (!minimum) {
        return std::unexpected(minimum.error());
    }
    auto plafond_majoration = charger_montants_dates(dossier / "reversion_plafond_majoration.csv");
    if (!plafond_majoration) {
        return std::unexpected(plafond_majoration.error());
    }
    auto valeur_achat = charger_serie_datee<ValeurPointDatee, ValeurPoint>(dossier / "agirc_arrco_valeur_achat.csv");
    if (!valeur_achat) {
        return std::unexpected(valeur_achat.error());
    }
    auto valeur_service =
        charger_serie_datee<ValeurPointDatee, ValeurPoint>(dossier / "agirc_arrco_valeur_service.csv");
    if (!valeur_service) {
        return std::unexpected(valeur_service.error());
    }
    auto plafond_enfants = charger_montants_dates(dossier / "agirc_arrco_plafond_majoration.csv");
    if (!plafond_enfants) {
        return std::unexpected(plafond_enfants.error());
    }
    auto minimum_contributif = charger_deux_montants<MinimumContributifDate>(dossier / "minimum_contributif.csv");
    if (!minimum_contributif) {
        return std::unexpected(minimum_contributif.error());
    }
    auto plafond_minimum = charger_montants_dates(dossier / "minimum_contributif_plafond.csv");
    if (!plafond_minimum) {
        return std::unexpected(plafond_minimum.error());
    }
    auto aspa = charger_deux_montants<AspaDatee>(dossier / "aspa.csv");
    if (!aspa) {
        return std::unexpected(aspa.error());
    }
    return BaremesRg{std::move(*annuel),
                     std::move(*coefficients),
                     {},
                     std::move(*minimum),
                     std::move(*plafond_majoration),
                     std::move(*valeur_achat),
                     std::move(*valeur_service),
                     std::move(*plafond_enfants),
                     std::move(*minimum_contributif),
                     std::move(*plafond_minimum),
                     std::move(*aspa)};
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
    const auto un_janvier = [](Year y) { return Date{std::chrono::sys_days{y / std::chrono::January / 1}}; };
    const auto minimum = montant_en_vigueur(publies.reversion_minimum, un_janvier(indices.annee_base()));
    const auto plafond_majoration =
        montant_en_vigueur(publies.reversion_plafond_majoration, un_janvier(indices.annee_base()));
    if (!minimum || !plafond_majoration) {
        return erreur("année de base antérieure aux séries de la réversion (reversion_*.csv)");
    }
    const auto valeur_achat =
        valeur_point_en_vigueur(publies.agirc_arrco_valeur_achat, un_janvier(indices.annee_base()));
    if (!valeur_achat) {
        return erreur("année de base antérieure à la valeur d'achat du point (agirc_arrco_valeur_achat.csv)");
    }
    const Date fin_reference{std::chrono::sys_days{kDerniereReferenceBaremes / std::chrono::December / 31}};
    const auto valeur_service = valeur_point_en_vigueur(publies.agirc_arrco_valeur_service, fin_reference);
    const auto plafond_enfants = montant_en_vigueur(publies.agirc_arrco_plafond_majoration, fin_reference);
    if (!valeur_service || !plafond_enfants) {
        return erreur("valeur de service du point absente (agirc_arrco_valeur_service.csv, _plafond_majoration.csv)");
    }
    const Date reference_minimum = un_janvier(kReferenceMinimumContributif);
    const auto minimum_contributif = minimum_en_vigueur(publies.minimum_contributif, reference_minimum);
    const auto plafond_minimum = montant_en_vigueur(publies.minimum_contributif_plafond, reference_minimum);
    if (!minimum_contributif || !plafond_minimum) {
        return erreur("minimum contributif de 2024 absent (minimum_contributif.csv, minimum_contributif_plafond.csv)");
    }
    static_assert(kReferenceMinimumContributif < kDerniereReferenceBaremes);
    const auto aspa = aspa_en_vigueur(publies.aspa, un_janvier(indices.annee_base()));
    if (!aspa) {
        return erreur("année de base antérieure à la série de l'ASPA (aspa.csv)");
    }
    if (!indices.couvre(kDerniereReferenceBaremes)) {
        return erreur("indices macro trop courts : ils doivent couvrir " +
                      std::to_string(static_cast<int>(kDerniereReferenceBaremes)) +
                      ", dernière valeur publiée du point");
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
    // Séries de la réversion : prix de l'année précédant `premiere`, puis revalorisation
    // des pensions, tronquée au centime comme dans les séries publiées.
    const auto projeter = [&](Cents valeur_de_base) {
        Cents v{static_cast<Cents::rep>(
            std::floor(static_cast<double>(valeur_de_base.value()) * indices.prix(premiere - years{1})))};
        std::vector<MontantDateRg> serie{{un_janvier(premiere), v}};
        for (const RevalorisationPensionsRg& r : out.revalorisation_pensions) {
            v = Cents{v.value() * r.coefficient.value() / 1000};
            serie.push_back(MontantDateRg{un_janvier(r.annee), v});
        }
        return serie;
    };
    out.reversion_minimum = projeter(*minimum);
    out.reversion_plafond_majoration = projeter(*plafond_majoration);
    // Minimum contributif et son plafond : ils suivent le salaire moyen, comme le SMIC du
    // modèle. Une seule multiplication depuis 2024 : pas d'arrondis enchaînés.
    for (Year t = premiere; t <= derniere; t += years{1}) {
        const double evolution_minimum = indices.salaire(t) / indices.salaire(kReferenceMinimumContributif);
        out.minimum_contributif.push_back(
            MinimumContributifDate{un_janvier(t), macro::en_euros_courants(minimum_contributif->simple, evolution_minimum),
                                   macro::en_euros_courants(minimum_contributif->majore, evolution_minimum)});
        out.minimum_contributif_plafond.push_back(
            MontantDateRg{un_janvier(t), macro::en_euros_courants(*plafond_minimum, evolution_minimum)});
    }
    // ASPA : elle suit les prix de l'année précédente, depuis l'année de base.
    for (Year t = premiere; t <= derniere; t += years{1}) {
        const double prix = indices.prix(t - years{1});
        out.aspa.push_back(AspaDatee{un_janvier(t), macro::en_euros_courants(aspa->seul, prix),
                                     macro::en_euros_courants(aspa->couple, prix)});
    }
    // Valeur d'achat du point : elle suit le salaire moyen de l'année précédente. Les
    // évolutions se composent sans arrondi ; seule la valeur de chaque année est arrondie.
    double evolution = indices.salaire(premiere - years{1});
    for (Year t = premiere; t <= derniere; t += years{1}) {
        if (t > premiere) {
            const double salaire = indices.salaire(t - years{1}) / indices.salaire(t - years{2});
            evolution *= t >= kDebutConventionPoint ? salaire - kSousIndexationPoint : salaire;
        }
        out.agirc_arrco_valeur_achat.push_back(ValeurPointDatee{
            un_janvier(t), ValeurPoint{static_cast<ValeurPoint::rep>(
                               std::llround(static_cast<double>(valeur_achat->value()) * evolution))}});
    }
    // Valeur de service. `niveau` : valeur au 1er novembre de y, rapportée à celle de
    // l'année de référence ; elle s'applique au 1er janvier y + 1.
    const auto niveau_apres = [&](Year y, double precedent) {
        const double ecart = y >= kDebutConventionPoint ? kSousIndexationPoint : kSousIndexationServiceAvant2038;
        return precedent * (indices.salaire(y) / indices.salaire(y - years{1}) - ecart);
    };
    double niveau = 1.0;
    for (Year y = kDerniereReferenceBaremes + years{1}; y < premiere; y += years{1}) {
        niveau = niveau_apres(y, niveau);
    }
    for (Year t = premiere; t <= derniere; t += years{1}) {
        const Year y = t - years{1};
        if (y <= kDerniereReferenceBaremes) {
            niveau = indices.prix(y) / indices.prix(kDerniereReferenceBaremes);
        } else if (t > premiere) {
            niveau = niveau_apres(y, niveau);
        }
        const auto valeur =
            static_cast<ValeurPoint::rep>(std::llround(static_cast<double>(valeur_service->value()) * niveau));
        out.agirc_arrco_valeur_service.push_back(ValeurPointDatee{un_janvier(t), ValeurPoint{valeur}});
        out.agirc_arrco_plafond_majoration.push_back(
            MontantDateRg{un_janvier(t), macro::en_euros_courants(*plafond_enfants, niveau)});
    }
    return out;
}

}  // namespace microsim::legislation
