// Backend Catala, réversion de la fonction publique et de la RAFP
// (legislation/fonction_publique/fp_reversion.catala_fr ; J4, tâche 9).

#include "microsim/legislation/catala_backend.hpp"

#include "batch_checks.hpp"
#include "catala_glue.hpp"

extern "C" {
#include <Fp_reversion.h>
}

#include <algorithm>
#include <cstddef>
#include <optional>

namespace microsim::legislation {

namespace {

using detail::to_catala;

// Fonctions appelées sous catala_do : aucun objet non trivialement destructible.

const catala_array* mariages(const MariagesRg& m, std::size_t i) {
    const std::size_t first = m.offsets[i];
    const std::size_t last = m.offsets[i + 1];
    auto* liste = static_cast<catala_array*>(catala_malloc(sizeof(catala_array)));
    auto** elements = static_cast<const void**>(catala_malloc((last - first) * sizeof(void*)));
    for (std::size_t k = first; k < last; ++k) {
        auto* mariage = static_cast<FpReversion__Mariage*>(catala_malloc(sizeof(FpReversion__Mariage)));
        mariage->FpReversion__debut = to_catala(m.debut[k]);
        mariage->FpReversion__fin = to_catala(m.fin[k]);
        mariage->FpReversion__est_celui_du_beneficiaire =
            catala_new_bool(m.ayant_droit[k] == AyantDroit::Beneficiaire ? 1 : 0);
        elements[k - first] = mariage;
    }
    liste->size = last - first;
    liste->elements = elements;
    return liste;
}

bool sans_mariage(const MariagesRg& m, std::size_t i) { return m.offsets[i] == m.offsets[i + 1]; }

struct ConditionBatch {
    const ConditionMariageFpIn* in;
    const ConditionMariageFpOut* out;
};

std::optional<LegislationError> condition_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const ConditionBatch*>(context);
    FpReversion__ConditionMariage_in in{};
    in.FpReversion__date_mariage_in = to_catala(b.in->debut[i]);
    in.FpReversion__date_fin_in = to_catala(b.in->fin[i]);
    in.FpReversion__jours_services_depuis_le_mariage_in = to_catala(b.in->jours_services[i]);
    in.FpReversion__enfant_issu_du_mariage_in = catala_new_bool(b.in->enfants_communs[i] > NombreEnfants{0} ? 1 : 0);
    in.FpReversion__mort_en_activite_in = catala_new_bool(b.in->position[i] == PositionAuDeces::EnActivite ? 1 : 0);
    in.FpReversion__jours_services_minimum_in = CATALA_NONE;
    in.FpReversion__duree_mariage_minimum_in = CATALA_NONE;
    b.out->droit[i] = *FpReversion__condition_mariage(&in)->FpReversion__remplie != 0 ? DroitPensionFp::Ouvert
                                                                                       : DroitPensionFp::NonOuvert;
    return std::nullopt;
}

struct ReversionFpBatch {
    const ReversionFpIn* in;
    const ReversionFpOut* out;
};

std::optional<LegislationError> reversion_fp_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const ReversionFpBatch*>(context);
    if (sans_mariage(b.in->mariages, i)) {
        return LegislationError::InvalidInput;  // aucun ayant droit
    }
    FpReversion__ReversionFp_in in{};
    in.FpReversion__pension_defunt_in = to_catala(b.in->pension_defunt[i]);
    in.FpReversion__majoration_defunt_in = to_catala(b.in->majoration_defunt[i]);
    const std::optional<Cents>& traitement = b.in->traitement[i];
    in.FpReversion__traitement_in = traitement ? catala_some(to_catala(*traitement)) : CATALA_NONE;
    in.FpReversion__a_eleve_les_enfants_in = catala_new_bool(b.in->enfants[i] == Upbringing::Raised ? 1 : 0);
    in.FpReversion__mariages_in = mariages(b.in->mariages, i);
    in.FpReversion__taux_reversion_in = CATALA_NONE;
    in.FpReversion__taux_reversion_majoration_in = CATALA_NONE;
    in.FpReversion__taux_limite_traitement_in = CATALA_NONE;
    const FpReversion__ReversionFp& r = *FpReversion__reversion_fp(&in);
    const auto pension = detail::to_cents(r.FpReversion__pension);
    const auto majoration = detail::to_cents(r.FpReversion__majoration);
    if (!pension || !majoration) {
        return LegislationError::Overflow;
    }
    b.out->pension[i] = *pension;
    b.out->majoration[i] = *majoration;
    return std::nullopt;
}

struct ReversionRafpBatch {
    const ReversionRafpIn* in;
    const ReversionRafpOut* out;
    const BaremesRafp* baremes;
    const ReformeRg* reforme;
};

