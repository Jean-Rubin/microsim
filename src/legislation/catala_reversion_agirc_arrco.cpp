// Backend Catala, réversion Agirc-Arrco
// (legislation/agirc_arrco/aa_reversion.catala_fr ; J3, tâche 8).

#include "microsim/legislation/catala_backend.hpp"

#include "batch_checks.hpp"
#include "catala_glue.hpp"

extern "C" {
#include <Aa_reversion.h>
}

#include <algorithm>
#include <cstddef>
#include <optional>

namespace microsim::legislation {

namespace {

using detail::to_catala;

struct ReversionPointsBatch {
    const ReversionAgircArrcoIn* in;
    const ReversionAgircArrcoOut* out;
};

const catala_array* mariages(const MariagesRg& m, std::size_t i) {
    const std::size_t first = m.offsets[i];
    const std::size_t last = m.offsets[i + 1];
    auto* liste = static_cast<catala_array*>(catala_malloc(sizeof(catala_array)));
    auto** elements = static_cast<const void**>(catala_malloc((last - first) * sizeof(void*)));
    for (std::size_t k = first; k < last; ++k) {
        auto* mariage = static_cast<AaReversion__Mariage*>(catala_malloc(sizeof(AaReversion__Mariage)));
        mariage->AaReversion__debut = to_catala(m.debut[k]);
        mariage->AaReversion__fin = to_catala(m.fin[k]);
        mariage->AaReversion__est_celui_du_beneficiaire =
            catala_new_bool(m.ayant_droit[k] == AyantDroit::Beneficiaire ? 1 : 0);
        elements[k - first] = mariage;
    }
    liste->size = last - first;
    liste->elements = elements;
    return liste;
}

// Appelée sous catala_do : aucun objet non trivialement destructible.
std::optional<LegislationError> reversion_points_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const ReversionPointsBatch*>(context);
    const ReversionAgircArrcoIn& x = *b.in;
    if (x.mariages.offsets[i] == x.mariages.offsets[i + 1]) {
        return LegislationError::InvalidInput;  // aucun ayant droit
    }
    AaReversion__ReversionPoints_in in{};
    in.AaReversion__date_deces_in = to_catala(x.date_deces[i]);
    in.AaReversion__points_defunt_in = to_catala(x.points[i]);
    in.AaReversion__coefficient_anticipation_defunt_in = to_catala(x.coefficient_anticipation[i]);
    in.AaReversion__points_majoration_defunt_in = to_catala(x.points_majoration[i]);
    in.AaReversion__duree_assurance_defunt_in = to_catala(x.duree_assurance[i]);
    in.AaReversion__mariages_in = mariages(x.mariages, i);
    in.AaReversion__date_naissance_in = to_catala(x.date_naissance[i]);
    in.AaReversion__date_effet_in = to_catala(x.date_effet[i]);
    const std::optional<Date>& remariage = x.date_remariage[i];
    in.AaReversion__date_remariage_in = remariage ? catala_some(to_catala(*remariage)) : CATALA_NONE;
    in.AaReversion__taux_reversion_in = CATALA_NONE;
    in.AaReversion__age_reversion_in = CATALA_NONE;
    in.AaReversion__duree_assurance_maximale_in = CATALA_NONE;
    const AaReversion__ReversionPoints* r = AaReversion__reversion_points(&in);
    if (*r->AaReversion__date_effet_recevable == 0) {
        return LegislationError::DroitNonOuvert;
    }
    const auto points = detail::to_centipoints(r->AaReversion__points);
    const auto majoration = detail::to_centipoints(r->AaReversion__points_majoration);
    if (!points || !majoration) {
        return LegislationError::NonRepresentable;
    }
    b.out->points[i] = *points;
    b.out->points_majoration[i] = *majoration;
    b.out->date_extinction[i] = detail::to_optional_date(r->AaReversion__date_extinction);
    return std::nullopt;
}

}  // namespace

BatchResult CatalaBackend::reversion_agirc_arrco(const ReversionAgircArrcoIn& in,
                                                 const ReversionAgircArrcoOut& out) const {
    const std::size_t n = in.person.size();
    const auto tailles = {in.date_deces.size(),       in.points.size(),
                          in.coefficient_anticipation.size(), in.points_majoration.size(),
                          in.duree_assurance.size(),  in.date_naissance.size(),
                          in.date_effet.size(),       in.date_remariage.size(),
                          out.points.size(),          out.points_majoration.size(),
                          out.date_extinction.size()};
    if (!std::ranges::all_of(tailles, [n](std::size_t t) { return t == n; }) ||
        !detail::mariages_valides(in.mariages, n)) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const ReversionPointsBatch batch{&in, &out};
    return detail::to_batch_result(detail::run_rows(n, &reversion_points_row, &batch, detail::kRowsPerFreeLight),
                                   in.person);
}

}  // namespace microsim::legislation
