#include "microsim/legislation/baremes_rg.hpp"

#include "microsim/legislation/baremes_fp.hpp"
#include "microsim/legislation/baremes_transitions.hpp"

#include "baremes_csv.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <span>
#include <string>

namespace microsim::legislation {
namespace {

using namespace baremes_csv;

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
    auto fonction_publique = charger_parametres_fp(dossier / "fp_ages_durees.csv");
    if (!fonction_publique) {
        return std::unexpected(fonction_publique.error());
    }
    auto rafp = charger_baremes_rafp(dossier);
    if (!rafp) {
        return std::unexpected(rafp.error());
    }
    auto minimum_garanti = charger_montants_dates(dossier / "minimum_garanti.csv");
    if (!minimum_garanti) {
        return std::unexpected(minimum_garanti.error());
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
                     std::move(*aspa),
                     std::move(*fonction_publique),
                     std::move(*rafp),
                     std::move(*minimum_garanti)};
}

std::optional<RegleCarriereLongue> regle_carriere_longue(std::span<const LigneCarriereLongue> lignes,
                                                         DebutAvant debut, Date naissance, Date effet) noexcept {
    const auto apres = std::ranges::upper_bound(lignes, effet, {}, &LigneCarriereLongue::effet_debut);
    if (apres == lignes.begin()) {
        return std::nullopt;
    }
    const auto redaction =
        std::ranges::equal_range(lignes, std::prev(apres)->effet_debut, {}, &LigneCarriereLongue::effet_debut);
    const auto generations = std::ranges::equal_range(redaction, debut, {}, &LigneCarriereLongue::debut);
    const auto it = std::ranges::upper_bound(generations, naissance, {}, &LigneCarriereLongue::ne_a_partir_du);
    return it == generations.begin() ? std::nullopt : std::optional{std::prev(it)->regle};
}

std::optional<Trimestres> duree_requise_avant_2023(std::span<const DureeRequise> lignes, Date naissance) noexcept {
    const auto it = std::ranges::upper_bound(lignes, naissance, {}, &DureeRequise::ne_a_partir_du);
    return it == lignes.begin() ? std::nullopt : std::optional{std::prev(it)->duree};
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
    const auto rafp =
        valeurs_rafp_en_vigueur(publies.rafp.valeurs, un_janvier(kDerniereReferenceBaremes));
    if (!rafp) {
        return erreur("valeurs du point de la RAFP absentes (rafp_valeurs_point.csv)");
    }
    // La ligne de 2026 même, et non la dernière en vigueur : c'est la seule lue, les
    // précédentes sont calculées.
    const auto minimum_garanti = std::ranges::find(
        publies.minimum_garanti, un_janvier(kDerniereReferenceBaremes), &MontantDateRg::effet);
    if (minimum_garanti == publies.minimum_garanti.end()) {
        return erreur("minimum garanti de 2026 absent (minimum_garanti.csv)");
    }
    if (premiere > derniere || !indices.couvre(premiere - years{1}) || !indices.couvre(derniere)) {
        return erreur("indices macro trop courts pour la plage demandée");
    }
    // Coefficient en millièmes, au plus proche (égalité loin de zéro).
    const auto milliemes = [](double ratio) {
        return Coefficient{static_cast<Coefficient::rep>(std::llround(1000.0 * ratio))};
    };

    BaremesRg out;
    out.carriere_longue = publies.carriere_longue;
    out.duree_avant_2023 = publies.duree_avant_2023;
    out.progressive = publies.progressive;
    if (publies.cumul) {
        auto seuil = projeter_seuil_cumul(publies.cumul->seuil_annuel, indices, premiere, derniere);
        if (!seuil) {
            return std::unexpected(std::move(seuil.error()));
        }
        out.cumul = publies.cumul;
        out.cumul_seuil = std::move(*seuil);
    }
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
    // Fonction publique : le droit en vigueur ne change plus après la dernière génération.
    out.fonction_publique = publies.fonction_publique;
    // RAFP : ses deux valeurs suivent les prix de l'année précédente, depuis 2026. Les
    // coefficients d'âge, qui dépendent des tables de mortalité du régime, sont constants.
    out.rafp.majoration = publies.rafp.majoration;
    out.rafp.capital = publies.rafp.capital;
    out.rafp.capital_conjoint = publies.rafp.capital_conjoint;
    for (Year t = premiere; t <= derniere; t += years{1}) {
        const double prix = indices.prix(t - years{1}) / indices.prix(kDerniereReferenceBaremes - years{1});
        const auto valeur = [prix](ValeurPointRafp v) {
            return ValeurPointRafp{
                static_cast<ValeurPointRafp::rep>(std::llround(static_cast<double>(v.value()) * prix))};
        };
        out.rafp.valeurs.push_back(ValeursRafpDatees{un_janvier(t), valeur(rafp->acquisition), valeur(rafp->service)});
        // Minimum garanti : mêmes prix, même année de départ.
        out.minimum_garanti.push_back(
            MontantDateRg{un_janvier(t), macro::en_euros_courants(minimum_garanti->montant, prix)});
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
