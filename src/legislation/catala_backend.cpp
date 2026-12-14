#include "microsim/legislation/catala_backend.hpp"

#include "catala_glue.hpp"

extern "C" {
#include <Rg_acquisition.h>
#include <Rg_liquidation.h>
}

namespace microsim::legislation {
namespace {

using detail::contexte;
using detail::to_catala;

BatchResult whole_batch_failure(LegislationError e, std::span<const PersonId> person) {
    std::vector<LegislationFailure> out;
    if (e == LegislationError::SizeMismatch) {
        out.push_back(LegislationFailure{PersonId::invalid(), e});
    } else {
        out.reserve(person.size());
        for (const PersonId p : person) {
            out.push_back(LegislationFailure{p, e});
        }
    }
    return std::unexpected(std::move(out));
}

// Les variables `contexte` sont reconstruites à chaque ligne : une valeur Catala
// ne survit pas à catala_free_all (detail::run_rows), et leur coût est
// négligeable devant celui de la liquidation.

// --- Acquisition --------------------------------------------------------------------

struct AcquisitionBatch {
    const AcquisitionRgIn* in;
    const AcquisitionRgOut* out;
    const ValeursAnnuellesRg* valeurs;
    const ReformeRg* reforme;
};

const catala_option* contexte_heures(const std::optional<std::chrono::hours>& h) {
    return h ? detail::some_contexte(detail::to_catala_int(h->count())) : CATALA_NONE;
}

// Appelée sous catala_do : aucun objet non trivialement destructible.
std::optional<LegislationError> acquisition_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const AcquisitionBatch*>(context);
    RgAcquisition__AcquisitionAnnuelle_in in{};
    in.RgAcquisition__salaire_annuel_in = to_catala(b.in->salaire_annuel[i]);
    in.RgAcquisition__jours_chomage_indemnise_in = to_catala(b.in->jours_chomage_indemnise[i]);
    in.RgAcquisition__smic_horaire_1er_janvier_in = to_catala(b.valeurs->smic_horaire_1er_janvier);
    in.RgAcquisition__plafond_annuel_in = to_catala(b.valeurs->plafond_annuel);
    in.RgAcquisition__heures_smic_par_trimestre_in = contexte_heures(b.reforme->heures_smic_par_trimestre);
    in.RgAcquisition__jours_chomage_par_trimestre_in = contexte(b.reforme->jours_chomage_par_trimestre);
    in.RgAcquisition__trimestres_max_par_annee_in = contexte(b.reforme->trimestres_max_par_annee);

    const RgAcquisition__AcquisitionAnnuelle* r = RgAcquisition__acquisition_annuelle(&in);
    const auto salaire = detail::to_cents(r->RgAcquisition__salaire_porte_au_compte);
    const auto cotises = detail::to_trimestres(r->RgAcquisition__trimestres_cotises);
    const auto assimiles = detail::to_trimestres(r->RgAcquisition__trimestres_assimiles);
    if (!salaire || !cotises || !assimiles) {
        return LegislationError::Overflow;
    }
    b.out->salaire_porte_au_compte[i] = *salaire;
    b.out->trimestres_cotises[i] = *cotises;
    b.out->trimestres_assimiles[i] = *assimiles;
    return std::nullopt;
}

// --- Liquidation --------------------------------------------------------------------

struct LiquidationBatch {
    const LiquidationRgIn* in;
    const LiquidationRgOut* out;
    const BaremesRg* baremes;
    const ReformeRg* reforme;
};

const catala_option* contexte_annees(const std::optional<std::chrono::years>& y) {
    return y ? detail::some_contexte(detail::to_catala_int(y->count())) : CATALA_NONE;
}

// Appelée sous catala_do : aucun objet non trivialement destructible.
std::optional<LegislationError> liquidation_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const LiquidationBatch*>(context);
    const CarriereRg& c = b.in->carriere;
    const std::size_t first = c.offsets[i];
    const std::size_t last = c.offsets[i + 1];

    // Barèmes vérifiés avant toute allocation Catala.
    const TableCoefficientsRg* table = b.baremes->table(b.in->date_effet[i]);
    if (table == nullptr) {
        return LegislationError::MissingBareme;
    }
    for (std::size_t k = first; k < last; ++k) {
        if (!coefficient(*table, c.annee[k])) {
            return LegislationError::MissingBareme;
        }
    }

    // Carrière : liste Catala de structures LigneCarriere, dans le tas Catala.
    auto* carriere = static_cast<catala_array*>(catala_malloc(sizeof(catala_array)));
    carriere->size = last - first;
    auto** elements = static_cast<const void**>(catala_malloc((last - first) * sizeof(void*)));
    for (std::size_t k = first; k < last; ++k) {
        auto* ligne = static_cast<RgLiquidation__LigneCarriere*>(catala_malloc(sizeof(RgLiquidation__LigneCarriere)));
        ligne->RgLiquidation__annee = detail::to_catala_int(static_cast<int>(c.annee[k]));
        ligne->RgLiquidation__salaire_porte_au_compte = to_catala(c.salaire_porte_au_compte[k]);
        ligne->RgLiquidation__coefficient_revalorisation = to_catala(*coefficient(*table, c.annee[k]));
        ligne->RgLiquidation__trimestres_cotises = to_catala(c.trimestres_cotises[k]);
        ligne->RgLiquidation__trimestres_assimiles = to_catala(c.trimestres_assimiles[k]);
        elements[k - first] = ligne;
    }
    carriere->elements = elements;

