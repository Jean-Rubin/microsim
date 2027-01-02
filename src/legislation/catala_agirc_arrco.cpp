// Backend Catala, famille Agirc-Arrco : acquisition des points
// (legislation/agirc_arrco/aa_acquisition.catala_fr ; J3, tâche 5), liquidation et
// service (aa_liquidation.catala_fr ; J3, tâche 6), droits d'avant 2019 (aa_avant_2019.catala_fr ;
// J5, tâche 5), coefficients de solidarité et majorants (aa_coefficients_temporaires.catala_fr ; idem).

#include "microsim/legislation/catala_backend.hpp"

#include "microsim/calendar.hpp"

#include "batch_checks.hpp"
#include "catala_glue.hpp"

extern "C" {
#include <Aa_acquisition.h>
#include <Aa_avant_2019.h>
#include <Aa_coefficients_temporaires.h>
#include <Aa_liquidation.h>
}

#include <cstddef>
#include <optional>

namespace microsim::legislation {

namespace {

using detail::to_catala;
using detail::whole_batch_failure;

/// Une seule ligne : la valeur d'achat d'une année, levier de réforme compris.
struct ValeurAchatBatch {
    ValeurPoint publiee;
    std::optional<Taux> coefficient;  ///< vide avant sa date d'effet
    ValeurPoint* out;
};

std::optional<LegislationError> valeur_achat_row(const void* context, std::size_t) {
    const auto& b = *static_cast<const ValeurAchatBatch*>(context);
    AaAcquisition__ValeurAchatAppliquee_in in{};
    in.AaAcquisition__valeur_achat_in = to_catala(b.publiee);
    in.AaAcquisition__coefficient_valeur_achat_in = detail::contexte(b.coefficient);
    const AaAcquisition__ValeurAchatAppliquee* r = AaAcquisition__valeur_achat_appliquee(&in);
    const auto v = detail::to_valeur_point(r->AaAcquisition__valeur);
    if (!v) {
        return LegislationError::NonRepresentable;
    }
    *b.out = *v;
    return std::nullopt;
}

struct PointsBatch {
    const AcquisitionAgircArrcoIn* in;
    const AcquisitionAgircArrcoOut* out;
    Cents plafond_annuel;
    ValeurPoint valeur_achat;  ///< levier de réforme compris
    Jours jours_de_l_annee;
    ReformeAgircArrco leviers;  ///< vides avant leur date d'effet
};

// Appelée sous catala_do : aucun objet non trivialement destructible.
std::optional<LegislationError> points_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const PointsBatch*>(context);
    AaAcquisition__AcquisitionPoints_in in{};
    in.AaAcquisition__salaire_annuel_in = to_catala(b.in->salaire_annuel[i]);
    in.AaAcquisition__jours_emploi_in = to_catala(b.in->jours_emploi[i]);
    in.AaAcquisition__salaire_reference_chomage_in = to_catala(b.in->salaire_reference_chomage[i]);
    in.AaAcquisition__jours_chomage_indemnise_in = to_catala(b.in->jours_chomage_indemnise[i]);
    in.AaAcquisition__jours_de_l_annee_in = to_catala(b.jours_de_l_annee);
    in.AaAcquisition__plafond_annuel_in = to_catala(b.plafond_annuel);
    in.AaAcquisition__valeur_achat_in = to_catala(b.valeur_achat);
    in.AaAcquisition__taux_tranche_1_in = detail::contexte(b.leviers.taux_tranche_1);
    in.AaAcquisition__taux_tranche_2_in = detail::contexte(b.leviers.taux_tranche_2);
    in.AaAcquisition__plafonds_tranche_2_in = CATALA_NONE;
    in.AaAcquisition__plafonds_reference_chomage_in = CATALA_NONE;
    const AaAcquisition__AcquisitionPoints* r = AaAcquisition__acquisition_points(&in);
    const auto t1 = detail::to_centipoints(r->AaAcquisition__points_tranche_1);
    const auto t2 = detail::to_centipoints(r->AaAcquisition__points_tranche_2);
    if (!t1 || !t2) {
        return LegislationError::NonRepresentable;
    }
    b.out->points_tranche_1[i] = *t1;
    b.out->points_tranche_2[i] = *t2;
    return std::nullopt;
}

struct PointsAvant2019Batch {
    const AcquisitionAgircArrcoIn* in;
    const AcquisitionAgircArrcoOut* out;
    int annee;
    Cents plafond_annuel;
    ValeurPoint achat_arrco;
    ValeurPoint achat_agirc;
    Jours jours_de_l_annee;
};

std::optional<LegislationError> points_avant_2019_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const PointsAvant2019Batch*>(context);
    AaAvant2019__AcquisitionPointsAvant2019_in in{};
    in.AaAvant2019__annee_in = detail::to_catala_int(b.annee);
    in.AaAvant2019__salaire_annuel_in = to_catala(b.in->salaire_annuel[i]);
    in.AaAvant2019__jours_emploi_in = to_catala(b.in->jours_emploi[i]);
    in.AaAvant2019__salaire_reference_chomage_in = to_catala(b.in->salaire_reference_chomage[i]);
    in.AaAvant2019__jours_chomage_indemnise_in = to_catala(b.in->jours_chomage_indemnise[i]);
    in.AaAvant2019__jours_de_l_annee_in = to_catala(b.jours_de_l_annee);
    in.AaAvant2019__plafond_annuel_in = to_catala(b.plafond_annuel);
    in.AaAvant2019__salaire_reference_arrco_in = to_catala(b.achat_arrco);
    in.AaAvant2019__salaire_reference_agirc_in = to_catala(b.achat_agirc);
    in.AaAvant2019__taux_arrco_in = CATALA_NONE;
    in.AaAvant2019__taux_agirc_in = CATALA_NONE;
    in.AaAvant2019__plafonds_agirc_in = CATALA_NONE;
    in.AaAvant2019__plafonds_reference_chomage_in = CATALA_NONE;
    const AaAvant2019__AcquisitionPointsAvant2019* r = AaAvant2019__acquisition_points_avant2019(&in);
    const auto arrco = detail::to_centipoints(r->AaAvant2019__points_arrco);
    const auto agirc = detail::to_centipoints(r->AaAvant2019__points_agirc);
    if (!arrco || !agirc) {
        return LegislationError::NonRepresentable;
    }
    b.out->points_tranche_1[i] = *arrco;
    b.out->points_tranche_2[i] = *agirc;
    return std::nullopt;
}

