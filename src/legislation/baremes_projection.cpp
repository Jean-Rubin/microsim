// Barèmes de simulation : séries publiées, prolongées par les indices macroéconomiques
// (EAD-015 ; conventions dans baremes_rg.hpp, baremes_depuis_hypotheses).

#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/baremes_transitions.hpp"
#include "microsim/population/points_agirc.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace microsim::legislation {
namespace {

using std::chrono::years;

/// Convention du COR pour le point Agirc-Arrco (rapport de juin 2026, p. 62 ; docs/sources-J3.md,
/// § 6). Valeur d'achat : à partir de cette année, croissance du salaire moyen diminuée de ce
/// nombre de points.
constexpr Year kDebutConventionPoint{2038};
/// Heures de SMIC de l'assiette mensuelle de l'AVPF (R. 381-3 CSS, LEGIARTI000047961951).
constexpr std::int64_t kHeuresMensuellesAvpf = 169;
constexpr double kSousIndexationPoint = 0.0086;
/// Valeur de service : même convention à partir de 2038 ; de 2027 à 2037, un autre écart au
/// salaire moyen.
constexpr double kSousIndexationServiceAvant2038 = 0.0116;

/// Un point de l'Agirc, en points du régime unifié.
constexpr double kValeurPointAgirc = static_cast<double>(kPointAgircMilliardiemes) / 1e9;

[[nodiscard]] Date un_janvier(Year y) noexcept { return std::chrono::sys_days{y / std::chrono::January / 1}; }

[[nodiscard]] Year annee_de(Date d) noexcept { return std::chrono::year_month_day{d}.year(); }

[[nodiscard]] std::unexpected<BaremeLoadError> erreur(std::string message) {
    return std::unexpected(BaremeLoadError{{}, 0, std::move(message)});
}

/// Coefficient en millièmes, au plus proche (égalité loin de zéro).
[[nodiscard]] Coefficient milliemes(double ratio) noexcept {
    return Coefficient{static_cast<Coefficient::rep>(std::llround(1000.0 * ratio))};
}

/// Revalorisation du 1er janvier t sur les prix de l'année précédente, arrondie au millième.
[[nodiscard]] RevalorisationDatee revalorisation_projetee(const macro::IndicesMacro& indices, Year t) noexcept {
    return {un_janvier(t), Taux{100 * milliemes(indices.revalorisation(t)).value()}};
}

[[nodiscard]] Cents revalorise_tronque(Cents v, Taux coefficient) noexcept {
    return Cents{v.value() * coefficient.value() / 100'000};
}

template <class Valeur>
[[nodiscard]] Valeur valeur_projetee(Valeur v, double evolution) noexcept {
    return Valeur{static_cast<typename Valeur::rep>(std::llround(static_cast<double>(v.value()) * evolution))};
}

/// Évolution de la valeur d'achat du point au 1er janvier t.
[[nodiscard]] double evolution_achat(const macro::IndicesMacro& indices, Year t) noexcept {
    const double salaire = indices.salaire(t - years{1}) / indices.salaire(t - years{2});
    return t >= kDebutConventionPoint ? salaire - kSousIndexationPoint : salaire;
}

/// Évolution de la valeur de service du point au 1er novembre de y, après la dernière publiée.
[[nodiscard]] double evolution_service(const macro::IndicesMacro& indices, Year y) noexcept {
    const double ecart = y >= kDebutConventionPoint ? kSousIndexationPoint : kSousIndexationServiceAvant2038;
    return indices.salaire(y) / indices.salaire(y - years{1}) - ecart;
}

/// Aucune valeur observée : euros constants jusqu'à l'année de base, puis indices.
std::expected<BaremesRg, BaremeLoadError> depuis_les_indices(const BaremesRg& publies,
                                                             const macro::IndicesMacro& indices, Year premiere,
                                                             Year derniere) {
    const ValeursAnnuellesRg* base = publies.valeurs(indices.annee_base());
    if (base == nullptr) {
        return erreur("année de base absente des valeurs publiées (pass_smic.csv)");
    }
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
                                                macro::en_euros_courants(base->smic_horaire_1er_janvier, iw),
                                                std::nullopt,
                                                macro::en_euros_courants(base->assiette_avpf_mensuelle, iw)});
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
        out.revalorisation_pensions.push_back(revalorisation_projetee(indices, t));
    }
    out.revalorisation_salaires = out.revalorisation_pensions;
    out.revalorisation_pensions_publiques = out.revalorisation_pensions;
    // Séries de la réversion : prix de l'année précédant `premiere`, puis revalorisation
    // des pensions, tronquée au centime comme dans les séries publiées.
    const auto projeter = [&](Cents valeur_de_base) {
        Cents v{static_cast<Cents::rep>(
            std::floor(static_cast<double>(valeur_de_base.value()) * indices.prix(premiere - years{1})))};
        std::vector<MontantDateRg> serie{{un_janvier(premiere), v}};
        for (const RevalorisationDatee& r : out.revalorisation_pensions) {
            v = revalorise_tronque(v, r.coefficient);
            serie.push_back(MontantDateRg{r.effet, v});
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
    // Seuils de CSG : mêmes prix, même année de départ, aux dates publiées seulement (le coefficient de
    // solidarité ne vaut que pour des effets de 2019 à 2023). Aucun si la série commence après l'année de base.
    if (const auto csg = seuils_csg_en_vigueur(publies.csg_retraite, un_janvier(indices.annee_base()))) {
        for (const SeuilsCsgRetraite& x : publies.csg_retraite) {
            if (annee_de(x.effet) < premiere || annee_de(x.effet) > derniere) {
                continue;
            }
            const double prix = indices.prix(annee_de(x.effet) - years{1});
            out.csg_retraite.push_back({x.effet, macro::en_euros_courants(csg->exoneration, prix),
                                        macro::en_euros_courants(csg->exoneration_demi_part, prix),
                                        macro::en_euros_courants(csg->taux_reduit, prix),
                                        macro::en_euros_courants(csg->taux_reduit_demi_part, prix)});
        }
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
        out.rafp.valeurs.push_back(ValeursRafpDatees{un_janvier(t), valeur_projetee(rafp->acquisition, prix),
                                                     valeur_projetee(rafp->service, prix)});
        // Minimum garanti : mêmes prix, même année de départ.
        out.minimum_garanti.push_back(
            MontantDateRg{un_janvier(t), macro::en_euros_courants(minimum_garanti->montant, prix)});
    }
    // Valeur d'achat du point : elle suit le salaire moyen de l'année précédente. Les
    // évolutions se composent sans arrondi ; seule la valeur de chaque année est arrondie.
    double evolution = indices.salaire(premiere - years{1});
    for (Year t = premiere; t <= derniere; t += years{1}) {
        if (t > premiere) {
            evolution *= evolution_achat(indices, t);
        }
        out.agirc_arrco_valeur_achat.push_back(ValeurPointDatee{
            un_janvier(t), valeur_projetee(*valeur_achat, evolution)});
    }
    // Agirc : sans série observée, un point vaut toujours la même part d'un point Arrco, celle de 2019.
    for (const ValeurPointDatee& x : out.agirc_arrco_valeur_achat) {
        if (annee_de(x.effet) < kPremiereAnneeUnifiee) {
            out.agirc_valeur_achat.push_back({x.effet, valeur_projetee(x.valeur, kValeurPointAgirc)});
        }
    }
    // Valeur de service. `niveau` : valeur au 1er novembre de y, rapportée à celle de
    // l'année de référence ; elle s'applique au 1er janvier y + 1.
    const auto niveau_apres = [&](Year y, double precedent) {
        return precedent * evolution_service(indices, y);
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
        out.agirc_arrco_valeur_service.push_back(ValeurPointDatee{un_janvier(t), valeur_projetee(*valeur_service, niveau)});
        out.agirc_arrco_plafond_majoration.push_back(
            MontantDateRg{un_janvier(t), macro::en_euros_courants(*plafond_enfants, niveau)});
        if (t < kPremiereAnneeUnifiee) {
            out.agirc_valeur_service.push_back(
                {un_janvier(t), valeur_projetee(out.agirc_arrco_valeur_service.back().valeur, kValeurPointAgirc)});
        }
    }
    return out;
}

/// Ajoute au début de `serie` une ligne par 1er janvier, de `premiere` à la première date publiée :
/// `ramener(ligne publiée, t)` en donne la valeur.
template <class Ligne, class Ramener>
void ramener_avant(std::vector<Ligne>& serie, Year premiere, Ramener ramener) {
    std::vector<Ligne> avant;
    for (Year t = premiere; un_janvier(t) < serie.front().effet; t += years{1}) {
        avant.push_back(ramener(serie.front(), t));
    }
    serie.insert(serie.begin(), avant.begin(), avant.end());
}

/// Valeurs publiées jusqu'en 2026, à leurs dates, puis projections.
std::expected<BaremesRg, BaremeLoadError> publies_puis_projetes(const BaremesRg& publies,
                                                                const macro::IndicesMacro& indices, Year premiere,
                                                                Year derniere) {
    constexpr Year kDerniere = kDerniereReferenceBaremes;
    const Date reference = un_janvier(kDerniere);
    const Date fin_reference{std::chrono::sys_days{kDerniere / std::chrono::December / 31}};
    const ValeursAnnuellesRg* annuel = publies.valeurs(kDerniere);
    const auto premier_smic = std::ranges::find_if(
        publies.annuel, [](const ValeursAnnuellesRg& v) { return v.smic_horaire_1er_janvier > Cents{0}; });
    if (annuel == nullptr || publies.annuel.back().annee != kDerniere || premier_smic == publies.annuel.end()) {
        return erreur("les séries du PASS et du SMIC doivent finir en 2026 (pass_smic.csv)");
    }
    const auto finit_en_reference = [&](const auto& serie) {
        return !serie.empty() && serie.back().effet >= reference && serie.back().effet <= fin_reference;
    };
    if (!finit_en_reference(publies.revalorisation_pensions) || !finit_en_reference(publies.revalorisation_salaires) ||
        !finit_en_reference(publies.revalorisation_pensions_publiques) ||
        !finit_en_reference(publies.reversion_minimum) || !finit_en_reference(publies.reversion_plafond_majoration) ||
        !finit_en_reference(publies.agirc_arrco_valeur_achat) || !finit_en_reference(publies.agirc_arrco_valeur_service) ||
        !finit_en_reference(publies.agirc_arrco_plafond_majoration) || !finit_en_reference(publies.minimum_contributif) ||
        !finit_en_reference(publies.minimum_contributif_plafond) || !finit_en_reference(publies.aspa) ||
        !finit_en_reference(publies.rafp.valeurs) || !finit_en_reference(publies.minimum_garanti)) {
        return erreur("chaque série de barèmes doit finir par une valeur de 2026");
    }
    if (publies.agirc_valeur_achat.empty() || publies.agirc_valeur_service.empty()) {
        return erreur("valeurs du point de l'Agirc absentes (agirc_valeur_achat.csv, agirc_valeur_service.csv)");
    }
    if (publies.coefficients.empty() || publies.coefficients.back().effet_debut != reference) {
        return erreur("table des coefficients de 2026 absente (coefficients_salaires.csv)");
    }

    BaremesRg out = publies;
    if (publies.cumul) {
        auto seuil = projeter_seuil_cumul(publies.cumul->seuil_annuel, indices, premiere, derniere);
        if (!seuil) {
            return std::unexpected(std::move(seuil.error()));
        }
        out.cumul_seuil = std::move(*seuil);
    }

    // --- Avant les séries publiées ----------------------------------------------------------
    // Rapport des prix de l'année qui précède t à ceux de l'année qui précède la première valeur.
    const auto prix_avant = [&](Date publiee, Year t) {
        return indices.prix(t - years{1}) / indices.prix(annee_de(publiee) - years{1});
    };
    const auto montant_avant = [&](const MontantDateRg& x, Year t) {
        return MontantDateRg{un_janvier(t), macro::en_euros_courants(x.montant, prix_avant(x.effet, t))};
    };
    // Les indices peuvent ne pas couvrir les années d'avant `premiere`, qui ne servent pas.
    std::erase_if(out.annuel, [&](const ValeursAnnuellesRg& v) { return v.annee < premiere; });
    if (out.annuel.empty()) {
        return erreur("les barèmes de simulation doivent commencer au plus tard en 2026");
    }
    for (ValeursAnnuellesRg& v : out.annuel) {
        if (v.smic_horaire_1er_janvier == Cents{0}) {
            v.smic_horaire_1er_janvier =
                macro::en_euros_courants(premier_smic->smic_horaire_1er_janvier,
                                         indices.salaire(v.annee) / indices.salaire(premier_smic->annee));
        }
    }
    const ValeursAnnuellesRg premier = out.annuel.front();
    std::vector<ValeursAnnuellesRg> avant;
    for (Year y = premiere; y < premier.annee; y += years{1}) {
        const double evolution = indices.salaire(y) / indices.salaire(premier.annee);
        avant.push_back({y, macro::en_euros_courants(premier.plafond_annuel, evolution),
                         macro::en_euros_courants(premier.smic_horaire_1er_janvier, evolution),
                         premier.salaire_validant_un_trimestre});
    }
    out.annuel.insert(out.annuel.begin(), avant.begin(), avant.end());
    for (ValeursAnnuellesRg& v : out.annuel) {
        v.smic_horaire_1er_janvier = std::max(v.smic_horaire_1er_janvier, Cents{1});  // un centime au moins
    }
    ramener_avant(out.reversion_minimum, premiere, montant_avant);
    ramener_avant(out.reversion_plafond_majoration, premiere, montant_avant);
    ramener_avant(out.minimum_garanti, premiere, montant_avant);
    ramener_avant(out.minimum_contributif, premiere, [&](const MinimumContributifDate& x, Year t) {
        const double prix = prix_avant(x.effet, t);
        return MinimumContributifDate{un_janvier(t), macro::en_euros_courants(x.simple, prix),
                                      macro::en_euros_courants(x.majore, prix)};
    });
    ramener_avant(out.aspa, premiere, [&](const AspaDatee& x, Year t) {
        const double prix = prix_avant(x.effet, t);
        return AspaDatee{un_janvier(t), macro::en_euros_courants(x.seul, prix), macro::en_euros_courants(x.couple, prix)};
    });
    ramener_avant(out.agirc_arrco_plafond_majoration, premiere, montant_avant);
    for (auto* serie : {&out.agirc_arrco_valeur_service, &out.agirc_valeur_service}) {
        ramener_avant(*serie, premiere, [&](const ValeurPointDatee& x, Year t) {
            return ValeurPointDatee{un_janvier(t), valeur_projetee(x.valeur, prix_avant(x.effet, t))};
        });
    }
    // La valeur d'achat du point suit le salaire moyen de l'année. Sur celui de l'année précédente, comme en projection, elle donnerait plus de
    // points à chaque salaire quand les prix montent vite.
    const auto salaire_avant = [&](Date publiee, Year t) { return indices.salaire(t) / indices.salaire(annee_de(publiee)); };
    for (auto* serie : {&out.agirc_arrco_valeur_achat, &out.agirc_valeur_achat}) {
        ramener_avant(*serie, premiere, [&](const ValeurPointDatee& x, Year t) {
            return ValeurPointDatee{un_janvier(t), valeur_projetee(x.valeur, salaire_avant(x.effet, t))};
        });
    }
    for (TableCoefficientsRg& t : out.coefficients) {
        const int manquantes = static_cast<int>(t.premiere_annee) - static_cast<int>(premiere);
        if (manquantes > 0) {
            t.coefficients.insert(t.coefficients.begin(), static_cast<std::size_t>(manquantes), t.coefficients.front());
            t.premiere_annee = premiere;
        }
    }
    // Avant la première table et la première revalorisation (1949), des coefficients neutres : la
    // réversion d'un assuré mort jeune se liquide dès son décès, même si le survivant est trop
    // jeune pour la toucher. Ils n'ont pas d'effet, le salaire annuel moyen ne retenant que les
    // salaires postérieurs à 1947.
    const Date premiere_table = out.coefficients.front().effet_debut;
    if (un_janvier(premiere) < premiere_table) {
        const Date fin = premiere_table - std::chrono::days{1};
        const int n = static_cast<int>(annee_de(fin)) - static_cast<int>(premiere);
        out.coefficients.insert(out.coefficients.begin(),
                                TableCoefficientsRg{un_janvier(premiere), fin, premiere,
                                                    std::vector<Coefficient>(static_cast<std::size_t>(std::max(n, 0)),
                                                                             Coefficient{1000})});
    }
    for (auto* serie : {&out.revalorisation_pensions, &out.revalorisation_salaires, &out.revalorisation_pensions_publiques}) {
        if (un_janvier(premiere) < serie->front().effet) {
            serie->insert(serie->begin(), RevalorisationDatee{un_janvier(premiere), Taux{100'000}});
        }
    }

    // --- Après 2026 -------------------------------------------------------------------------
    // Présentes : chaque série finit en 2026 et commence avant.
    const auto minimum = minimum_en_vigueur(publies.minimum_contributif, reference);
    const auto plafond_minimum = montant_en_vigueur(publies.minimum_contributif_plafond, reference);
    const auto aspa = aspa_en_vigueur(publies.aspa, reference);
    const auto rafp = valeurs_rafp_en_vigueur(publies.rafp.valeurs, reference);
    const auto minimum_garanti = montant_en_vigueur(publies.minimum_garanti, reference);
    const auto achat = valeur_point_en_vigueur(publies.agirc_arrco_valeur_achat, reference);
    if (!minimum || !plafond_minimum || !aspa || !rafp || !minimum_garanti || !achat) {
        return erreur("chaque série de barèmes doit avoir une valeur au 1er janvier 2026");
    }
    const Cents dernier_plafond = publies.minimum_contributif_plafond.back().montant;
    const ValeurPoint service = publies.agirc_arrco_valeur_service.back().valeur;
    const Cents plafond_enfants = publies.agirc_arrco_plafond_majoration.back().montant;
    double niveau_achat = 1.0;
    double niveau_service = 1.0;
    for (Year t = kDerniere + years{1}; t <= derniere; t += years{1}) {
        const Date d = un_janvier(t);
        const double salaire = indices.salaire(t) / indices.salaire(kDerniere);
        const double prix = indices.prix(t - years{1}) / indices.prix(kDerniere - years{1});
        // AVPF : SMIC de juillet de l'année précédente. Le SMIC projeté ne change qu'au 1er janvier.
        const Cents assiette_avpf{kHeuresMensuellesAvpf * out.annuel.back().smic_horaire_1er_janvier.value()};
        out.annuel.push_back({t, macro::en_euros_courants(annuel->plafond_annuel, salaire),
                              macro::en_euros_courants(annuel->smic_horaire_1er_janvier, salaire), std::nullopt,
                              assiette_avpf});

        const RevalorisationDatee r = revalorisation_projetee(indices, t);
        out.revalorisation_pensions.push_back(r);
        out.revalorisation_salaires.push_back(r);
        out.revalorisation_pensions_publiques.push_back(r);
        out.reversion_minimum.push_back({d, revalorise_tronque(out.reversion_minimum.back().montant, r.coefficient)});
        out.reversion_plafond_majoration.push_back(
            {d, revalorise_tronque(out.reversion_plafond_majoration.back().montant, r.coefficient)});

        out.minimum_contributif.push_back(
            {d, macro::en_euros_courants(minimum->simple, salaire), macro::en_euros_courants(minimum->majore, salaire)});
        // Publié jusqu'en décembre 2026, après deux hausses du SMIC que le SMIC projeté n'a pas.
        out.minimum_contributif_plafond.push_back(
            {d, std::max(dernier_plafond, macro::en_euros_courants(*plafond_minimum, salaire))});
        out.aspa.push_back(
            {d, macro::en_euros_courants(aspa->seul, prix), macro::en_euros_courants(aspa->couple, prix)});
        out.minimum_garanti.push_back({d, macro::en_euros_courants(*minimum_garanti, prix)});
        out.rafp.valeurs.push_back({d, valeur_projetee(rafp->acquisition, prix), valeur_projetee(rafp->service, prix)});

        niveau_achat *= evolution_achat(indices, t);
        out.agirc_arrco_valeur_achat.push_back({d, valeur_projetee(*achat, niveau_achat)});
        // La valeur du 1er novembre t − 1 s'applique au 1er janvier t (EAD-032) : la dernière
        // publiée, celle de novembre 2026, au 1er janvier 2027.
        if (t - years{1} > kDerniere) {
            niveau_service *= evolution_service(indices, t - years{1});
            out.agirc_arrco_valeur_service.push_back({d, valeur_projetee(service, niveau_service)});
            out.agirc_arrco_plafond_majoration.push_back({d, macro::en_euros_courants(plafond_enfants, niveau_service)});
        }
    }
    auto suite = tables_suivantes(out.coefficients.back(), out.revalorisation_salaires,
                                  std::max(fin_reference, Date{std::chrono::sys_days{derniere / std::chrono::December / 31}}));
    std::ranges::move(suite, std::back_inserter(out.coefficients));
    return out;
}

}  // namespace

std::expected<BaremesRg, BaremeLoadError> baremes_depuis_hypotheses(const BaremesRg& publies,
                                                                    const macro::IndicesMacro& indices,
                                                                    Year premiere, Year derniere) {
    if (!indices.couvre(kDerniereReferenceBaremes)) {
        return erreur("indices macro trop courts : ils doivent couvrir " +
                      std::to_string(static_cast<int>(kDerniereReferenceBaremes)) + ", dernière année publiée");
    }
    if (premiere > derniere || !indices.couvre(premiere - years{1}) || !indices.couvre(derniere)) {
        return erreur("indices macro trop courts pour la plage demandée");
    }
    return indices.derniere_observee() ? publies_puis_projetes(publies, indices, premiere, derniere)
                                       : depuis_les_indices(publies, indices, premiere, derniere);
}

}  // namespace microsim::legislation
