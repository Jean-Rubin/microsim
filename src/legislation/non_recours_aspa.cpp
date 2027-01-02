#include "microsim/legislation/non_recours_aspa.hpp"

#include "microsim/rng/streams.hpp"

#include <algorithm>

namespace microsim::legislation {

double probabilite_non_recours(const NonRecoursAspaParams& params, Cents montant, double prix,
                               bool en_couple) noexcept {
    const double tranche = static_cast<double>(montant.value()) / prix /
                           static_cast<double>(kLargeurTrancheNonRecours.value());
    const std::size_t k = tranche >= static_cast<double>(kTranchesNonRecours - 1)
                              ? kTranchesNonRecours - 1
                              : static_cast<std::size_t>(std::max(0.0, tranche));
    constexpr double kUn = 100'000.0;
    const Taux taux = (en_couple ? params.couples : params.personnes_seules)[k];
    return static_cast<double>(params.coefficient.value()) / kUn * (static_cast<double>(taux.value()) / kUn);
}

bool renonce_a_l_aspa(const NonRecoursAspaParams& params, const CleNonRecours& cle, PersonId p, Cents montant,
                      double prix, bool en_couple) noexcept {
    // Un attribut de la personne, pas un événement d'une année : l'année de la clé est fixe.
    const rng::StreamKey key{cle.seed, rng::StreamId::NonRecoursAspa, Year{0}, cle.replication};
    return rng::uniform(key, p, rng::EventRank{0}) < probabilite_non_recours(params, montant, prix, en_couple);
}

}  // namespace microsim::legislation