Date un_janvier(Year y) noexcept { return Date{std::chrono::sys_days{y / std::chrono::January / std::chrono::day{1}}}; }

/// Leviers qui agissent l'année `annee` : tous, ou aucun.
ReformeAgircArrco leviers_de(const ReformeAgircArrco& r, Year annee) noexcept {
    return r.active(annee) ? r : ReformeAgircArrco{};
}

struct LiquidationPointsBatch {
    const LiquidationAgircArrcoIn* in;
    const LiquidationAgircArrcoOut* out;
    const BaremesRg* baremes;
};

const AaLiquidation__PointsParPeriode* to_catala(const PointsAcquis& p) {
    auto* s = static_cast<AaLiquidation__PointsParPeriode*>(catala_malloc(sizeof(AaLiquidation__PointsParPeriode)));
    s->AaLiquidation__arrco_avant_1999 = detail::to_catala(p.arrco_avant_1999);
    s->AaLiquidation__arrco_1999_2011 = detail::to_catala(p.arrco_1999_2011);
    s->AaLiquidation__arrco_2012_2018 = detail::to_catala(p.arrco_2012_2018);
    s->AaLiquidation__agirc_avant_2012 = detail::to_catala(p.agirc_avant_2012);
    s->AaLiquidation__agirc_2012_2018 = detail::to_catala(p.agirc_2012_2018);
    s->AaLiquidation__depuis_2019 = detail::to_catala(p.depuis_2019);
    return s;
}

