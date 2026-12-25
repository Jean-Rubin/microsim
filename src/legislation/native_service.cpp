// Revalorisation native des pensions de base (J4, tâche 7 ; SPEC.md § 7.3).
//
// Réécriture de RevalorisationRg (legislation/regime_general/rg_service.catala_fr), qui reste la
// source du droit. Toutes les pensions en cours y passent chaque année, pour un seul produit par
// montant. Unités : centimes, coefficient en millièmes, sous-indexation en cent-millièmes.
// Montant revalorisé = montant × (100 × coefficient − sous-indexation) / 10^5, arrondi au
// centime le plus proche, égalité loin de zéro.

#include "microsim/legislation/native_backend.hpp"

#include "arithmetique_native.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace microsim::legislation {

BatchResult NativeBackend::service_rg(Year annee, const ServiceRgIn& in, const ServiceRgOut& out) const {
    using detail::i128;
    const std::size_t n = in.person.size();
    const std::optional<Coefficient> coefficient = baremes().revalorisation(annee);
    const std::int64_t applique = coefficient ? std::int64_t{100} * coefficient->value() -
                                                    reforme().sous_indexation.value_or(Taux{0}).value()
                                              : 0;
    // Au-delà de 10^13 centimes ou d'un coefficient de 1 000, le résultat pourrait ne pas tenir
    // dans 64 bits ; hors du domaine des assertions, il y a un échec : le lot va à Catala.
    constexpr std::int64_t kPensionMax = 10'000'000'000'000;
    constexpr std::int64_t kAppliqueMax = 100'000'000;
    const bool dans_le_domaine =
        in.pension_mensuelle.size() == n && in.date_effet.size() == n && out.pension_mensuelle.size() == n &&
        coefficient && *coefficient > Coefficient{0} && applique >= -kAppliqueMax && applique <= kAppliqueMax &&
        std::ranges::all_of(in.pension_mensuelle, [](Cents m) {
            return m >= Cents{0} && m.value() <= kPensionMax;
        });
    if (!dans_le_domaine) {
        return catala_.service_rg(annee, in, out);
    }
    const Date revalorisation = std::chrono::sys_days{annee / std::chrono::January / std::chrono::day{1}};
    for (std::size_t i = 0; i < n; ++i) {
        const Cents m = in.pension_mensuelle[i];
        out.pension_mensuelle[i] =
            in.date_effet[i] < revalorisation
                ? Cents{static_cast<Cents::rep>(detail::arrondi(i128{m.value()} * applique, 100'000))}
                : m;
    }
    return {};
}

}  // namespace microsim::legislation
