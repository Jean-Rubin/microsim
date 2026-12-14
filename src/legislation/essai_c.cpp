#include "microsim/legislation/essai_c.hpp"

#include "catala_glue.hpp"

extern "C" {
#include <Essai_c.h>
}

namespace microsim::legislation {
namespace {

struct EssaiBatch {
    std::span<const Cents> sam;
    std::span<const Trimestres> trimestres;
    const EssaiContexte* contexte;
    std::span<Cents> pension;
};

// Appelée sous catala_do (detail::run_rows) : aucun objet non trivialement
// destructible, une erreur Catala la quitte par longjmp.
std::optional<LegislationError> essai_row(const void* context, std::size_t i) {
    const auto& batch = *static_cast<const EssaiBatch*>(context);
    EssaiC__Proratisation_in in{};
    in.EssaiC__sam_in = detail::to_catala(batch.sam[i]);
    in.EssaiC__trimestres_in = detail::to_catala(batch.trimestres[i]);
    in.EssaiC__duree_requise_in = detail::contexte(batch.contexte->duree_requise);
    in.EssaiC__taux_in = CATALA_NONE;
    const EssaiC__Proratisation* out = EssaiC__proratisation(&in);
    const std::optional<Cents> pension = detail::to_cents(out->EssaiC__pension);
    if (!pension) {
        return LegislationError::Overflow;
    }
    batch.pension[i] = *pension;
    return std::nullopt;
}

}  // namespace

std::expected<void, LegislationError> essai_proratisation(
    std::span<const Cents> sam, std::span<const Trimestres> trimestres,
    const EssaiContexte& contexte, std::span<Cents> pension) noexcept {
    if (sam.size() != trimestres.size() || sam.size() != pension.size()) {
        return std::unexpected(LegislationError::SizeMismatch);
    }
    const EssaiBatch batch{sam, trimestres, &contexte, pension};
    const auto failures = detail::run_rows(sam.size(), &essai_row, &batch);
    if (!failures.empty()) {
        return std::unexpected(failures.front().error);
    }
    return {};
}

}  // namespace microsim::legislation