/// Effet avant 2019 : pension, et montants de l'année d'effet.
std::optional<LegislationError> liquidation_avant_2019(const LiquidationPointsBatch& b, std::size_t i) {
    const Date janvier = un_janvier(std::chrono::year_month_day{b.in->date_effet[i]}.year());
    const std::optional<ValeurPoint> arrco = valeur_point_en_vigueur(b.baremes->agirc_arrco_valeur_service, janvier);
    const std::optional<ValeurPoint> agirc = valeur_point_en_vigueur(b.baremes->agirc_valeur_service, janvier);
    if (!arrco || !agirc) {
        return LegislationError::MissingBareme;
    }
    AaAvant2019__LiquidationPointsAvant2019_in in{};
    in.AaAvant2019__date_naissance_in = to_catala(b.in->date_naissance[i]);
    in.AaAvant2019__date_effet_in = to_catala(b.in->date_effet[i]);
    in.AaAvant2019__points_in = to_catala(b.in->points[i]);
    in.AaAvant2019__trimestres_decote_in = to_catala(b.in->trimestres_decote[i]);
    const bool provisoire = !b.in->nature.empty() && b.in->nature[i] == NatureLiquidation::Provisoire;
    in.AaAvant2019__liquidation_provisoire_in = catala_new_bool(provisoire ? 1 : 0);
    in.AaAvant2019__nombre_enfants_in = to_catala(b.in->nombre_enfants_eus[i]);
    in.AaAvant2019__valeur_service_arrco_in = to_catala(*arrco);
    in.AaAvant2019__valeur_service_agirc_in = to_catala(*agirc);
    in.AaAvant2019__nombre_enfants_majoration_in = CATALA_NONE;
    in.AaAvant2019__plafond_majoration_arrco_in = CATALA_NONE;
    in.AaAvant2019__plafond_majoration_agirc_in = CATALA_NONE;
    const AaAvant2019__LiquidationPointsAvant2019* r = AaAvant2019__liquidation_points_avant2019(&in);
    const auto total = detail::to_centipoints(r->AaAvant2019__total);
    const auto coefficient = detail::to_taux(r->AaAvant2019__coefficient_anticipation);
    const auto majoration = detail::to_centipoints(r->AaAvant2019__points_majoration);
    const auto pension = detail::to_cents(r->AaAvant2019__pension_mensuelle);
    const auto sans_majoration = detail::to_cents(r->AaAvant2019__pension_sans_majoration);
    const auto pleine = detail::to_cents(r->AaAvant2019__pension_sans_majoration_ni_minoration);
    if (!total || !coefficient || !majoration || !pension || !sans_majoration || !pleine) {
        return LegislationError::NonRepresentable;
    }
    b.out->points_total[i] = *total;
    b.out->coefficient_anticipation[i] = *coefficient;
    b.out->points_majoration[i] = *majoration;
    b.out->pension_mensuelle[i] = *pension;
    b.out->pension_sans_majoration[i] = *sans_majoration;
    b.out->pension_sans_majoration_ni_minoration[i] = *pleine;
    return std::nullopt;
}