/// Majoration de la rente que le défunt aurait obtenue (arrêté, art. 6) : lue à l'âge de la
/// liquidation fictive.
Taux majoration_fictive(const ReversionRafpBatch& b, std::size_t i) {
    FpReversion__LiquidationFictiveRafp_in in{};
    in.FpReversion__date_naissance_in = to_catala(b.in->naissance_defunt[i]);
    in.FpReversion__date_deces_in = to_catala(b.in->deces[i]);
    in.FpReversion__date_effet_in = to_catala(b.in->date_effet[i]);
    // Seul l'âge légal est commun au régime général (ReformeRg).
    const ReformeRg& r = *b.reforme;
    in.FpReversion__decalage_age_ouverture_droits_in = detail::contexte(r.decalage_age_ouverture_droits);
    in.FpReversion__decalage_aod_nes_a_partir_du_in = detail::contexte(r.decalage_aod_nes_a_partir_du);
    in.FpReversion__decalage_aod_effet_a_partir_du_in = detail::contexte(r.decalage_aod_effet_a_partir_du);
    const Date liquidation =
        detail::to_date(FpReversion__liquidation_fictive_rafp(&in)->FpReversion__date_liquidation);
    const Coefficient c =
        coefficient_rafp(b.baremes->majoration, age_en_mois(b.in->naissance_defunt[i], liquidation));
    return Taux{c.value() * 100};  // millièmes en cent-millièmes, exact
}

std::optional<LegislationError> reversion_rafp_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const ReversionRafpBatch*>(context);
    const ReversionRafpIn& x = *b.in;
    if (sans_mariage(x.mariages, i)) {
        return LegislationError::InvalidInput;
    }
    const Date effet = x.date_effet[i];
    const auto valeurs = valeurs_rafp_en_vigueur(b.baremes->valeurs, effet);
    if (!valeurs) {
        return LegislationError::MissingBareme;
    }
    const Taux majoration = x.majoration[i] ? *x.majoration[i] : majoration_fictive(b, i);
    FpReversion__ReversionRafp_in in{};
    in.FpReversion__points_defunt_in = to_catala(x.points[i]);
    in.FpReversion__majoration_age_in = to_catala(majoration);
    in.FpReversion__valeur_service_in = to_catala(valeurs->service);
    in.FpReversion__coefficient_conversion_in =
        to_catala(coefficient_rafp(b.baremes->capital_conjoint, age_en_mois(x.naissance[i], effet)));
    in.FpReversion__mariages_in = mariages(x.mariages, i);
    in.FpReversion__taux_reversion_in = CATALA_NONE;
    in.FpReversion__seuil_rente_in = CATALA_NONE;
    const FpReversion__ReversionRafp& r = *FpReversion__reversion_rafp(&in);
    const auto points = detail::to_centipoints(r.FpReversion__points);
    const auto rente = detail::to_cents(r.FpReversion__rente_mensuelle);
    const auto capital = detail::to_cents(r.FpReversion__capital);
    if (!points) {
        return LegislationError::NonRepresentable;
    }
    if (!rente || !capital) {
        return LegislationError::Overflow;
    }
    b.out->points[i] = *points;
    b.out->majoration[i] = majoration;
    b.out->rente_mensuelle[i] = *rente;
    b.out->capital[i] = *capital;
    return std::nullopt;
}

}  // namespace

BatchResult CatalaBackend::condition_mariage_fp(const ConditionMariageFpIn& in,
                                                const ConditionMariageFpOut& out) const {
    const std::size_t n = in.person.size();
    if (in.debut.size() != n || in.fin.size() != n || in.jours_services.size() != n ||
        in.enfants_communs.size() != n || in.position.size() != n || out.droit.size() != n) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const ConditionBatch batch{&in, &out};
    return detail::to_batch_result(detail::run_rows(n, &condition_row, &batch, detail::kRowsPerFreeLight), in.person);
}

BatchResult CatalaBackend::reversion_fp(const ReversionFpIn& in, const ReversionFpOut& out) const {
    const std::size_t n = in.person.size();
    if (in.pension_defunt.size() != n || in.majoration_defunt.size() != n || in.traitement.size() != n ||
        in.enfants.size() != n || out.pension.size() != n || out.majoration.size() != n ||
        !detail::mariages_valides(in.mariages, n)) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const ReversionFpBatch batch{&in, &out};
    return detail::to_batch_result(detail::run_rows(n, &reversion_fp_row, &batch, detail::kRowsPerFreeLight),
                                   in.person);
}

BatchResult CatalaBackend::reversion_rafp(const ReversionRafpIn& in, const ReversionRafpOut& out) const {
    const std::size_t n = in.person.size();
    const auto tailles = {in.naissance.size(),  in.date_effet.size(), in.naissance_defunt.size(),
                          in.deces.size(),      in.points.size(),     in.majoration.size(),
                          out.points.size(),    out.majoration.size(), out.rente_mensuelle.size(),
                          out.capital.size()};
    if (!std::ranges::all_of(tailles, [n](std::size_t t) { return t == n; }) ||
        !detail::mariages_valides(in.mariages, n)) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    if (baremes_.rafp.majoration.empty() || baremes_.rafp.capital_conjoint.empty()) {
        return detail::whole_batch_failure(LegislationError::MissingBareme, in.person);
    }
    const ReversionRafpBatch batch{&in, &out, &baremes_.rafp, &reforme_};
    return detail::to_batch_result(detail::run_rows(n, &reversion_rafp_row, &batch, detail::kRowsPerFreeLight),
                                   in.person);
}

}  // namespace microsim::legislation
