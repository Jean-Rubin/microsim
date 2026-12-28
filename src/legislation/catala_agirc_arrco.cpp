// Backend Catala, famille Agirc-Arrco : acquisition des points
// (legislation/agirc_arrco/aa_acquisition.catala_fr ; J3, tâche 5), liquidation et
// service (aa_liquidation.catala_fr ; J3, tâche 6).

#include "microsim/legislation/catala_backend.hpp"

#include "batch_checks.hpp"
#include "catala_glue.hpp"

extern "C" {
#include <Aa_acquisition.h>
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

std::optional<LegislationError> liquidation_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const LiquidationPointsBatch*>(context);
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
    const auto coefficient = detail::to_taux(r->AaLiquidation__coefficient_anticipation);
    const auto majoration = detail::to_centipoints(r->AaLiquidation__points_majoration);
    if (!coefficient || !majoration) {
        return LegislationError::NonRepresentable;
    }
    b.out->coefficient_anticipation[i] = *coefficient;
    b.out->points_majoration[i] = *majoration;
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

}  // namespace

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
        out.coefficient_anticipation.size() != n || out.points_majoration.size() != n) {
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
        out.pension_mensuelle.size() != n || out.pension_sans_majoration.size() != n ||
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
