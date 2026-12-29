// Backend Catala, liquidation de la pension publique
// (legislation/fonction_publique/fp_liquidation.catala_fr ; J4, tâche 6).

#include "microsim/legislation/catala_backend.hpp"

#include "baremes_liquidation_fp.hpp"
#include "batch_checks.hpp"
#include "catala_carriere_longue.hpp"
#include "catala_glue.hpp"
#include "catala_retraite_progressive.hpp"
#include "regles_carriere_longue.hpp"

extern "C" {
#include <Fp_liquidation.h>
}

#include <cstddef>
#include <optional>

namespace microsim::legislation {

namespace {

using detail::to_catala;
using detail::to_catala_int;

struct LiquidationFpBatch {
    const LiquidationFpIn* in;
    const LiquidationFpOut* out;
    const BaremesRg* baremes;
    const ReformeRg* reforme;
    const ReformeFp* reforme_fp;
};

// Fonctions appelées sous catala_do : aucun objet non trivialement destructible. Les valeurs
// Catala vivent dans son tas, libéré après la ligne.

const FpLiquidation__ParametresAgent* parametres(const ParametresFp& p) {
    auto* out = static_cast<FpLiquidation__ParametresAgent*>(catala_malloc(sizeof(FpLiquidation__ParametresAgent)));
    out->FpLiquidation__age_ouverture_droits = to_catala(p.age_ouverture);
    out->FpLiquidation__duree_requise = to_catala(p.duree_requise);
    out->FpLiquidation__age_annulation_decote = to_catala(p.age_annulation_decote);
    out->FpLiquidation__age_surcote = to_catala(p.age_surcote);
    out->FpLiquidation__coefficient_minoration = to_catala(p.minoration);
    return out;
}

const catala_array* carriere(const CarriereRg& c, std::size_t i) {
    const std::size_t first = c.offsets[i];
    const std::size_t n = c.offsets[i + 1] - first;
    auto** elements = static_cast<const void**>(catala_malloc(n * sizeof(void*)));
    for (std::size_t k = 0; k < n; ++k) {
        auto* a = static_cast<FpLiquidation__AnneeAssurance*>(catala_malloc(sizeof(FpLiquidation__AnneeAssurance)));
        a->FpLiquidation__annee = to_catala_int(static_cast<int>(c.annee[first + k]));
        a->FpLiquidation__trimestres_services = to_catala(c.trimestres_autres_regimes[first + k]);
        a->FpLiquidation__trimestres_cotises_autres_regimes = to_catala(c.trimestres_cotises[first + k]);
        a->FpLiquidation__trimestres_assimiles_autres_regimes = to_catala(c.trimestres_assimiles[first + k]);
        elements[k] = a;
    }
    auto* out = static_cast<catala_array*>(catala_malloc(sizeof(catala_array)));
    out->size = n;
    out->elements = elements;
    return out;
}

const catala_array* tableau(std::size_t n) {
    auto* out = static_cast<catala_array*>(catala_malloc(sizeof(catala_array)));
    out->size = n;
    out->elements = static_cast<const void**>(catala_malloc(n * sizeof(void*)));
    return out;
}

/// Années de services de la ligne i, à la date `effet` ; nul si un coefficient manque.
const catala_array* traitements(const TraitementsFp& t, std::size_t i, const BaremesRg& baremes, Date effet) {
    const std::size_t first = t.offsets[i];
    const catala_array* out = tableau(t.offsets[i + 1] - first);
    const TableCoefficientsRg* table = baremes.table(effet);
    const Year annee_effet = std::chrono::year_month_day{effet}.year();
    for (std::size_t k = 0; k < out->size; ++k) {
        const Year annee = t.annee[first + k];
        const auto revalorisation = detail::revalorisation_d_une_annee(table, annee, annee_effet);
        if (!revalorisation) {
            return nullptr;
        }
        auto* a = static_cast<FpLiquidation__AnneeTraitement*>(catala_malloc(sizeof(FpLiquidation__AnneeTraitement)));
        a->FpLiquidation__traitement = to_catala(t.traitement[first + k]);
        a->FpLiquidation__jours_services = to_catala(t.jours[first + k]);
        a->FpLiquidation__jours_de_l_annee = to_catala_int(static_cast<int>(detail::jours_de_l_annee(annee)));
        a->FpLiquidation__coefficient_revalorisation = to_catala(*revalorisation);
        out->elements[k] = a;
    }
    return out;
}

std::optional<LegislationError> liquidation_fp_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const LiquidationFpBatch*>(context);
    const auto baremes = detail::baremes_liquidation_fp(*b.baremes, *b.in, i);
    if (!baremes || detail::bareme_carriere_longue_absent(*b.baremes, b.in->carriere_longue, i) ||
        detail::bareme_progressive_absent(*b.baremes, b.in->provisoire, i)) {
        return LegislationError::MissingBareme;
    }
    FpLiquidation__LiquidationFp_in in{};
    in.FpLiquidation__date_naissance_in = to_catala(b.in->date_naissance[i]);
    in.FpLiquidation__date_effet_in = to_catala(b.in->date_effet[i]);
    const std::optional<Date>& deces = b.in->date_deces[i];
    in.FpLiquidation__date_deces_in = deces ? catala_some(to_catala(*deces)) : CATALA_NONE;
    in.FpLiquidation__parametres_sedentaire_in = parametres(baremes->sedentaire);
    in.FpLiquidation__parametres_actif_in = parametres(baremes->actif);
    in.FpLiquidation__jours_services_in = to_catala(b.in->jours_services[i]);
    in.FpLiquidation__jours_services_actifs_in = to_catala(b.in->jours_services_actifs[i]);
    const std::optional<Date> quinze_ans = detail::valeur_facultative(b.in->quinze_ans_actifs, i);
    in.FpLiquidation__date_quinze_ans_services_actifs_in =
        quinze_ans ? catala_some(to_catala(*quinze_ans)) : CATALA_NONE;
    in.FpLiquidation__carriere_in = carriere(b.in->carriere, i);
    in.FpLiquidation__trimestres_bonification_in = to_catala(b.in->trimestres_bonification[i]);
    in.FpLiquidation__trimestres_majoration_in = to_catala(b.in->trimestres_majoration[i]);
    in.FpLiquidation__trimestres_enfants_autres_regimes_in = to_catala(b.in->trimestres_enfants_rg[i]);
    in.FpLiquidation__nombre_enfants_eleves_in = to_catala(b.in->nombre_enfants_eleves[i]);
    in.FpLiquidation__traitement_derniere_annee_in = to_catala(b.in->traitement_derniere_annee[i]);
    in.FpLiquidation__jours_services_derniere_annee_in = to_catala(b.in->jours_derniere_annee[i]);
    in.FpLiquidation__jours_de_la_derniere_annee_in = to_catala_int(baremes->jours_de_la_derniere_annee);
    in.FpLiquidation__coefficient_revalorisation_in = to_catala(baremes->revalorisation);
    in.FpLiquidation__minimum_garanti_quarante_ans_in = to_catala(baremes->minimum_garanti);
    in.FpLiquidation__dossier_carriere_longue_in = detail::dossier_carriere_longue(
        *b.baremes, b.in->carriere_longue, i, b.in->date_naissance[i], b.in->date_effet[i],
        b.in->date_naissance[i] >= detail::kPremiereGenerationFp);
    in.FpLiquidation__liquidation_provisoire_in = detail::dossier_progressif(*b.baremes, b.in->provisoire, i);
    // Traitement de référence (ReformeFp). La règle ne lit les années de services que si la
    // réforme s'applique : elles ne sont converties qu'alors, et un coefficient absent ne fait
    // pas échouer le droit en vigueur.
    const Date effet = b.in->date_effet[i];
    const ReformeFp& fp = *b.reforme_fp;
    const catala_array* annees =
        fp.traitement_moyen(effet) ? traitements(b.in->traitements, i, *b.baremes, effet) : tableau(0);
    if (annees == nullptr) {
        return LegislationError::MissingBareme;
    }
    in.FpLiquidation__traitements_in = annees;
    in.FpLiquidation__nombre_annees_traitement_reference_in = detail::contexte_annees(fp.annees_traitement_reference);
    in.FpLiquidation__traitement_moyen_effet_a_partir_du_in = detail::contexte(fp.effet_a_partir_du);
    // L'âge légal et la durée requise sont communs au régime général (ReformeRg). Aucun levier
    // ne vise les autres variables `contexte`.
    const ReformeRg& r = *b.reforme;
    in.FpLiquidation__decalage_age_ouverture_droits_in = detail::contexte(r.decalage_age_ouverture_droits);
    in.FpLiquidation__decalage_aod_nes_a_partir_du_in = detail::contexte(r.decalage_aod_nes_a_partir_du);
    in.FpLiquidation__decalage_aod_effet_a_partir_du_in = detail::contexte(r.decalage_aod_effet_a_partir_du);
    in.FpLiquidation__decalage_duree_requise_in = detail::contexte(r.decalage_duree_requise);
    in.FpLiquidation__decalage_duree_effet_a_partir_du_in = detail::contexte(r.decalage_duree_effet_a_partir_du);
    in.FpLiquidation__jours_services_actifs_minimum_in = CATALA_NONE;
    in.FpLiquidation__pourcentage_maximum_in = CATALA_NONE;
    in.FpLiquidation__pourcentage_maximum_avec_bonifications_in = CATALA_NONE;
    in.FpLiquidation__coefficient_minoration_par_trimestre_in = CATALA_NONE;
    in.FpLiquidation__trimestres_minoration_maximum_in = CATALA_NONE;
    in.FpLiquidation__coefficient_majoration_par_trimestre_in = CATALA_NONE;
    in.FpLiquidation__age_ouverture_surcote_parentale_in = CATALA_NONE;
    in.FpLiquidation__anticipation_surcote_parentale_in = CATALA_NONE;
    in.FpLiquidation__trimestres_max_par_annee_in = CATALA_NONE;
    in.FpLiquidation__nombre_enfants_majoration_pension_in = CATALA_NONE;
    in.FpLiquidation__taux_majoration_enfants_in = CATALA_NONE;
    in.FpLiquidation__taux_majoration_enfant_suivant_in = CATALA_NONE;
    in.FpLiquidation__annees_minimum_garanti_premier_palier_in = CATALA_NONE;
    in.FpLiquidation__annees_minimum_garanti_second_palier_in = CATALA_NONE;
    in.FpLiquidation__annees_minimum_garanti_entier_in = CATALA_NONE;
    in.FpLiquidation__taux_minimum_garanti_premier_palier_in = CATALA_NONE;
    in.FpLiquidation__taux_minimum_garanti_par_annee_premier_palier_in = CATALA_NONE;
    in.FpLiquidation__taux_minimum_garanti_par_annee_second_palier_in = CATALA_NONE;

