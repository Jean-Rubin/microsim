// Backend natif de l'Agirc-Arrco : acquisition des points et montant annuel des pensions,
// réécrits avec des entiers. Catala reste la source du droit ; un lot dont une ligne sort du
// domaine de ces calculs lui est confié en entier.
//
// 1. Acquisition : AcquisitionPoints (legislation/agirc_arrco/aa_acquisition.catala_fr).
// Une ligne par personne et par année, pour quelques produits. Unités : centimes, taux en
// cent-millièmes, valeur d'achat en dix-millièmes d'euro. Points en centièmes =
//   (assiette / 100) × (taux / 10^5) / (valeur / 10^4) × 100 = assiette × taux / (10 × valeur).
//
// Avant 2019 : AcquisitionPointsAvant2019 (aa_avant_2019.catala_fr), mêmes calculs avec les taux
// de l'Arrco et de l'Agirc, et le salaire de référence de chacun.
//
// 2. Service : ServicePoints (legislation/agirc_arrco/aa_liquidation.catala_fr, « Montant de
// la pension »). Toutes les pensions en cours y passent chaque année, pour un seul produit
// par montant : l'appel à Catala coûterait bien plus que le calcul. Unités : points en centièmes, coefficient en cent-millièmes, valeur du point en
// dix-millièmes d'euro. Montant mensuel en centimes =
//   (points × coefficient + majoration × 10^5) × valeur × 100 / (10^2 × 10^5 × 10^4 × 12).
// Un coefficient temporaire c, appliqué m mois sur les M servis dans l'année, le multiplie par
//   (10^5 × M + (c − 10^5) × m) / (10^5 × M), avant l'unique arrondi.

#include "microsim/legislation/native_backend.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace microsim::legislation {