std::optional<LegislationError> liquidation_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const LiquidationPointsBatch*>(context);
    if (std::chrono::year_month_day{b.in->date_effet[i]}.year() < kPremiereAnneeUnifiee) {
        return liquidation_avant_2019(b, i);
    }
    const std::optional<ValeurPoint> valeur =
        valeur_point_en_vigueur(b.baremes->agirc_arrco_valeur_service, b.in->date_effet[i]);
    const std::optional<Cents> plafond =
        montant_en_vigueur(b.baremes->agirc_arrco_plafond_majoration, b.in->date_effet[i]);
    if (!valeur || !plafond) {
        return LegislationError::MissingBareme;
    }
    AaLiquidation__LiquidationPoints_in in{};
    in.AaLiquidation__date_naissance_in = to_catala(b.in->date_naissance[i]);
    in.AaLiquidation__points_in = to_catala(b.in->points[i]);
    in.AaLiquidation__trimestres_decote_in = to_catala(b.in->trimestres_decote[i]);
    const bool provisoire = !b.in->nature.empty() && b.in->nature[i] == NatureLiquidation::Provisoire;
    in.AaLiquidation__liquidation_provisoire_in = catala_new_bool(provisoire ? 1 : 0);
    in.AaLiquidation__nombre_enfants_in = to_catala(b.in->nombre_enfants_eus[i]);
    in.AaLiquidation__valeur_service_in = to_catala(*valeur);
    in.AaLiquidation__plafond_majoration_in = to_catala(*plafond);
    in.AaLiquidation__taux_majoration_enfants_in = CATALA_NONE;
    in.AaLiquidation__nombre_enfants_majoration_in = CATALA_NONE;
    const AaLiquidation__LiquidationPoints* r = AaLiquidation__liquidation_points(&in);
    const auto total = detail::to_centipoints(r->AaLiquidation__total);
    const auto coefficient = detail::to_taux(r->AaLiquidation__coefficient_anticipation);
    const auto majoration = detail::to_centipoints(r->AaLiquidation__points_majoration);
    if (!total || !coefficient || !majoration) {
        return LegislationError::NonRepresentable;
    }
    b.out->points_total[i] = *total;
    b.out->coefficient_anticipation[i] = *coefficient;
    b.out->points_majoration[i] = *majoration;
    b.out->pension_mensuelle[i] = Cents{0};
    b.out->pension_sans_majoration[i] = Cents{0};
    b.out->pension_sans_majoration_ni_minoration[i] = Cents{0};
    return std::nullopt;
}

/// Une seule ligne : la valeur du point d'une année, réforme active.
struct ValeurServiceBatch {
    const BaremesRg* baremes;
    const ReformeAgircArrco* reforme;
    Year annee;
    ValeurPoint* out;
};

std::optional<LegislationError> valeur_service_row(const void* context, std::size_t) {
    const auto& b = *static_cast<const ValeurServiceBatch*>(context);
    // Valeur de la veille de l'effet, puis une évolution par année jusqu'à `annee`.
    const Year premiere = std::chrono::year_month_day{*b.reforme->effet_a_partir_du}.year();
    const auto valeur = [&](Year y) {
        return valeur_point_en_vigueur(b.baremes->agirc_arrco_valeur_service, un_janvier(y));
    };
    const std::optional<ValeurPoint> depart = valeur(premiere - std::chrono::years{1});
    if (!depart) {
        return LegislationError::MissingBareme;
    }
    const auto n = static_cast<std::size_t>(static_cast<int>(b.annee) - static_cast<int>(premiere) + 1);
    auto* liste = static_cast<catala_array*>(catala_malloc(sizeof(catala_array)));
    auto** elements = static_cast<const void**>(catala_malloc(n * sizeof(void*)));
    ValeurPoint avant = *depart;
    for (std::size_t k = 0; k < n; ++k) {
        // Présente : les séries n'ont pas de fin (valeur_point_en_vigueur).
        const ValeurPoint apres = *valeur(premiere + std::chrono::years{static_cast<int>(k)});
        auto* e = static_cast<AaLiquidation__EvolutionValeur*>(catala_malloc(sizeof(AaLiquidation__EvolutionValeur)));
        e->AaLiquidation__avant = to_catala(avant);
        e->AaLiquidation__apres = to_catala(apres);
        elements[k] = e;
        avant = apres;
    }
    liste->size = n;
    liste->elements = elements;
    AaLiquidation__ValeurServiceAppliquee_in in{};
    in.AaLiquidation__valeur_depart_in = to_catala(*depart);
    in.AaLiquidation__evolutions_in = liste;
    in.AaLiquidation__coefficient_valeur_service_in = detail::contexte(b.reforme->coefficient_valeur_service);
    in.AaLiquidation__sous_indexation_in = detail::contexte(b.reforme->sous_indexation);
    const AaLiquidation__ValeurServiceAppliquee* r = AaLiquidation__valeur_service_appliquee(&in);
    const auto v = detail::to_valeur_point(r->AaLiquidation__valeur);
    if (!v) {
        return LegislationError::NonRepresentable;
    }
    *b.out = *v;
    return std::nullopt;
}

struct ServicePointsBatch {
    const ServiceAgircArrcoIn* in;
    const ServiceAgircArrcoOut* out;
    ValeurPoint valeur;
};

