// Backend natif de l'Agirc-Arrco : acquisition des points et montant annuel des pensions,
// réécrits avec des entiers. Catala reste la source du droit ; un lot dont une ligne sort du
// domaine de ces calculs lui est confié en entier.
//
// 1. Acquisition : AcquisitionPoints (legislation/agirc_arrco/aa_acquisition.catala_fr).
// Une ligne par personne et par année, pour quelques produits. Unités : centimes, taux en
// cent-millièmes, valeur d'achat en dix-millièmes d'euro. Points en centièmes =
//   (assiette / 100) × (taux / 10^5) / (valeur / 10^4) × 100 = assiette × taux / (10 × valeur).
//
// 2. Service : ServicePoints (legislation/agirc_arrco/aa_liquidation.catala_fr, « Montant de
// la pension »). Toutes les pensions en cours y passent chaque année, pour un seul produit
// par montant : l'appel à Catala coûterait bien plus que le calcul. Unités : points en centièmes, coefficient en cent-millièmes, valeur du point en
// dix-millièmes d'euro. Montant mensuel en centimes =
//   (points × coefficient + majoration × 10^5) × valeur × 100 / (10^2 × 10^5 × 10^4 × 12).

#include "microsim/legislation/native_backend.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace microsim::legislation {

namespace {

__extension__ using i128 = __int128;  // extension de GCC et Clang (-Wpedantic)

// --- Acquisition ---------------------------------------------------------------------

constexpr std::int64_t kTauxTranche1 = 6'200;            // ANI, art. 35 : 6,20 %
constexpr std::int64_t kTauxTranche2 = 17'000;           // ANI, art. 35 : 17 %
constexpr std::int64_t kPlafondsTranche2 = 8;            // ANI, art. 32
constexpr std::int64_t kPlafondsReferenceChomage = 4;    // salaire journalier de référence

/// Plafond annuel (100 millions d'euros) et taux (1 000 %) au-delà desquels le lot va à
/// Catala. En deçà, tout tient dans 64 bits : une assiette ne dépasse pas 12 plafonds
/// (8 pour l'emploi, 4 pour le chômage), donc 2 × assiette × taux ≤ 2,4 × 10^17.
constexpr std::int64_t kPlafondMax = 10'000'000'000;
constexpr std::int64_t kTauxMax = 1'000'000;

/// Quotient arrondi au plus proche, égalité vers le haut (num ≥ 0, den > 0) : les arrondis
/// `argent × décimal` et `Décimal.arrondi_à_la_décimale` de Catala.
constexpr std::int64_t quotient_arrondi(std::int64_t num, std::int64_t den) noexcept {
    return (2 * num + den) / (2 * den);
}

// --- Service -------------------------------------------------------------------------

constexpr std::int64_t kUn = 100'000;  // coefficient 1, en cent-millièmes
constexpr i128 kDenominateur = i128{12} * 1'000'000'000;

/// Points au-delà desquels la ligne va à Catala : 10^13 centièmes. En deçà, le produit
/// tient largement dans 128 bits et le montant dans Cents.
constexpr std::int64_t kPointsMax = 10'000'000'000'000;

/// Quotient de deux entiers positifs arrondi au plus proche, égalité vers le haut
/// (opérateur `argent × décimal` de Catala).
Cents arrondi(i128 num) noexcept { return Cents{static_cast<Cents::rep>((2 * num + kDenominateur) / (2 * kDenominateur))}; }

}  // namespace