namespace {

__extension__ using i128 = __int128;  // extension de GCC et Clang (-Wpedantic)

// --- Acquisition ---------------------------------------------------------------------

constexpr std::int64_t kTauxTranche1 = 6'200;            // ANI, art. 35 : 6,20 %
constexpr std::int64_t kTauxTranche2 = 17'000;           // ANI, art. 35 : 17 %
constexpr std::int64_t kPlafondsTranche2 = 8;            // ANI, art. 32
constexpr std::int64_t kPlafondsReferenceChomage = 4;    // salaire journalier de référence

/// Règles d'une année : taux et prix du point de chaque tranche, et limite de la seconde.
struct ReglesAcquisition {
    std::int64_t taux_1;
    std::int64_t taux_2;
    std::int64_t plafonds_tranche_2;
    std::int64_t achat_1;
    std::int64_t achat_2;
};

/// Taux moyen des entreprises, une année d'avant 2019 (COR, EAD-080) : celui de la dernière ligne qui la précède
/// ou l'égale.
struct TauxDepuis {
    int annee;
    std::int64_t taux;
};
constexpr std::array kTauxArrco{
    TauxDepuis{0, 5'416}, TauxDepuis{1994, 5'579}, TauxDepuis{1995, 5'600}, TauxDepuis{1996, 5'794},
    TauxDepuis{1997, 6'029}, TauxDepuis{1998, 6'264}, TauxDepuis{1999, 6'477}, TauxDepuis{2000, 6'487},
    TauxDepuis{2002, 6'469}, TauxDepuis{2004, 6'458}, TauxDepuis{2005, 6'450}, TauxDepuis{2014, 6'530},
    TauxDepuis{2015, 6'610}};
constexpr std::array kTauxAgirc{
    TauxDepuis{0, 13'810}, TauxDepuis{1964, 13'730}, TauxDepuis{1965, 13'660}, TauxDepuis{1966, 13'530},
    TauxDepuis{1967, 14'120}, TauxDepuis{1968, 14'160}, TauxDepuis{1969, 14'180}, TauxDepuis{1970, 14'100},
    TauxDepuis{1971, 14'070}, TauxDepuis{1972, 13'870}, TauxDepuis{1973, 14'330}, TauxDepuis{1974, 14'240},
    TauxDepuis{1975, 14'030}, TauxDepuis{1976, 13'940}, TauxDepuis{1977, 13'980}, TauxDepuis{1978, 14'030},
    TauxDepuis{1979, 13'910}, TauxDepuis{1980, 13'940}, TauxDepuis{1981, 13'850}, TauxDepuis{1982, 13'810},
    TauxDepuis{1983, 13'880}, TauxDepuis{1984, 13'840}, TauxDepuis{1985, 13'850}, TauxDepuis{1986, 13'890},
    TauxDepuis{1988, 13'900}, TauxDepuis{1990, 13'870}, TauxDepuis{1991, 14'150}, TauxDepuis{1992, 14'250},
    TauxDepuis{1993, 14'400}, TauxDepuis{1994, 14'650}, TauxDepuis{1995, 14'860}, TauxDepuis{1996, 15'160},
    TauxDepuis{1997, 15'420}, TauxDepuis{1998, 15'690}, TauxDepuis{1999, 16'000}, TauxDepuis{2006, 16'240},
    TauxDepuis{2014, 16'344}, TauxDepuis{2015, 16'440}};
constexpr Year kTrancheC{1991};  // l'Agirc va jusqu'à huit plafonds, au lieu de quatre

constexpr std::int64_t taux_de(std::span<const TauxDepuis> taux, Year annee) noexcept {
    std::int64_t t = 0;
    for (const TauxDepuis& x : taux) {
        if (x.annee <= static_cast<int>(annee)) {
            t = x.taux;
        }
    }
    return t;
}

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

/// Vides, le lot va à Catala.
std::optional<ReglesAcquisition> regles_acquisition(const CatalaBackend& catala, Year annee) {
    if (annee < kPremiereAnneeUnifiee) {
        const Date janvier{std::chrono::sys_days{annee / std::chrono::January / std::chrono::day{1}}};
        const auto arrco = valeur_point_en_vigueur(catala.baremes().agirc_arrco_valeur_achat, janvier);
        const auto agirc = valeur_point_en_vigueur(catala.baremes().agirc_valeur_achat, janvier);
        if (!arrco || !agirc || *arrco <= ValeurPoint{0} || *agirc <= ValeurPoint{0}) {
            return std::nullopt;
        }
        return ReglesAcquisition{.taux_1 = taux_de(kTauxArrco, annee),
                                 .taux_2 = taux_de(kTauxAgirc, annee),
                                 .plafonds_tranche_2 = annee >= kTrancheC ? 8 : 4,
                                 .achat_1 = arrco->value(),
                                 .achat_2 = agirc->value()};
    }
    const ReformeAgircArrco& r = catala.reforme_agirc_arrco();
    const bool reforme = r.active(annee);
    const std::int64_t taux_1 = reforme && r.taux_tranche_1 ? std::int64_t{r.taux_tranche_1->value()} : kTauxTranche1;
    const std::int64_t taux_2 = reforme && r.taux_tranche_2 ? std::int64_t{r.taux_tranche_2->value()} : kTauxTranche2;
    const auto achat = catala.valeur_achat_appliquee(annee);
    if (taux_1 < 0 || taux_1 > kTauxMax || taux_2 < 0 || taux_2 > kTauxMax || !achat || *achat <= ValeurPoint{0}) {
        return std::nullopt;
    }
    return ReglesAcquisition{.taux_1 = taux_1,
                             .taux_2 = taux_2,
                             .plafonds_tranche_2 = kPlafondsTranche2,
                             .achat_1 = achat->value(),
                             .achat_2 = achat->value()};
}

// --- Service -------------------------------------------------------------------------

constexpr std::int64_t kUn = 100'000;  // coefficient 1, en cent-millièmes
constexpr i128 kDenominateur = i128{12} * 1'000'000'000;

/// Points au-delà desquels la ligne va à Catala : 10^13 centièmes. En deçà, le produit
/// tient largement dans 128 bits et le montant dans Cents.
constexpr std::int64_t kPointsMax = 10'000'000'000'000;

/// Quotient de deux entiers positifs arrondi au plus proche, égalité vers le haut
/// (opérateur `argent × décimal` de Catala).
Cents arrondi(i128 num, i128 den = kDenominateur) noexcept {
    return Cents{static_cast<Cents::rep>((2 * num + den) / (2 * den))};
}

/// Coefficient temporaire dans le domaine de ces calculs : au plus 10, et douze mois.
bool dans_le_domaine_natif(const CoefficientDeLAnnee& c) noexcept {
    return c.valeur > Taux{0} && c.valeur <= Taux{1'000'000} && c.appliques.count() >= 0 && c.appliques <= c.servis &&
           c.servis.count() >= 1 && c.servis.count() <= 12;
}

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
    const ValeursAnnuellesRg* valeurs = baremes().valeurs(annee);
    const std::optional<ReglesAcquisition> regles = regles_acquisition(catala_, annee);
    if (!dans_le_domaine || !regles || valeurs == nullptr || valeurs->plafond_annuel <= Cents{0} ||
        valeurs->plafond_annuel > Cents{kPlafondMax}) {
        return catala_.acquisition_agirc_arrco(annee, in, out);
    }
    const std::int64_t plafond = valeurs->plafond_annuel.value();
    for (std::size_t i = 0; i < n; ++i) {
        // Plafonds réduits à la durée (R. 242-2 CSS), arrondis au centime.
        const std::int64_t plafond_emploi =
            quotient_arrondi(plafond * in.jours_emploi[i].value(), jours_annee);
        const std::int64_t plafond_chomage =
            quotient_arrondi(plafond * in.jours_chomage_indemnise[i].value(), jours_annee);
        // Tranches (art. 32 ; avant 2019, Arrco puis Agirc), l'emploi et le chômage (art. 60) ayant chacun leur plafond.
        const std::int64_t salaire = in.salaire_annuel[i].value();
        const std::int64_t reference =
            std::min(in.salaire_reference_chomage[i].value(), plafond_chomage * kPlafondsReferenceChomage);
        const std::int64_t assiette_1 = std::min(salaire, plafond_emploi) + std::min(reference, plafond_chomage);
        const std::int64_t assiette_2 = std::min(salaire, plafond_emploi * regles->plafonds_tranche_2) +
                                        std::min(reference, plafond_chomage * regles->plafonds_tranche_2) - assiette_1;
        out.points_tranche_1[i] = CentiPoints{quotient_arrondi(assiette_1 * regles->taux_1, 10 * regles->achat_1)};
        out.points_tranche_2[i] = CentiPoints{quotient_arrondi(assiette_2 * regles->taux_2, 10 * regles->achat_2)};
    }
    return {};
}

BatchResult NativeBackend::service_agirc_arrco(Year annee, const ServiceAgircArrcoIn& in,
                                               const ServiceAgircArrcoOut& out) const {
    const std::size_t n = in.person.size();
    bool dans_le_domaine = in.points.size() == n && in.coefficient_anticipation.size() == n &&
                           in.points_majoration.size() == n && out.pension_mensuelle.size() == n &&
                           out.pension_sans_majoration.size() == n &&
                           out.pension_sans_majoration_ni_minoration.size() == n &&
                           (in.temporaire.empty() || in.temporaire.size() == n) &&
                           std::ranges::all_of(in.temporaire, dans_le_domaine_natif);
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
        const i128 total = acquis + i128{in.points_majoration[i].value()} * kUn;
        const CoefficientDeLAnnee c = in.temporaire.empty() ? CoefficientDeLAnnee{} : in.temporaire[i];
        // Sans coefficient : même quotient, avec de petits nombres.
        const bool sans = c.valeur.value() == kUn || c.appliques.count() == 0;
        const i128 facteur = sans ? 1 : i128{kUn} * c.servis.count() + (c.valeur.value() - kUn) * c.appliques.count();
        const i128 den = sans ? kDenominateur : kDenominateur * kUn * c.servis.count();
        out.pension_mensuelle[i] = arrondi(total * v * facteur, den);
        out.pension_sans_majoration[i] = arrondi(acquis * v * facteur, den);
        out.pension_sans_majoration_ni_minoration[i] = arrondi(points * kUn * v);
    }
    return {};
}

}  // namespace microsim::legislation