std::optional<LegislationError> service_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const ServicePointsBatch*>(context);
    AaLiquidation__ServicePoints_in in{};
    in.AaLiquidation__points_in = to_catala(b.in->points[i]);
    in.AaLiquidation__coefficient_anticipation_in = to_catala(b.in->coefficient_anticipation[i]);
    in.AaLiquidation__points_majoration_in = to_catala(b.in->points_majoration[i]);
    in.AaLiquidation__valeur_service_in = to_catala(b.valeur);
    const CoefficientDeLAnnee c = b.in->temporaire.empty() ? CoefficientDeLAnnee{} : b.in->temporaire[i];
    in.AaLiquidation__coefficient_temporaire_in = to_catala(c.valeur);
    in.AaLiquidation__mois_avec_coefficient_in = detail::to_catala_int(c.appliques.count());
    in.AaLiquidation__mois_servis_in = detail::to_catala_int(c.servis.count());
    const AaLiquidation__ServicePoints* r = AaLiquidation__service_points(&in);
    const auto total = detail::to_cents(r->AaLiquidation__pension_mensuelle);
    const auto sans_majoration = detail::to_cents(r->AaLiquidation__pension_sans_majoration);
    const auto pleine = detail::to_cents(r->AaLiquidation__pension_sans_majoration_ni_minoration);
    if (!total || !sans_majoration || !pleine) {
        return LegislationError::Overflow;
    }
    b.out->pension_mensuelle[i] = *total;
    b.out->pension_sans_majoration[i] = *sans_majoration;
    b.out->pension_sans_majoration_ni_minoration[i] = *pleine;
    return std::nullopt;
}

struct CoefficientTemporaireBatch {
    const CoefficientTemporaireIn* in;
    const CoefficientTemporaireOut* out;
    const BaremesRg* baremes;
};

const AaCoefficientsTemporaires__AvisImposition* avis(Cents revenu, const SeuilsCsgRetraite& s) {
    auto* seuils = static_cast<AaCoefficientsTemporaires__SeuilsCsg*>(
        catala_malloc(sizeof(AaCoefficientsTemporaires__SeuilsCsg)));
    seuils->AaCoefficientsTemporaires__exoneration = to_catala(s.exoneration);
    seuils->AaCoefficientsTemporaires__exoneration_demi_part = to_catala(s.exoneration_demi_part);
    seuils->AaCoefficientsTemporaires__taux_reduit = to_catala(s.taux_reduit);
    seuils->AaCoefficientsTemporaires__taux_reduit_demi_part = to_catala(s.taux_reduit_demi_part);
    auto* a = static_cast<AaCoefficientsTemporaires__AvisImposition*>(
        catala_malloc(sizeof(AaCoefficientsTemporaires__AvisImposition)));
    a->AaCoefficientsTemporaires__revenu = to_catala(revenu);
    a->AaCoefficientsTemporaires__seuils = seuils;
    return a;
}

