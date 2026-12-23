// Backend Catala, famille Agirc-Arrco : acquisition des points
// (legislation/agirc_arrco/aa_acquisition.catala_fr ; J3, tâche 5).

#include "microsim/legislation/catala_backend.hpp"

#include "batch_checks.hpp"
#include "catala_glue.hpp"

extern "C" {
#include <Aa_acquisition.h>
}

#include <cstddef>
#include <optional>

namespace microsim::legislation {

namespace {

using detail::to_catala;
using detail::whole_batch_failure;

struct PointsBatch {
    const AcquisitionAgircArrcoIn* in;
    const AcquisitionAgircArrcoOut* out;
    Cents plafond_annuel;
    ValeurPoint valeur_achat;
    Jours jours_de_l_annee;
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
    // Leviers de réforme : tâche 6 de docs/plan-J3.md. D'ici là, valeurs du droit.
    in.AaAcquisition__taux_tranche_1_in = CATALA_NONE;
    in.AaAcquisition__taux_tranche_2_in = CATALA_NONE;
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
    const std::optional<ValeurPoint> achat = valeur_point_en_vigueur(
        baremes_.agirc_arrco_valeur_achat, Date{annee / std::chrono::January / std::chrono::day{1}});
    if (valeurs == nullptr || !achat) {
        return whole_batch_failure(LegislationError::MissingBareme, in.person);
    }
    const PointsBatch batch{&in, &out, valeurs->plafond_annuel, *achat, Jours{annee.is_leap() ? 366 : 365}};
    return detail::to_batch_result(detail::run_rows(n, &points_row, &batch, detail::kRowsPerFreeLight), in.person);
}

}  // namespace microsim::legislation
