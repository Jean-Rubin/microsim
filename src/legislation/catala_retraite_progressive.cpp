// Backend Catala, retraite progressive (legislation/regime_general/rg_retraite_progressive.catala_fr ;
// J4 bis, tâche 8) : dossier lu par les deux liquidations, et fraction servie.

#include "catala_retraite_progressive.hpp"

#include "microsim/legislation/catala_backend.hpp"

#include "batch_checks.hpp"

#include <new>
#include <optional>

namespace microsim::legislation {

namespace detail {

bool bareme_progressive_absent(const BaremesRg& baremes, QuotitesProgressives quotites, std::size_t i) noexcept {
    return valeur_facultative(quotites, i).has_value() && !baremes.progressive;
}

// Appelée sous catala_do : aucun objet non trivialement destructible.
const catala_option* dossier_progressif(const BaremesRg& baremes, QuotitesProgressives quotites, std::size_t i) {
    const std::optional<Quotite> quotite = valeur_facultative(quotites, i);
    if (!quotite) {
        return CATALA_NONE;
    }
    const ParametresRetraiteProgressive& p = *baremes.progressive;
    void* place = catala_malloc(sizeof(RgRetraiteProgressive__DossierProgressif));
    return catala_some(new (place) RgRetraiteProgressive__DossierProgressif{
        to_catala(*quotite),
        to_catala(p.age_minimum),
        to_catala(p.age_minimum_debut),
        to_catala(p.duree_minimale),
        to_catala(p.quotite_minimale),
        to_catala(p.quotite_maximale),
        to_catala(p.minoration_maximale),
    });
}

}  // namespace detail

namespace {

struct FractionBatch {
    const FractionProgressiveIn* in;
    const FractionProgressiveOut* out;
};

// Appelée sous catala_do : aucun objet non trivialement destructible.
std::optional<LegislationError> fraction_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const FractionBatch*>(context);
    RgRetraiteProgressive__FractionProgressive_in in{};
    in.RgRetraiteProgressive__montant_entier_in = detail::to_catala(b.in->montant_entier[i]);
    in.RgRetraiteProgressive__quotite_in = detail::to_catala(b.in->quotite[i]);
    const auto montant =
        detail::to_cents(RgRetraiteProgressive__fraction_progressive(&in)->RgRetraiteProgressive__montant);
    if (!montant) {
        return LegislationError::Overflow;
    }
    b.out->montant[i] = *montant;
    return std::nullopt;
}

}  // namespace

BatchResult CatalaBackend::fraction_progressive(const FractionProgressiveIn& in,
                                                const FractionProgressiveOut& out) const {
    const std::size_t n = in.person.size();
    if (in.montant_entier.size() != n || in.quotite.size() != n || out.montant.size() != n) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const FractionBatch batch{&in, &out};
    return detail::to_batch_result(detail::run_rows(n, &fraction_row, &batch, detail::kRowsPerFreeLight), in.person);
}

}  // namespace microsim::legislation
