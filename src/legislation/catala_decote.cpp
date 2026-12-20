#include "microsim/legislation/decote_rg.hpp"

#include "catala_backend_rows.hpp"
#include "catala_glue.hpp"

namespace microsim::legislation {
namespace detail {

void decote_entree(const DecoteBatch& b, std::size_t i, RgLiquidation__DecoteRg_in& in) {
    in.RgLiquidation__date_effet_in = to_catala(b.in->date_effet[i]);
    in.RgLiquidation__date_annulation_decote_in = to_catala(b.in->date_annulation_decote[i]);
    in.RgLiquidation__duree_assurance_in = to_catala(b.in->duree_assurance[i]);
    in.RgLiquidation__duree_requise_in = to_catala(b.in->duree_requise[i]);
    in.RgLiquidation__taux_plein_in = to_catala(b.in->taux_plein);
    in.RgLiquidation__coefficient_minoration_par_trimestre_in = to_catala(b.in->coefficient_minoration_par_trimestre);
}

std::optional<LegislationError> decote_sortie(const DecoteBatch& b, std::size_t i, const RgLiquidation__DecoteRg& r) {
    const auto decote = to_trimestres(r.RgLiquidation__trimestres_decote);
    if (!decote) {
        return LegislationError::Overflow;
    }
    const auto taux = to_taux(r.RgLiquidation__taux);
    if (!taux) {
        return LegislationError::NonRepresentable;
    }
    b.out->trimestres_decote[i] = *decote;
    b.out->taux[i] = *taux;
    return std::nullopt;
}

std::optional<LegislationError> decote_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const DecoteBatch*>(context);
    RgLiquidation__DecoteRg_in in{};
    decote_entree(b, i, in);
    return decote_sortie(b, i, *RgLiquidation__decote_rg(&in));
}

}  // namespace detail

BatchResult decote_rg_catala(const DecoteRgIn& in, const DecoteRgOut& out) {
    const std::size_t n = in.person.size();
    if (in.date_effet.size() != n || in.date_annulation_decote.size() != n || in.duree_assurance.size() != n ||
        in.duree_requise.size() != n || out.trimestres_decote.size() != n || out.taux.size() != n) {
        return std::unexpected(std::vector{LegislationFailure{PersonId::invalid(), LegislationError::SizeMismatch}});
    }
    const detail::DecoteBatch batch{&in, &out};
    return detail::to_batch_result(detail::run_rows(n, &detail::decote_row, &batch), in.person);
}

}  // namespace microsim::legislation