    const ReformeRg& r = *b.reforme;
    RgLiquidation__LiquidationRg_in in{};
    in.RgLiquidation__date_naissance_in = to_catala(b.in->date_naissance[i]);
    in.RgLiquidation__date_effet_in = to_catala(b.in->date_effet[i]);
    in.RgLiquidation__carriere_in = carriere;
    in.RgLiquidation__decalage_age_ouverture_droits_in = contexte(r.decalage_age_ouverture_droits);
    in.RgLiquidation__decalage_duree_requise_in = contexte(r.decalage_duree_requise);
    in.RgLiquidation__age_annulation_decote_in = contexte(r.age_annulation_decote);
    in.RgLiquidation__taux_plein_in = contexte(r.taux_plein);
    in.RgLiquidation__coefficient_minoration_par_trimestre_in = contexte(r.coefficient_minoration_par_trimestre);
    in.RgLiquidation__taux_surcote_par_trimestre_in = contexte(r.taux_surcote_par_trimestre);
    in.RgLiquidation__nombre_annees_sam_in = contexte_annees(r.nombre_annees_sam);

    const RgLiquidation__LiquidationRg* res = RgLiquidation__liquidation_rg(&in);

    const auto duree_requise = detail::to_trimestres(res->RgLiquidation__duree_requise);
    const auto duree_assurance = detail::to_trimestres(res->RgLiquidation__duree_assurance);
    const auto sam = detail::to_cents(res->RgLiquidation__sam);
    const auto decote = detail::to_trimestres(res->RgLiquidation__trimestres_decote);
    const auto surcote = detail::to_trimestres(res->RgLiquidation__trimestres_surcote);
    const auto pension = detail::to_cents(res->RgLiquidation__pension_mensuelle);
    if (!duree_requise || !duree_assurance || !sam || !decote || !surcote || !pension) {
        return LegislationError::Overflow;
    }
    const auto taux = detail::to_taux(res->RgLiquidation__taux);
    if (!taux) {
        return LegislationError::NonRepresentable;
    }

    const LiquidationRgOut& o = *b.out;
    o.statut[i] = *res->RgLiquidation__droit_ouvert != 0 ? StatutLiquidation::Liquidee
                                                          : StatutLiquidation::DroitNonOuvert;
    o.date_ouverture_droits[i] = detail::to_date(res->RgLiquidation__date_ouverture_droits);
    o.duree_requise[i] = *duree_requise;
    o.duree_assurance[i] = *duree_assurance;
    o.sam[i] = *sam;
    o.trimestres_decote[i] = *decote;
    o.trimestres_surcote[i] = *surcote;
    o.taux[i] = *taux;
    o.pension_mensuelle[i] = *pension;
    return std::nullopt;
}

/// Carrière CSR bien formée pour n personnes.
bool carriere_valide(const CarriereRg& c, std::size_t n) {
    const std::size_t lignes = c.annee.size();
    if (c.offsets.size() != n + 1 || c.offsets.front() != 0 || c.offsets.back() != lignes ||
        c.salaire_porte_au_compte.size() != lignes || c.trimestres_cotises.size() != lignes ||
        c.trimestres_assimiles.size() != lignes) {
        return false;
    }
    for (std::size_t i = 0; i < n; ++i) {
        if (c.offsets[i] > c.offsets[i + 1]) {
            return false;
        }
    }
    return true;
}

}  // namespace

BatchResult CatalaBackend::acquisition_rg(Year annee, const AcquisitionRgIn& in,
                                          const AcquisitionRgOut& out) const {
    const std::size_t n = in.person.size();
    if (in.salaire_annuel.size() != n || in.jours_chomage_indemnise.size() != n ||
        out.salaire_porte_au_compte.size() != n || out.trimestres_cotises.size() != n ||
        out.trimestres_assimiles.size() != n) {
        return whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const ValeursAnnuellesRg* valeurs = baremes_.valeurs(annee);
    if (valeurs == nullptr) {
        return whole_batch_failure(LegislationError::MissingBareme, in.person);
    }
    const AcquisitionBatch batch{&in, &out, valeurs, &reforme_};
    return detail::to_batch_result(detail::run_rows(n, &acquisition_row, &batch), in.person);
}

BatchResult CatalaBackend::liquidation_rg(const LiquidationRgIn& in, const LiquidationRgOut& out) const {
    const std::size_t n = in.person.size();
    if (in.date_naissance.size() != n || in.date_effet.size() != n || !carriere_valide(in.carriere, n) ||
        out.statut.size() != n || out.date_ouverture_droits.size() != n || out.duree_requise.size() != n ||
        out.duree_assurance.size() != n || out.sam.size() != n || out.trimestres_decote.size() != n ||
        out.trimestres_surcote.size() != n || out.taux.size() != n || out.pension_mensuelle.size() != n) {
        return whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const LiquidationBatch batch{&in, &out, &baremes_, &reforme_};
    return detail::to_batch_result(detail::run_rows(n, &liquidation_row, &batch), in.person);
}

}  // namespace microsim::legislation
