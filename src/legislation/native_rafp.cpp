// Backend natif de la RAFP : points d'une année et montant annuel des rentes, réécrits avec
// des entiers. Catala reste la source du droit (legislation/fonction_publique/fp_rafp.catala_fr) ;
// un lot dont une ligne sort du domaine de ces calculs lui est confié en entier. La
// liquidation, une ligne par date d'effet, reste à Catala.
//
// 1. Acquisition : AcquisitionRafp, une ligne par personne et par année de services. Unités :
// centimes, valeur d'acquisition en cent-millièmes d'euro. Points en centièmes =
//   (cotisation / 100) / (valeur / 10^5) × 100 = cotisation × 10^5 / valeur.
//
// 2. Service : ServiceRafp, toutes les rentes en cours chaque année. Unités : points en
// centièmes, majoration et valeur de service en cent-millièmes. Rente mensuelle en centimes =
//   points × majoration × valeur × 100 / (10^2 × 10^5 × 10^5 × 12).

#include "microsim/legislation/native_backend.hpp"

#include "arithmetique_native.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>

namespace microsim::legislation {

namespace {

using detail::i128;

constexpr std::int64_t kPlafondAssiette = 20;  // décret n° 2004-569, art. 2 : 20 % du traitement
constexpr std::int64_t kTauxCotisation = 10;   // art. 3 : 10 % de l'assiette
constexpr std::int64_t kCent = 100;
constexpr std::int64_t kUn = 100'000;  // 1 en cent-millièmes
constexpr i128 kDenominateurRente = i128{12} * 10'000'000'000;

/// Montant (100 millions d'euros) et points (10^13 centièmes) au-delà desquels le lot va à
/// Catala. En deçà, l'acquisition tient dans 64 bits et la rente dans 128.
constexpr std::int64_t kMontantMax = 10'000'000'000;
constexpr std::int64_t kPointsMax = 10'000'000'000'000;

/// Quotient arrondi au plus proche, égalité vers le haut (num ≥ 0, den > 0).
constexpr std::int64_t quotient_arrondi(std::int64_t num, std::int64_t den) noexcept {
    return (2 * num + den) / (2 * den);
}

Date un_janvier(Year y) noexcept { return Date{std::chrono::sys_days{y / std::chrono::January / std::chrono::day{1}}}; }

}  // namespace

BatchResult NativeBackend::acquisition_rafp(Year annee, const AcquisitionRafpIn& in,
                                            const AcquisitionRafpOut& out) const {
    const std::size_t n = in.person.size();
    const auto valeurs = valeurs_rafp_en_vigueur(baremes().rafp.valeurs, un_janvier(annee));
    bool dans_le_domaine = in.traitement.size() == n && in.primes.size() == n && out.points.size() == n &&
                           annee >= Year{2005} && valeurs && valeurs->acquisition > ValeurPointRafp{0};
    for (std::size_t i = 0; dans_le_domaine && i < n; ++i) {
        dans_le_domaine = in.traitement[i] >= Cents{0} && in.traitement[i] <= Cents{kMontantMax} &&
                          in.primes[i] >= Cents{0} && in.primes[i] <= Cents{kMontantMax};
    }
    if (!dans_le_domaine) {
        return catala_.acquisition_rafp(annee, in, out);
    }
    const std::int64_t valeur = valeurs->acquisition.value();
    for (std::size_t i = 0; i < n; ++i) {
        const std::int64_t plafond = quotient_arrondi(in.traitement[i].value() * kPlafondAssiette, kCent);
        const std::int64_t assiette = std::min(in.primes[i].value(), plafond);
        const std::int64_t cotisation = quotient_arrondi(assiette * kTauxCotisation, kCent);
        out.points[i] = CentiPoints{quotient_arrondi(cotisation * kUn, valeur)};
    }
    return {};
}

BatchResult NativeBackend::service_rafp(Year annee, const ServiceRafpIn& in, const ServiceRafpOut& out) const {
    const std::size_t n = in.person.size();
    const auto valeurs = valeurs_rafp_en_vigueur(baremes().rafp.valeurs, un_janvier(annee));
    bool dans_le_domaine = in.points.size() == n && in.majoration.size() == n && out.rente_mensuelle.size() == n &&
                           valeurs && valeurs->service > ValeurPointRafp{0};
    for (std::size_t i = 0; dans_le_domaine && i < n; ++i) {
        const std::int64_t points = in.points[i].value();
        const std::int64_t majoration = in.majoration[i].value();
        dans_le_domaine = points > 0 && points <= kPointsMax && majoration >= kUn && majoration <= 10 * kUn;
    }
    if (!dans_le_domaine) {
        return catala_.service_rafp(annee, in, out);
    }
    const i128 valeur = valeurs->service.value();
    for (std::size_t i = 0; i < n; ++i) {
        const i128 num = i128{in.points[i].value()} * in.majoration[i].value() * valeur;
        out.rente_mensuelle[i] = Cents{static_cast<Cents::rep>(detail::arrondi(num, kDenominateurRente))};
    }
    return {};
}

}  // namespace microsim::legislation