std::optional<LegislationError> coefficient_temporaire_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const CoefficientTemporaireBatch*>(context);
    const Date effet = b.in->date_effet[i];
    const std::optional<SeuilsCsgRetraite> dernier = seuils_csg_en_vigueur(b.baremes->csg_retraite, effet);
    const std::optional<SeuilsCsgRetraite> avant =
        seuils_csg_en_vigueur(b.baremes->csg_retraite, add_years(effet, std::chrono::years{-1}));
    if (!dernier || !avant) {
        return LegislationError::MissingBareme;
    }
    AaCoefficientsTemporaires__SituationCsgPension_in foyer{};
    foyer.AaCoefficientsTemporaires__dernier_in = avis(b.in->revenu_dernier[i], *dernier);
    foyer.AaCoefficientsTemporaires__avant_dernier_in = avis(b.in->revenu_avant_dernier[i], *avant);
    foyer.AaCoefficientsTemporaires__demi_parts_en_plus_in = detail::to_catala_int(b.in->demi_parts_en_plus[i].value());
    const AaCoefficientsTemporaires__SituationCsgPension* csg =
        AaCoefficientsTemporaires__situation_csg_pension(&foyer);

    const TauxPleinRempli rempli = b.in->rempli[i];
    AaCoefficientsTemporaires__CoefficientTemporaire_in in{};
    in.AaCoefficientsTemporaires__date_naissance_in = to_catala(b.in->date_naissance[i]);
    in.AaCoefficientsTemporaires__date_effet_in = to_catala(effet);
    in.AaCoefficientsTemporaires__taux_plein_in =
        catala_new_bool(b.in->coefficient_anticipation[i] == Taux{100'000} ? 1 : 0);
    in.AaCoefficientsTemporaires__annees_de_report_in = detail::to_catala_int(b.in->report[i].count());
    in.AaCoefficientsTemporaires__taux_plein_avant_2019_in =
        catala_new_bool(rempli == TauxPleinRempli::AvantJanvier2019 ? 1 : 0);
    in.AaCoefficientsTemporaires__taux_plein_avant_decembre_2023_in =
        catala_new_bool(rempli != TauxPleinRempli::Ensuite ? 1 : 0);
    in.AaCoefficientsTemporaires__situation_csg_in = csg->AaCoefficientsTemporaires__situation;
    in.AaCoefficientsTemporaires__coefficient_solidarite_in = CATALA_NONE;
    in.AaCoefficientsTemporaires__coefficient_solidarite_reduit_in = CATALA_NONE;
    const AaCoefficientsTemporaires__CoefficientTemporaire* r = AaCoefficientsTemporaires__coefficient_temporaire(&in);
    const auto coefficient = detail::to_taux(r->AaCoefficientsTemporaires__coefficient);
    if (!coefficient) {
        return LegislationError::NonRepresentable;
    }
    b.out->coefficient[i] = *coefficient;
    b.out->date_fin[i] = detail::to_date(r->AaCoefficientsTemporaires__date_fin);
    return std::nullopt;
}

}  // namespace

