// Backend Catala, retraite additionnelle de la fonction publique
// (legislation/fonction_publique/fp_rafp.catala_fr ; J4, tâche 7).

#include "microsim/legislation/catala_backend.hpp"

#include "batch_checks.hpp"
#include "catala_glue.hpp"

extern "C" {
#include <Fp_rafp.h>
}

#include <chrono>
#include <cstddef>
#include <optional>

namespace microsim::legislation {

namespace {

using detail::to_catala;
using detail::to_catala_int;

Date un_janvier(Year y) noexcept { return Date{std::chrono::sys_days{y / std::chrono::January / std::chrono::day{1}}}; }

/// Mois révolus de la naissance à un 1er du mois.
std::chrono::months age_au_premier_du_mois(Date naissance, Date d) noexcept {
    const std::chrono::year_month_day n{naissance};
    const std::chrono::year_month_day e{d};
    const std::chrono::months ecoules = e.year() / e.month() - n.year() / n.month();
    return n.day() > std::chrono::day{1} ? ecoules - std::chrono::months{1} : ecoules;
}

struct AcquisitionBatch {
    const AcquisitionRafpIn* in;
    const AcquisitionRafpOut* out;
    Year annee;
    ValeurPointRafp valeur;
};

// Fonctions appelées sous catala_do : aucun objet non trivialement destructible.
std::optional<LegislationError> acquisition_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const AcquisitionBatch*>(context);
    FpRafp__AcquisitionRafp_in in{};
    in.FpRafp__annee_in = to_catala_int(static_cast<int>(b.annee));
    in.FpRafp__traitement_in = to_catala(b.in->traitement[i]);
    in.FpRafp__primes_in = to_catala(b.in->primes[i]);
    in.FpRafp__valeur_acquisition_in = to_catala(b.valeur);
    in.FpRafp__plafond_assiette_in = CATALA_NONE;
    in.FpRafp__taux_cotisation_in = CATALA_NONE;
    const FpRafp__AcquisitionRafp* r = FpRafp__acquisition_rafp(&in);
    const auto points = detail::to_centipoints(r->FpRafp__points);
    if (!points) {
        return LegislationError::NonRepresentable;
    }
    b.out->points[i] = *points;
    return std::nullopt;
}

struct LiquidationBatch {
    const LiquidationRafpIn* in;
    const LiquidationRafpOut* out;
    const BaremesRafp* baremes;
    const ReformeRg* reforme;
};

std::optional<LegislationError> liquidation_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const LiquidationBatch*>(context);
    const Date effet = b.in->date_effet[i];
    const auto valeurs = valeurs_rafp_en_vigueur(b.baremes->valeurs, effet);
    if (!valeurs) {
        return LegislationError::MissingBareme;
    }
    const std::chrono::months age = age_au_premier_du_mois(b.in->date_naissance[i], effet);
    const Coefficient majoration = coefficient_rafp(b.baremes->majoration, age);
    FpRafp__LiquidationRafp_in in{};
    in.FpRafp__date_naissance_in = to_catala(b.in->date_naissance[i]);
    in.FpRafp__date_effet_in = to_catala(effet);
    in.FpRafp__date_admission_in = to_catala(b.in->date_admission[i]);
    in.FpRafp__points_in = to_catala(b.in->points[i]);
    in.FpRafp__valeur_service_in = to_catala(valeurs->service);
    in.FpRafp__majoration_age_in = to_catala(majoration);
    in.FpRafp__coefficient_conversion_in = to_catala(coefficient_rafp(b.baremes->capital, age));
    // Seul l'âge légal est commun au régime général (ReformeRg).
    const ReformeRg& r = *b.reforme;
    in.FpRafp__decalage_age_ouverture_droits_in = detail::contexte(r.decalage_age_ouverture_droits);
    in.FpRafp__decalage_aod_nes_a_partir_du_in = detail::contexte(r.decalage_aod_nes_a_partir_du);
    in.FpRafp__decalage_aod_effet_a_partir_du_in = detail::contexte(r.decalage_aod_effet_a_partir_du);
    in.FpRafp__seuil_rente_in = CATALA_NONE;