    const FpLiquidation__LiquidationFp& res = *FpLiquidation__liquidation_fp(&in);
    const auto duree_requise = detail::to_trimestres(res.FpLiquidation__duree_requise);
    const auto liquidables = detail::to_trimestres(res.FpLiquidation__trimestres_liquidables);
    const auto duree_assurance = detail::to_trimestres(res.FpLiquidation__duree_assurance);
    const auto decote = detail::to_trimestres(res.FpLiquidation__trimestres_decote);
    const auto surcote = detail::to_trimestres(res.FpLiquidation__trimestres_surcote);
    const auto pension = detail::to_cents(res.FpLiquidation__pension_mensuelle);
    const auto base = detail::to_cents(res.FpLiquidation__pension_base);
    const auto montant_surcote = detail::to_cents(res.FpLiquidation__montant_surcote);
    const auto sans_decote = detail::to_cents(res.FpLiquidation__pension_base_sans_decote);
    const auto complement = detail::to_cents(res.FpLiquidation__complement_minimum_garanti);
    const auto traitement = detail::to_cents(res.FpLiquidation__traitement_mensuel);
    if (!duree_requise || !liquidables || !duree_assurance || !decote || !surcote || !pension || !base ||
        !montant_surcote || !sans_decote || !complement || !traitement) {
        return LegislationError::Overflow;
    }
    const LiquidationFpOut& o = *b.out;
    o.statut[i] =
        *res.FpLiquidation__droit_ouvert != 0 ? StatutLiquidation::Liquidee : StatutLiquidation::DroitNonOuvert;
    o.date_ouverture_droits[i] = detail::to_date(res.FpLiquidation__date_ouverture_droits);
    o.duree_requise[i] = *duree_requise;
    o.trimestres_liquidables[i] = *liquidables;
    o.duree_assurance[i] = *duree_assurance;
    o.trimestres_decote[i] = *decote;
    o.trimestres_surcote[i] = *surcote;
    o.pension_mensuelle[i] = *pension;
    o.pension_base[i] = *base;
    o.montant_surcote[i] = *montant_surcote;
    o.pension_base_sans_decote[i] = *sans_decote;
    o.complement_minimum_garanti[i] = *complement;
    o.traitement_mensuel[i] = *traitement;
    return std::nullopt;
}

}  // namespace

BatchResult CatalaBackend::liquidation_fp(const LiquidationFpIn& in, const LiquidationFpOut& out) const {
    if (!detail::liquidation_fp_valide(in, out)) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const LiquidationFpBatch batch{&in, &out, &baremes_, &reforme_, &reforme_fp_};
    return detail::to_batch_result(detail::run_rows(in.person.size(), &liquidation_fp_row, &batch), in.person);
}

}  // namespace microsim::legislation