BatchResult CatalaBackend::coefficient_temporaire(const CoefficientTemporaireIn& in,
                                                  const CoefficientTemporaireOut& out) const {
    const std::size_t n = in.person.size();
    if (in.date_naissance.size() != n || in.date_effet.size() != n || in.coefficient_anticipation.size() != n ||
        in.report.size() != n || in.rempli.size() != n || in.revenu_dernier.size() != n ||
        in.revenu_avant_dernier.size() != n || in.demi_parts_en_plus.size() != n || out.coefficient.size() != n ||
        out.date_fin.size() != n) {
        return whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const CoefficientTemporaireBatch batch{&in, &out, &baremes_};
    return detail::to_batch_result(detail::run_rows(n, &coefficient_temporaire_row, &batch, detail::kRowsPerFreeLight),
                                   in.person);
}

BatchResult CatalaBackend::acquisition_agirc_arrco(Year annee, const AcquisitionAgircArrcoIn& in,
                                                   const AcquisitionAgircArrcoOut& out) const {
    const std::size_t n = in.person.size();
    if (in.salaire_annuel.size() != n || in.jours_emploi.size() != n || in.salaire_reference_chomage.size() != n ||
        in.jours_chomage_indemnise.size() != n || out.points_tranche_1.size() != n ||
        out.points_tranche_2.size() != n) {
        return whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const ValeursAnnuellesRg* valeurs = baremes_.valeurs(annee);
    if (valeurs == nullptr) {
        return whole_batch_failure(LegislationError::MissingBareme, in.person);
    }
    if (annee < kPremiereAnneeUnifiee) {
        const auto arrco = valeur_point_en_vigueur(baremes_.agirc_arrco_valeur_achat, un_janvier(annee));
        const auto agirc = valeur_point_en_vigueur(baremes_.agirc_valeur_achat, un_janvier(annee));
        if (!arrco || !agirc) {
            return whole_batch_failure(LegislationError::MissingBareme, in.person);
        }
        const PointsAvant2019Batch avant{&in,    &out,   static_cast<int>(annee), valeurs->plafond_annuel,
                                         *arrco, *agirc, Jours{annee.is_leap() ? 366 : 365}};
        return detail::to_batch_result(detail::run_rows(n, &points_avant_2019_row, &avant, detail::kRowsPerFreeLight),
                                       in.person);
    }
    const auto achat = valeur_achat_appliquee(annee);
    if (!achat) {
        return whole_batch_failure(achat.error(), in.person);
    }
    const PointsBatch batch{&in, &out, valeurs->plafond_annuel, *achat, Jours{annee.is_leap() ? 366 : 365},
                            leviers_de(reforme_aa_, annee)};
    return detail::to_batch_result(detail::run_rows(n, &points_row, &batch, detail::kRowsPerFreeLight), in.person);
}

std::expected<ValeurPoint, LegislationError> CatalaBackend::valeur_achat_appliquee(Year annee) const {
    const auto publiee = valeur_point_en_vigueur(baremes_.agirc_arrco_valeur_achat, un_janvier(annee));
    if (!publiee) {
        return std::unexpected(LegislationError::MissingBareme);
    }
    ValeurPoint valeur{0};
    const ValeurAchatBatch batch{*publiee, leviers_de(reforme_aa_, annee).coefficient_valeur_achat, &valeur};
    const auto echecs = detail::run_rows(1, &valeur_achat_row, &batch);
    if (!echecs.empty()) {
        return std::unexpected(echecs.front().error);
    }
    return valeur;
}

BatchResult CatalaBackend::liquidation_agirc_arrco(const LiquidationAgircArrcoIn& in,
                                                   const LiquidationAgircArrcoOut& out) const {
    const std::size_t n = in.person.size();
    if (in.date_naissance.size() != n || in.date_effet.size() != n || in.points.size() != n ||
        in.trimestres_decote.size() != n || in.nombre_enfants_eus.size() != n || !detail::facultative(in.nature, n) ||
        out.points_total.size() != n || out.coefficient_anticipation.size() != n || out.points_majoration.size() != n ||
        out.pension_mensuelle.size() != n || out.pension_sans_majoration.size() != n ||
        out.pension_sans_majoration_ni_minoration.size() != n) {
        return whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const LiquidationPointsBatch batch{&in, &out, &baremes_};
    return detail::to_batch_result(detail::run_rows(n, &liquidation_row, &batch, detail::kRowsPerFreeLight), in.person);
}

std::expected<ValeurPoint, LegislationError> CatalaBackend::valeur_service_appliquee(Year annee) const {
    if (!reforme_aa_.active(annee)) {
        // Sans réforme, la règle ValeurServiceAppliquee rend la valeur de l'année.
        const auto v = valeur_point_en_vigueur(baremes_.agirc_arrco_valeur_service, un_janvier(annee));
        return v ? std::expected<ValeurPoint, LegislationError>{*v} : std::unexpected(LegislationError::MissingBareme);
    }
    ValeurPoint valeur{0};
    const ValeurServiceBatch batch{&baremes_, &reforme_aa_, annee, &valeur};
    const auto echecs = detail::run_rows(1, &valeur_service_row, &batch);
    if (!echecs.empty()) {
        return std::unexpected(echecs.front().error);
    }
    return valeur;
}

BatchResult CatalaBackend::service_agirc_arrco(Year annee, const ServiceAgircArrcoIn& in,
                                               const ServiceAgircArrcoOut& out) const {
    const std::size_t n = in.person.size();
    if (in.points.size() != n || in.coefficient_anticipation.size() != n || in.points_majoration.size() != n ||
        !detail::facultative(in.temporaire, n) || out.pension_mensuelle.size() != n || out.pension_sans_majoration.size() != n ||
        out.pension_sans_majoration_ni_minoration.size() != n) {
        return whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const auto valeur = valeur_service_appliquee(annee);
    if (!valeur) {
        return whole_batch_failure(valeur.error(), in.person);
    }
    const ServicePointsBatch batch{&in, &out, *valeur};
    return detail::to_batch_result(detail::run_rows(n, &service_row, &batch, detail::kRowsPerFreeLight), in.person);
}

}  // namespace microsim::legislation
