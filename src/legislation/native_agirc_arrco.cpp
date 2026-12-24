// Backend natif, montant annuel des pensions Agirc-Arrco : ServicePoints
// (legislation/agirc_arrco/aa_liquidation.catala_fr, « Montant de la pension »), réécrite
// avec des entiers. Toutes les pensions en cours y passent chaque année, pour un seul
// produit par montant : l'appel à Catala coûterait bien plus que le calcul.
//
// Unités : points en centièmes, coefficient en cent-millièmes, valeur du point en
// dix-millièmes d'euro. Montant mensuel en centimes =
//   (points × coefficient + majoration × 10^5) × valeur × 100 / (10^2 × 10^5 × 10^4 × 12).

#include "microsim/legislation/native_backend.hpp"

#include <cstddef>
#include <cstdint>

namespace microsim::legislation {

namespace {

__extension__ using i128 = __int128;  // extension de GCC et Clang (-Wpedantic)

constexpr std::int64_t kUn = 100'000;  // coefficient 1, en cent-millièmes
constexpr i128 kDenominateur = i128{12} * 1'000'000'000;

/// Points au-delà desquels la ligne va à Catala : 10^13 centièmes. En deçà, le produit
/// tient largement dans 128 bits et le montant dans Cents.
constexpr std::int64_t kPointsMax = 10'000'000'000'000;

/// Quotient de deux entiers positifs arrondi au plus proche, égalité vers le haut
/// (opérateur `argent × décimal` de Catala).
Cents arrondi(i128 num) noexcept { return Cents{static_cast<Cents::rep>((2 * num + kDenominateur) / (2 * kDenominateur))}; }

}  // namespace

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
