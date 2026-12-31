// Backend Catala, coordination de la fonction publique et du régime général
// (legislation/fonction_publique/fp_coordination.catala_fr ; J4, tâche 5).

#include "microsim/legislation/catala_backend.hpp"

#include "batch_checks.hpp"
#include "catala_glue.hpp"

extern "C" {
#include <Fp_coordination.h>
}

#include <cstddef>
#include <optional>

namespace microsim::legislation {

namespace {

using detail::to_catala;

// Fonctions de ligne : appelées sous catala_do, aucun objet non trivialement destructible.

struct DroitBatch {
    const DroitPensionFpIn* in;
    const DroitPensionFpOut* out;
};

std::optional<LegislationError> droit_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const DroitBatch*>(context);
    FpCoordination__DroitAPension_in in{};
    in.FpCoordination__jours_services_in = to_catala(b.in->jours_services[i]);
    in.FpCoordination__date_radiation_in = to_catala(b.in->date_radiation[i]);
    in.FpCoordination__jours_services_minimum_in = CATALA_NONE;
    const FpCoordination__DroitAPension* r = FpCoordination__droit_a_pension(&in);
    b.out->droit[i] = *r->FpCoordination__droit_ouvert != 0 ? DroitPensionFp::Ouvert : DroitPensionFp::NonOuvert;
    return std::nullopt;
}

struct RetablissementBatch {
    const RetablissementRgIn* in;
    const RetablissementRgOut* out;
    const BaremesRg* baremes;
};

std::optional<LegislationError> retablissement_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const RetablissementBatch*>(context);
    const ValeursAnnuellesRg* valeurs = b.baremes->valeurs(b.in->annee[i]);
    if (valeurs == nullptr) {
        return LegislationError::MissingBareme;
    }
    FpCoordination__RetablissementAnnee_in in{};
    in.FpCoordination__salaire_porte_au_compte_in = to_catala(b.in->salaire_porte_au_compte[i]);
    in.FpCoordination__trimestres_cotises_in = to_catala(b.in->trimestres_cotises[i]);
    in.FpCoordination__trimestres_assimiles_in = to_catala(b.in->trimestres_assimiles[i]);
    in.FpCoordination__trimestres_avpf_in =
        to_catala(b.in->trimestres_avpf.empty() ? Trimestres{0} : b.in->trimestres_avpf[i]);
    in.FpCoordination__traitement_in = to_catala(b.in->traitement[i]);
    in.FpCoordination__trimestres_services_in = to_catala(b.in->trimestres_services[i]);
    in.FpCoordination__plafond_annuel_in = to_catala(valeurs->plafond_annuel);
    in.FpCoordination__trimestres_max_par_annee_in = CATALA_NONE;
    const FpCoordination__RetablissementAnnee* r = FpCoordination__retablissement_annee(&in);
    const auto salaire = detail::to_cents(r->FpCoordination__salaire_retabli);
    const auto cotises = detail::to_trimestres(r->FpCoordination__trimestres_cotises_retablis);
    const auto assimiles = detail::to_trimestres(r->FpCoordination__trimestres_assimiles_retablis);
    const auto avpf = detail::to_trimestres(r->FpCoordination__trimestres_avpf_retablis);
    if (!salaire || !cotises || !assimiles || !avpf) {
        return LegislationError::Overflow;
    }
    b.out->salaire_porte_au_compte[i] = *salaire;
    b.out->trimestres_cotises[i] = *cotises;
    b.out->trimestres_assimiles[i] = *assimiles;
    if (!b.out->trimestres_avpf.empty()) {
        b.out->trimestres_avpf[i] = *avpf;
    }
    return std::nullopt;
}

struct EnfantsFpBatch {
    const EnfantsFpIn* in;
    const EnfantsFpOut* out;
};

std::optional<LegislationError> enfants_fp_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const EnfantsFpBatch*>(context);
    const QualiteParent q = b.in->qualite[i];
    const bool mere = q == QualiteParent::Mere || q == QualiteParent::MereCoupleMemeSexe;
    FpCoordination__AttributionEnfant_in in{};
    in.FpCoordination__date_effet_publique_in = to_catala(b.in->date_effet_publique[i]);
    in.FpCoordination__date_naissance_enfant_in = to_catala(b.in->naissance_enfant[i]);
    in.FpCoordination__est_la_mere_in = catala_new_bool(mere ? 1 : 0);
    in.FpCoordination__date_recrutement_in = to_catala(b.in->recrutement[i]);
    in.FpCoordination__trimestres_selon_regime_general_in = to_catala(b.in->trimestres_rg[i]);
    in.FpCoordination__bonification_enfant_ne_avant_2004_in = CATALA_NONE;
    in.FpCoordination__bonification_enfant_ne_des_2004_in = CATALA_NONE;
    in.FpCoordination__duree_enfant_ne_des_2004_in = CATALA_NONE;
    const FpCoordination__AttributionEnfant* r = FpCoordination__attribution_enfant(&in);
    const auto bonification = detail::to_trimestres(r->FpCoordination__bonification);
    const auto majoration = detail::to_trimestres(r->FpCoordination__majoration);
    const auto rg = detail::to_trimestres(r->FpCoordination__trimestres_regime_general);
    if (!bonification || !majoration || !rg) {
        return LegislationError::Overflow;
    }
    b.out->bonification[i] = *bonification;
    b.out->majoration[i] = *majoration;
    b.out->trimestres_rg[i] = *rg;
    return std::nullopt;
}

}  // namespace

BatchResult CatalaBackend::droit_pension_fp(const DroitPensionFpIn& in, const DroitPensionFpOut& out) const {
    const std::size_t n = in.person.size();
    if (in.jours_services.size() != n || in.date_radiation.size() != n || out.droit.size() != n) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const DroitBatch batch{&in, &out};
    return detail::to_batch_result(detail::run_rows(n, &droit_row, &batch, detail::kRowsPerFreeLight), in.person);
}

BatchResult CatalaBackend::retablissement_rg(const RetablissementRgIn& in, const RetablissementRgOut& out) const {
    const std::size_t n = in.person.size();
    if (in.annee.size() != n || in.salaire_porte_au_compte.size() != n || in.trimestres_cotises.size() != n ||
        in.trimestres_assimiles.size() != n || in.traitement.size() != n || in.trimestres_services.size() != n ||
        out.salaire_porte_au_compte.size() != n || out.trimestres_cotises.size() != n ||
        out.trimestres_assimiles.size() != n || !detail::avpf_valide(in.trimestres_avpf, out.trimestres_avpf, n)) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const RetablissementBatch batch{&in, &out, &baremes_};
    return detail::to_batch_result(detail::run_rows(n, &retablissement_row, &batch, detail::kRowsPerFreeLight),
                                   in.person);
}

BatchResult CatalaBackend::enfants_fp(const EnfantsFpIn& in, const EnfantsFpOut& out) const {
    const std::size_t n = in.person.size();
    if (in.date_effet_publique.size() != n || in.naissance_enfant.size() != n || in.qualite.size() != n ||
        in.recrutement.size() != n || in.trimestres_rg.size() != n || out.bonification.size() != n ||
        out.majoration.size() != n || out.trimestres_rg.size() != n) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const EnfantsFpBatch batch{&in, &out};
    return detail::to_batch_result(detail::run_rows(n, &enfants_fp_row, &batch, detail::kRowsPerFreeLight), in.person);
}

}  // namespace microsim::legislation