BatchResult NativeBackend::acquisition_agirc_arrco(Year annee, const AcquisitionAgircArrcoIn& in,
                                                   const AcquisitionAgircArrcoOut& out) const {
    const std::size_t n = in.person.size();
    const std::int64_t jours_annee = annee.is_leap() ? 366 : 365;
    bool dans_le_domaine = in.salaire_annuel.size() == n && in.jours_emploi.size() == n &&
                           in.salaire_reference_chomage.size() == n && in.jours_chomage_indemnise.size() == n &&
                           out.points_tranche_1.size() == n && out.points_tranche_2.size() == n;
    for (std::size_t i = 0; dans_le_domaine && i < n; ++i) {
        const std::int64_t emploi = in.jours_emploi[i].value();
        const std::int64_t chomage = in.jours_chomage_indemnise[i].value();
        dans_le_domaine = in.salaire_annuel[i] >= Cents{0} && in.salaire_reference_chomage[i] >= Cents{0} &&
                          emploi >= 0 && chomage >= 0 && emploi + chomage <= jours_annee;
    }
    const bool reforme = reforme_agirc_arrco().active(annee);
    const std::optional<Taux> levier_1 = reforme ? reforme_agirc_arrco().taux_tranche_1 : std::nullopt;
    const std::optional<Taux> levier_2 = reforme ? reforme_agirc_arrco().taux_tranche_2 : std::nullopt;
    const std::int64_t taux_1 = levier_1 ? std::int64_t{levier_1->value()} : kTauxTranche1;
    const std::int64_t taux_2 = levier_2 ? std::int64_t{levier_2->value()} : kTauxTranche2;
    dans_le_domaine = dans_le_domaine && taux_1 >= 0 && taux_1 <= kTauxMax && taux_2 >= 0 && taux_2 <= kTauxMax;
    const ValeursAnnuellesRg* valeurs = baremes().valeurs(annee);
    const auto achat = catala_.valeur_achat_appliquee(annee);
    if (!dans_le_domaine || valeurs == nullptr || valeurs->plafond_annuel <= Cents{0} ||
        valeurs->plafond_annuel > Cents{kPlafondMax} || !achat || *achat <= ValeurPoint{0}) {
        return catala_.acquisition_agirc_arrco(annee, in, out);
    }
    const std::int64_t plafond = valeurs->plafond_annuel.value();
    const std::int64_t denominateur = 10 * std::int64_t{achat->value()};
    for (std::size_t i = 0; i < n; ++i) {
        // Plafonds réduits à la durée (R. 242-2 CSS), arrondis au centime.
        const std::int64_t plafond_emploi =
            quotient_arrondi(plafond * in.jours_emploi[i].value(), jours_annee);
        const std::int64_t plafond_chomage =
            quotient_arrondi(plafond * in.jours_chomage_indemnise[i].value(), jours_annee);
        // Tranches (art. 32), l'emploi et le chômage (art. 60) ayant chacun leur plafond.
        const std::int64_t salaire = in.salaire_annuel[i].value();
        const std::int64_t reference =
            std::min(in.salaire_reference_chomage[i].value(), plafond_chomage * kPlafondsReferenceChomage);
        const std::int64_t assiette_1 = std::min(salaire, plafond_emploi) + std::min(reference, plafond_chomage);
        const std::int64_t assiette_2 = std::min(salaire, plafond_emploi * kPlafondsTranche2) +
                                        std::min(reference, plafond_chomage * kPlafondsTranche2) - assiette_1;
        out.points_tranche_1[i] = CentiPoints{quotient_arrondi(assiette_1 * taux_1, denominateur)};
        out.points_tranche_2[i] = CentiPoints{quotient_arrondi(assiette_2 * taux_2, denominateur)};
    }
    return {};
}

BatchResult NativeBackend::service_agirc_arrco(Year annee, const ServiceAgircArrcoIn& in,
                                               const ServiceAgircArrcoOut& out) const {
    const std::size_t n = in.person.size();
    bool dans_le_domaine = in.points.size() == n && in.coefficient_anticipation.size() == n &&
                           in.points_majoration.size() == n && out.pension_mensuelle.size() == n &&
                           out.pension_sans_majoration.size() == n &&
                           out.pension_sans_majoration_ni_minoration.size() == n;
    for (std::size_t i = 0; dans_le_domaine && i < n; ++i) {
        const std::int64_t p = in.points[i].value();
        const std::int64_t m = in.points_majoration[i].value();
        const std::int64_t c = in.coefficient_anticipation[i].value();
        dans_le_domaine = p >= 0 && p <= kPointsMax && m >= 0 && m <= kPointsMax && c > 0 && c <= kUn;
    }
    const auto valeur = catala_.valeur_service_appliquee(annee);
    if (!dans_le_domaine || !valeur || *valeur <= ValeurPoint{0}) {
        return catala_.service_agirc_arrco(annee, in, out);
    }
    const i128 v = valeur->value();
    for (std::size_t i = 0; i < n; ++i) {
        const i128 points = in.points[i].value();
        const i128 acquis = points * in.coefficient_anticipation[i].value();
        out.pension_mensuelle[i] = arrondi((acquis + i128{in.points_majoration[i].value()} * kUn) * v);
        out.pension_sans_majoration[i] = arrondi(acquis * v);
        out.pension_sans_majoration_ni_minoration[i] = arrondi(points * kUn * v);
    }
    return {};
}

}  // namespace microsim::legislation
