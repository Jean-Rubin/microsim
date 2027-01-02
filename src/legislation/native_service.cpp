// Revalorisation native des pensions de base (J4, tâche 7 ; SPEC.md § 7.3).
//
// Réécriture de RevalorisationRg (legislation/regime_general/rg_service.catala_fr), qui reste la
// source du droit. Toutes les pensions en cours y passent chaque année, pour un seul produit par
// montant. Unités : centimes, coefficient et sous-indexation en cent-millièmes.
// Montant revalorisé = montant × (coefficient − sous-indexation) / 10^5, arrondi au centime le plus
// proche, égalité loin de zéro. Le coefficient dépend de la date d'effet : la pension d'une personne
// partie dans l'année n'a que les revalorisations qui ont suivi son départ. Celui de janvier 2020
// dépend aussi de la pension totale (RevalorisationAnnuelle, lue par les deux backends). La fonction publique
// a sa propre série.

#include "microsim/legislation/native_backend.hpp"

#include "arithmetique_native.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace microsim::legislation {

BatchResult NativeBackend::service_rg(Year annee, const ServiceRgIn& in, const ServiceRgOut& out) const {
    using detail::i128;
    const std::size_t n = in.person.size();
    const std::optional<RevalorisationAnnuelle> coefficient = baremes().revalorisation(annee);
    const std::optional<RevalorisationAnnuelle> coefficient_public =
        in.serie.empty() ? coefficient : baremes().revalorisation(annee, SerieRevalorisation::FonctionPublique);
    const std::int64_t sous_indexation = reforme().sous_indexation.value_or(Taux{0}).value();
    // Au-delà de 10^13 centimes ou d'un coefficient de 1 000, le résultat pourrait ne pas tenir
    // dans 64 bits ; hors du domaine des assertions, il y a un échec : le lot va à Catala.
    constexpr std::int64_t kPensionMax = 10'000'000'000'000;
    constexpr std::int64_t kAppliqueMax = 100'000'000;
    const auto coefficient_de = [&](std::size_t i) {
        const bool publique = !in.serie.empty() && in.serie[i] == SerieRevalorisation::FonctionPublique;
        return (publique ? coefficient_public : coefficient)
            ->pour(in.date_effet[i], in.pension_totale.empty() ? Cents{0} : in.pension_totale[i]).value();
    };
    const auto dans_le_domaine = [&](std::size_t i) {
        const std::int64_t c = coefficient_de(i);
        const std::int64_t applique = c - sous_indexation;
        const std::int64_t m = in.pension_mensuelle[i].value();
        return c > 0 && applique >= -kAppliqueMax && applique <= kAppliqueMax && m >= 0 && m <= kPensionMax;
    };
    bool natif = in.pension_mensuelle.size() == n && in.date_effet.size() == n && out.pension_mensuelle.size() == n &&
                 (in.pension_totale.empty() || in.pension_totale.size() == n) &&
                 (in.serie.empty() || in.serie.size() == n) && coefficient.has_value() && coefficient_public.has_value();
    for (std::size_t i = 0; natif && i < n; ++i) {
        natif = dans_le_domaine(i);
    }
    if (!natif) {
        return catala_.service_rg(annee, in, out);
    }
    const Date revalorisation = std::chrono::sys_days{annee / std::chrono::January / std::chrono::day{1}};
    for (std::size_t i = 0; i < n; ++i) {
        const Cents m = in.pension_mensuelle[i];
        const std::int64_t applique = coefficient_de(i) - sous_indexation;
        out.pension_mensuelle[i] =
            in.date_effet[i] < revalorisation
                ? Cents{static_cast<Cents::rep>(detail::arrondi(i128{m.value()} * applique, 100'000))}
                : m;
    }
    return {};
}

}  // namespace microsim::legislation
