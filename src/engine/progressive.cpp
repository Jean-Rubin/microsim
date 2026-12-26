#include "microsim/engine/progressive.hpp"

#include "microsim/engine/draws.hpp"

namespace microsim {

namespace {

/// Un attribut de la personne, pas un événement d'une année : l'année de la clé est fixe.
[[nodiscard]] double tirage(rng::Seed seed, rng::Replication replication, PersonId p, std::uint8_t risque) noexcept {
    const rng::StreamKey key{seed, rng::StreamId::Progressive, Year{0}, replication};
    return rng::uniform(key, p, rng::EventRank{0}, draws::draw_index(risque, 0));
}

}  // namespace

bool dispose_a_la_retraite_progressive(const RetraiteProgressiveParams& params, rng::Seed seed,
                                       rng::Replication replication, PersonId p, Sex sexe) noexcept {
    const double propension = params.propension[sexe == Sex::Male ? 0U : 1U];
    return propension > 0.0 && tirage(seed, replication, p, draws::progressive::kPropension) < propension;
}

Quotite quotite_progressive(const RetraiteProgressiveParams& params, rng::Seed seed, rng::Replication replication,
                            PersonId p) noexcept {
    return quotite_uniforme(params.quotite, tirage(seed, replication, p, draws::progressive::kQuotite));
}

}  // namespace microsim
