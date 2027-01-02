#pragma once

// Rang d'une personne parmi celles qui pourraient relever de l'assurance vieillesse des parents au
// foyer (persons::RangAvpf ; J5, tâche 10 bis).

#include "microsim/population/schema.hpp"
#include "microsim/rng/philox.hpp"
#include "microsim/rng/streams.hpp"
#include "microsim/types.hpp"

#include <algorithm>

namespace microsim {

/// Rang uniforme sur [0, kRangAvpfMax], tiré une fois pour la vie : l'année de la clé est fixe.
[[nodiscard]] inline Taux tirer_rang_avpf(rng::Seed seed, rng::Replication replication, PersonId p) noexcept {
    const rng::StreamKey key{seed, rng::StreamId::Avpf, Year{0}, replication};
    const double u = rng::uniform(key, p, rng::EventRank{0});
    return std::min(kRangAvpfMax, Taux{static_cast<Taux::rep>(u * (kRangAvpfMax.value() + 1))});
}

}  // namespace microsim
