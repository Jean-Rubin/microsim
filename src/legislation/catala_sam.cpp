#include "microsim/legislation/sam_rg.hpp"

#include "catala_backend_rows.hpp"
#include "catala_glue.hpp"

namespace microsim::legislation {
namespace detail {

std::optional<LegislationError> sam_entree(const SamBatch& b, std::size_t i, RgLiquidation__SamRg_in& in) {
    const catala_array* carriere = nullptr;
    if (const auto e = carriere_entree(b.in->carriere, i, b.in->date_effet[i], *b.in->baremes, carriere)) {
        return e;
    }
    in.RgLiquidation__date_effet_in = to_catala(b.in->date_effet[i]);
    in.RgLiquidation__carriere_in = carriere;
    in.RgLiquidation__nombre_annees_sam_in = to_catala_int(b.in->nombre_annees_sam.count());
    return std::nullopt;
}

std::optional<LegislationError> sam_sortie(const SamBatch& b, std::size_t i, const RgLiquidation__SamRg& r) {
    const auto sam = to_cents(r.RgLiquidation__sam);
    if (!sam) {
        return LegislationError::Overflow;
    }
    b.out->sam[i] = *sam;
    return std::nullopt;
}

std::optional<LegislationError> sam_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const SamBatch*>(context);
    RgLiquidation__SamRg_in in{};
    if (const auto e = sam_entree(b, i, in)) {
        return e;
    }
    return sam_sortie(b, i, *RgLiquidation__sam_rg(&in));
}

}  // namespace detail

BatchResult sam_rg_catala(const SamRgIn& in, const SamRgOut& out) {
    const std::size_t n = in.person.size();
    if (in.date_effet.size() != n || in.carriere.offsets.size() != n + 1 || out.sam.size() != n ||
        in.baremes == nullptr) {
        return std::unexpected(std::vector{LegislationFailure{PersonId::invalid(), LegislationError::SizeMismatch}});
    }
    const detail::SamBatch batch{&in, &out};
    return detail::to_batch_result(detail::run_rows(n, &detail::sam_row, &batch), in.person);
}

}  // namespace microsim::legislation