    const FpRafp__LiquidationRafp& res = *FpRafp__liquidation_rafp(&in);
    const auto rente = detail::to_cents(res.FpRafp__rente_mensuelle);
    const auto capital = detail::to_cents(res.FpRafp__capital);
    if (!rente || !capital) {
        return LegislationError::Overflow;
    }
    const LiquidationRafpOut& o = *b.out;
    o.statut[i] = *res.FpRafp__droit_ouvert != 0 ? StatutLiquidation::Liquidee : StatutLiquidation::DroitNonOuvert;
    o.date_ouverture_droits[i] = detail::to_date(res.FpRafp__date_ouverture_droits);
    o.majoration[i] = Taux{majoration.value() * 100};  // millièmes en cent-millièmes, exact
    o.rente_mensuelle[i] = *rente;
    o.capital[i] = *capital;
    return std::nullopt;
}

struct ServiceBatch {
    const ServiceRafpIn* in;
    const ServiceRafpOut* out;
    ValeurPointRafp valeur;
};

std::optional<LegislationError> service_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const ServiceBatch*>(context);
    FpRafp__ServiceRafp_in in{};
    in.FpRafp__points_in = to_catala(b.in->points[i]);
    in.FpRafp__majoration_age_in = to_catala(b.in->majoration[i]);
    in.FpRafp__valeur_service_in = to_catala(b.valeur);
    const auto rente = detail::to_cents(FpRafp__service_rafp(&in)->FpRafp__rente_mensuelle);
    if (!rente) {
        return LegislationError::Overflow;
    }
    b.out->rente_mensuelle[i] = *rente;
    return std::nullopt;
}

}  // namespace

BatchResult CatalaBackend::acquisition_rafp(Year annee, const AcquisitionRafpIn& in,
                                            const AcquisitionRafpOut& out) const {
    const std::size_t n = in.person.size();
    if (in.traitement.size() != n || in.primes.size() != n || out.points.size() != n) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const auto valeurs = valeurs_rafp_en_vigueur(baremes_.rafp.valeurs, un_janvier(annee));
    if (!valeurs) {
        return detail::whole_batch_failure(LegislationError::MissingBareme, in.person);
    }
    const AcquisitionBatch batch{&in, &out, annee, valeurs->acquisition};
    return detail::to_batch_result(detail::run_rows(n, &acquisition_row, &batch, detail::kRowsPerFreeLight), in.person);
}

BatchResult CatalaBackend::liquidation_rafp(const LiquidationRafpIn& in, const LiquidationRafpOut& out) const {
    const std::size_t n = in.person.size();
    if (in.date_naissance.size() != n || in.date_admission.size() != n || in.date_effet.size() != n ||
        in.points.size() != n || out.statut.size() != n || out.date_ouverture_droits.size() != n ||
        out.majoration.size() != n || out.rente_mensuelle.size() != n || out.capital.size() != n) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    if (baremes_.rafp.majoration.empty() || baremes_.rafp.capital.empty()) {
        return detail::whole_batch_failure(LegislationError::MissingBareme, in.person);
    }
    const LiquidationBatch batch{&in, &out, &baremes_.rafp, &reforme_};
    return detail::to_batch_result(detail::run_rows(n, &liquidation_row, &batch, detail::kRowsPerFreeLight), in.person);
}

BatchResult CatalaBackend::service_rafp(Year annee, const ServiceRafpIn& in, const ServiceRafpOut& out) const {
    const std::size_t n = in.person.size();
    if (in.points.size() != n || in.majoration.size() != n || out.rente_mensuelle.size() != n) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const auto valeurs = valeurs_rafp_en_vigueur(baremes_.rafp.valeurs, un_janvier(annee));
    if (!valeurs) {
        return detail::whole_batch_failure(LegislationError::MissingBareme, in.person);
    }
    const ServiceBatch batch{&in, &out, valeurs->service};
    return detail::to_batch_result(detail::run_rows(n, &service_row, &batch, detail::kRowsPerFreeLight), in.person);
}

}  // namespace microsim::legislation
