#include "microsim/legislation/catala_backend.hpp"

#include "batch_checks.hpp"
#include "catala_backend_rows.hpp"
#include "catala_carriere_longue.hpp"
#include "catala_glue.hpp"
#include "catala_retraite_progressive.hpp"
#include "regles_carriere_longue.hpp"

namespace microsim::legislation {
namespace detail {

// Les variables `contexte` sont reconstruites à chaque ligne : une valeur Catala
// ne survit pas à catala_free_all (detail::run_rows). Leur coût est mesuré par
// les bancs d'essai (docs/mesures-catala-J1.md).

// --- Acquisition --------------------------------------------------------------------

void acquisition_entree(const AcquisitionBatch& b, std::size_t i, RgAcquisition__AcquisitionAnnuelle_in& in) {
    in.RgAcquisition__salaire_annuel_in = to_catala(b.in->salaire_annuel[i]);
    in.RgAcquisition__jours_chomage_indemnise_in = to_catala(b.in->jours_chomage_indemnise[i]);
    const std::chrono::months avpf = b.in->mois_avpf.empty() ? std::chrono::months{0} : b.in->mois_avpf[i];
    in.RgAcquisition__mois_avpf_in = to_catala_int(avpf.count());
    in.RgAcquisition__assiette_avpf_mensuelle_in = to_catala(b.valeurs->assiette_avpf_mensuelle);
    in.RgAcquisition__smic_horaire_1er_janvier_in = to_catala(b.valeurs->smic_horaire_1er_janvier);
    in.RgAcquisition__plafond_annuel_in = to_catala(b.valeurs->plafond_annuel);
    in.RgAcquisition__heures_smic_par_trimestre_in = contexte(b.reforme->heures_smic_par_trimestre);
    in.RgAcquisition__salaire_validant_un_trimestre_in = contexte(b.valeurs->salaire_validant_un_trimestre);
    in.RgAcquisition__trimestres_invalidite_in =
        contexte(b.in->trimestres_invalidite.empty() ? std::nullopt : std::optional{b.in->trimestres_invalidite[i]});
    in.RgAcquisition__jours_chomage_par_trimestre_in = contexte(b.reforme->jours_chomage_par_trimestre);
    in.RgAcquisition__trimestres_max_par_annee_in = contexte(b.reforme->trimestres_max_par_annee);
    in.RgAcquisition__trimestres_avant_arret_in = contexte(std::optional{b.in->trimestres_avant_arret[i]});
}

std::optional<LegislationError> acquisition_sortie(const AcquisitionBatch& b, std::size_t i,
                                                   const RgAcquisition__AcquisitionAnnuelle& r) {
    const auto salaire = to_cents(r.RgAcquisition__salaire_porte_au_compte);
    const auto cotises = to_trimestres(r.RgAcquisition__trimestres_cotises);
    const auto assimiles = to_trimestres(r.RgAcquisition__trimestres_assimiles);
    const auto avpf = to_trimestres(r.RgAcquisition__trimestres_avpf);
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

std::optional<LegislationError> acquisition_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const AcquisitionBatch*>(context);
    if (!b.in->mois_avpf.empty() && b.in->mois_avpf[i] > std::chrono::months{0} &&
        b.valeurs->assiette_avpf_mensuelle <= Cents{0}) {
        return LegislationError::MissingBareme;
    }
    RgAcquisition__AcquisitionAnnuelle_in in{};
    acquisition_entree(b, i, in);
    return acquisition_sortie(b, i, *RgAcquisition__acquisition_annuelle(&in));
}

// --- Liquidation --------------------------------------------------------------------

std::optional<LegislationError> carriere_entree(const CarriereRg& c, std::size_t i, Date date_effet,
                                                const BaremesRg& baremes, const catala_array*& carriere_out) {
    const std::size_t first = c.offsets[i];
    const std::size_t last = c.offsets[i + 1];

    // Barèmes vérifiés avant toute allocation Catala. Les lignes de l'année de la
    // date d'effet (ou postérieures) sont exclues du SAM par Rg_liquidation
    // (R. 351-29, I, C, 2°) : leur coefficient est sans objet, on transmet 1.
    const Year annee_effet = std::chrono::year_month_day{date_effet}.year();
    const TableCoefficientsRg* table = baremes.table(date_effet);
    if (table == nullptr) {
        return LegislationError::MissingBareme;
    }
    for (std::size_t k = first; k < last; ++k) {
        if (c.annee[k] < annee_effet && !coefficient(*table, c.annee[k])) {
            return LegislationError::MissingBareme;
        }
    }

    // Carrière : liste Catala de structures LigneCarriere, dans le tas Catala.
    auto* carriere = static_cast<catala_array*>(catala_malloc(sizeof(catala_array)));
    carriere->size = last - first;
    auto** elements = static_cast<const void**>(catala_malloc((last - first) * sizeof(void*)));
    for (std::size_t k = first; k < last; ++k) {
        auto* ligne = static_cast<RgLiquidation__LigneCarriere*>(catala_malloc(sizeof(RgLiquidation__LigneCarriere)));
        ligne->RgLiquidation__annee = to_catala_int(static_cast<int>(c.annee[k]));
        ligne->RgLiquidation__salaire_porte_au_compte = to_catala(c.salaire_porte_au_compte[k]);
        ligne->RgLiquidation__coefficient_revalorisation =
            to_catala(c.annee[k] < annee_effet ? *coefficient(*table, c.annee[k]) : Coefficient{1000});
        ligne->RgLiquidation__trimestres_cotises = to_catala(c.trimestres_cotises[k]);
        ligne->RgLiquidation__trimestres_assimiles = to_catala(c.trimestres_assimiles[k]);
        ligne->RgLiquidation__trimestres_avpf = to_catala(c.avpf(k));
        ligne->RgLiquidation__trimestres_autres_regimes = to_catala(c.trimestres_autres_regimes[k]);
        elements[k - first] = ligne;
    }
    carriere->elements = elements;
    carriere_out = carriere;
    return std::nullopt;
}

std::optional<LegislationError> liquidation_entree(const LiquidationBatch& b, std::size_t i,
                                                   RgLiquidation__LiquidationRg_in& in) {
    // Plafond de l'année d'effet, pour le maximum de la pension.
    const ValeursAnnuellesRg* valeurs =
        b.baremes->valeurs(std::chrono::year_month_day{b.in->date_effet[i]}.year());
    if (valeurs == nullptr || bareme_carriere_longue_absent(*b.baremes, b.in->carriere_longue, i) ||
        bareme_progressive_absent(*b.baremes, b.in->provisoire, i)) {
        return LegislationError::MissingBareme;
    }
    const catala_array* carriere = nullptr;
    if (const auto e = carriere_entree(b.in->carriere, i, b.in->date_effet[i], *b.baremes, carriere)) {
        return e;
    }

    const ReformeRg& r = *b.reforme;
    in.RgLiquidation__date_naissance_in = to_catala(b.in->date_naissance[i]);
    in.RgLiquidation__date_effet_in = to_catala(b.in->date_effet[i]);
    in.RgLiquidation__carriere_in = carriere;
    in.RgLiquidation__trimestres_enfants_in = to_catala(b.in->trimestres_enfants[i]);
    in.RgLiquidation__nombre_enfants_majoration_in = to_catala(b.in->nombre_enfants_majoration[i]);
    in.RgLiquidation__nombre_enfants_eus_in = to_catala(b.in->nombre_enfants_eus[i]);
    in.RgLiquidation__majorations_enfants_autres_regimes_in = to_catala(b.in->majorations_enfants_autres_regimes[i]);
    const std::optional<Date>& deces = b.in->date_deces[i];
    in.RgLiquidation__date_deces_in = deces ? catala_some(to_catala(*deces)) : CATALA_NONE;
    in.RgLiquidation__plafond_annuel_in = to_catala(valeurs->plafond_annuel);
    in.RgLiquidation__dossier_carriere_longue_in = dossier_carriere_longue(
        *b.baremes, b.in->carriere_longue, i, b.in->date_naissance[i], b.in->date_effet[i]);
    const std::optional<bool> inapte = valeur_facultative(b.in->inapte_ou_invalide, i);
    in.RgLiquidation__inapte_ou_invalide_in = inapte ? some_contexte(catala_new_bool(*inapte ? 1 : 0)) : CATALA_NONE;
    in.RgLiquidation__liquidation_provisoire_in = dossier_progressif(*b.baremes, b.in->provisoire, i);
    const std::optional<Cents> plancher = valeur_facultative(b.in->plancher, i);
    in.RgLiquidation__plancher_retraite_progressive_in = plancher ? catala_some(to_catala(*plancher)) : CATALA_NONE;
    in.RgLiquidation__decalage_age_ouverture_droits_in = contexte(r.decalage_age_ouverture_droits);
    in.RgLiquidation__decalage_aod_nes_a_partir_du_in = contexte(r.decalage_aod_nes_a_partir_du);
    in.RgLiquidation__decalage_aod_effet_a_partir_du_in = contexte(r.decalage_aod_effet_a_partir_du);
    in.RgLiquidation__decalage_duree_requise_in = contexte(r.decalage_duree_requise);
    in.RgLiquidation__decalage_duree_effet_a_partir_du_in = contexte(r.decalage_duree_effet_a_partir_du);
    in.RgLiquidation__age_annulation_decote_in = contexte(r.age_annulation_decote);
    in.RgLiquidation__taux_plein_in = contexte(r.taux_plein);
    in.RgLiquidation__coefficient_minoration_par_trimestre_in = contexte(r.coefficient_minoration_par_trimestre);
    in.RgLiquidation__taux_surcote_par_trimestre_in = contexte(r.taux_surcote_par_trimestre);
    in.RgLiquidation__age_ouverture_surcote_parentale_in = contexte(r.age_ouverture_surcote_parentale);
    in.RgLiquidation__anticipation_surcote_parentale_in = contexte(r.anticipation_surcote_parentale);
    in.RgLiquidation__taux_maximum_pension_in = contexte(r.taux_maximum_pension);
    in.RgLiquidation__nombre_enfants_majoration_pension_in = contexte(r.nombre_enfants_majoration_pension);
    in.RgLiquidation__taux_majoration_enfants_in = contexte(r.taux_majoration_enfants);
    in.RgLiquidation__nombre_annees_sam_in = contexte_annees(r.nombre_annees_sam);
    in.RgLiquidation__reduction_annees_sam_un_enfant_in = contexte_annees(r.reduction_annees_sam_un_enfant);
    in.RgLiquidation__reduction_annees_sam_plusieurs_enfants_in =
        contexte_annees(r.reduction_annees_sam_plusieurs_enfants);
    in.RgLiquidation__trimestres_max_par_annee_in = contexte(r.trimestres_max_par_annee);
    return std::nullopt;
}

std::optional<LegislationError> liquidation_sortie(const LiquidationBatch& b, std::size_t i,
                                                   const RgLiquidation__LiquidationRg& res) {
    const auto duree_requise = to_trimestres(res.RgLiquidation__duree_requise);
    const auto duree_proratisation = to_trimestres(res.RgLiquidation__duree_proratisation);
    const auto duree_assurance = to_trimestres(res.RgLiquidation__duree_assurance);
    const auto duree_tous_regimes = to_trimestres(res.RgLiquidation__duree_tous_regimes);
    const auto cotises_tous_regimes = to_trimestres(res.RgLiquidation__trimestres_cotises_tous_regimes);
    const auto sam = to_cents(res.RgLiquidation__sam);
    const auto decote = to_trimestres(res.RgLiquidation__trimestres_decote);
    const auto surcote = to_trimestres(res.RgLiquidation__trimestres_surcote);
    const auto pension = to_cents(res.RgLiquidation__pension_mensuelle);
    const auto base = to_cents(res.RgLiquidation__pension_base);
    const auto montant_surcote = to_cents(res.RgLiquidation__montant_surcote);
    const auto base_taux_plein = to_cents(res.RgLiquidation__pension_base_taux_plein);
    const auto sans_majoration = to_cents(res.RgLiquidation__pension_sans_majoration);
    if (!duree_requise || !duree_proratisation || !duree_assurance || !duree_tous_regimes || !cotises_tous_regimes || !sam || !decote || !surcote ||
        !pension || !base || !montant_surcote || !base_taux_plein || !sans_majoration) {
        return LegislationError::Overflow;
    }
    const auto taux = to_taux(res.RgLiquidation__taux);
    if (!taux) {
        return LegislationError::NonRepresentable;
    }

    const LiquidationRgOut& o = *b.out;
    o.statut[i] = *res.RgLiquidation__droit_ouvert != 0 ? StatutLiquidation::Liquidee
                                                         : StatutLiquidation::DroitNonOuvert;
    o.date_ouverture_droits[i] = to_date(res.RgLiquidation__date_ouverture_droits);
    o.duree_requise[i] = *duree_requise;
    o.duree_assurance[i] = *duree_assurance;
    o.duree_tous_regimes[i] = *duree_tous_regimes;
    o.trimestres_cotises_tous_regimes[i] = *cotises_tous_regimes;
    o.sam[i] = *sam;
    o.trimestres_decote[i] = *decote;
    o.trimestres_surcote[i] = *surcote;
    o.taux[i] = *taux;
    o.pension_mensuelle[i] = *pension;
    o.pension_base[i] = *base;
    o.montant_surcote[i] = *montant_surcote;
    o.pension_base_taux_plein[i] = *base_taux_plein;
    if (!o.pension_sans_majoration.empty()) {
        o.pension_sans_majoration[i] = *sans_majoration;
    }
    if (!o.duree_proratisation.empty()) {
        o.duree_proratisation[i] = *duree_proratisation;
    }
    return std::nullopt;
}

std::optional<LegislationError> liquidation_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const LiquidationBatch*>(context);
    RgLiquidation__LiquidationRg_in in{};
    if (const auto e = liquidation_entree(b, i, in)) {
        return e;
    }
    return liquidation_sortie(b, i, *RgLiquidation__liquidation_rg(&in));
}

}  // namespace detail

namespace {

using detail::contexte;
using detail::to_catala;
using detail::whole_batch_failure;

// --- Trimestres pour enfants ----------------------------------------------------------

struct EnfantsBatch {
    const EnfantsRgIn* in;
    const EnfantsRgOut* out;
    const ReformeRg* reforme;
};

// Appelée sous catala_do : aucun objet non trivialement destructible.
std::optional<LegislationError> enfants_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const EnfantsBatch*>(context);
    const QualiteParent q = b.in->qualite[i];
    const bool mere = q == QualiteParent::Mere || q == QualiteParent::MereCoupleMemeSexe;
    const bool meme_sexe = q == QualiteParent::MereCoupleMemeSexe || q == QualiteParent::AutreParentMemeSexe;
    const std::optional<Date>& deces = b.in->deces_autre_parent[i];
    RgEnfants__DroitsEnfants_in in{};
    in.RgEnfants__date_effet_in = to_catala(b.in->date_effet[i]);
    in.RgEnfants__date_naissance_enfant_in = to_catala(b.in->naissance_enfant[i]);
    in.RgEnfants__est_la_mere_in = catala_new_bool(mere ? 1 : 0);
    in.RgEnfants__parents_de_meme_sexe_in = catala_new_bool(meme_sexe ? 1 : 0);
    in.RgEnfants__a_eleve_l_enfant_in = catala_new_bool(b.in->upbringing[i] == Upbringing::Raised ? 1 : 0);
    in.RgEnfants__date_deces_autre_parent_in = deces ? catala_some(to_catala(*deces)) : CATALA_NONE;
    in.RgEnfants__trimestres_maternite_in = contexte(b.reforme->trimestres_maternite);
    in.RgEnfants__trimestres_education_in = contexte(b.reforme->trimestres_education);
    const RgEnfants__DroitsEnfants* res = RgEnfants__droits_enfants(&in);
    const auto trimestres = detail::to_trimestres(res->RgEnfants__trimestres);
    if (!trimestres) {
        return LegislationError::Overflow;
    }
    b.out->trimestres[i] = *trimestres;
    b.out->eus[i] = NombreEnfants{*res->RgEnfants__enfant_ne != 0 ? 1 : 0};
    return std::nullopt;
}

// --- Service ------------------------------------------------------------------------

struct ServiceBatch {
    Year annee;
    const ServiceRgIn* in;
    const ServiceRgOut* out;
    const RevalorisationAnnuelle* coefficient;
    const RevalorisationAnnuelle* coefficient_public;
    const ReformeRg* reforme;
};

// Appelée sous catala_do : aucun objet non trivialement destructible.
std::optional<LegislationError> service_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const ServiceBatch*>(context);
    RgService__RevalorisationRg_in in{};
    in.RgService__pension_mensuelle_in = to_catala(b.in->pension_mensuelle[i]);
    in.RgService__date_effet_pension_in = to_catala(b.in->date_effet[i]);
    in.RgService__date_revalorisation_in = to_catala(Date{b.annee / std::chrono::January / 1});
    const bool publique = !b.in->serie.empty() && b.in->serie[i] == SerieRevalorisation::FonctionPublique;
    in.RgService__coefficient_in = to_catala(
        (publique ? b.coefficient_public : b.coefficient)
            ->pour(b.in->date_effet[i], b.in->pension_totale.empty() ? Cents{0} : b.in->pension_totale[i]));
    in.RgService__sous_indexation_in = contexte(b.reforme->sous_indexation);
    const RgService__RevalorisationRg* r = RgService__revalorisation_rg(&in);
    const auto pension = detail::to_cents(r->RgService__pension_revalorisee);
    if (!pension) {
        return LegislationError::Overflow;
    }
    b.out->pension_mensuelle[i] = *pension;
    return std::nullopt;
}

}  // namespace

BatchResult CatalaBackend::acquisition_rg(Year annee, const AcquisitionRgIn& in,
                                          const AcquisitionRgOut& out) const {
    const std::size_t n = in.person.size();
    if (in.salaire_annuel.size() != n || in.jours_chomage_indemnise.size() != n ||
        in.trimestres_avant_arret.size() != n || out.salaire_porte_au_compte.size() != n || out.trimestres_cotises.size() != n ||
        out.trimestres_assimiles.size() != n || !detail::avpf_valide(in.mois_avpf, out.trimestres_avpf, n) ||
        !detail::facultative(in.trimestres_invalidite, n)) {
        return whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const ValeursAnnuellesRg* valeurs = baremes_.valeurs(annee);
    if (valeurs == nullptr || valeurs->smic_horaire_1er_janvier == Cents{0}) {
        return whole_batch_failure(LegislationError::MissingBareme, in.person);
    }
    const detail::AcquisitionBatch batch{&in, &out, valeurs, &reforme_};
    return detail::to_batch_result(
        detail::run_rows(n, &detail::acquisition_row, &batch, detail::kRowsPerFreeLight), in.person);
}

BatchResult CatalaBackend::enfants_rg(const EnfantsRgIn& in, const EnfantsRgOut& out) const {
    const std::size_t n = in.person.size();
    if (in.date_effet.size() != n || in.naissance_enfant.size() != n || in.qualite.size() != n ||
        in.upbringing.size() != n || in.deces_autre_parent.size() != n || out.trimestres.size() != n ||
        out.eus.size() != n) {
        return whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const EnfantsBatch batch{&in, &out, &reforme_};
    return detail::to_batch_result(detail::run_rows(n, &enfants_row, &batch, detail::kRowsPerFreeLight),
                                   in.person);
}

BatchResult CatalaBackend::liquidation_rg(const LiquidationRgIn& in, const LiquidationRgOut& out) const {
    const std::size_t n = in.person.size();
    if (!detail::liquidation_valide(in, out)) {
        return whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const detail::LiquidationBatch batch{&in, &out, &baremes_, &reforme_};
    return detail::to_batch_result(detail::run_rows(n, &detail::liquidation_row, &batch), in.person);
}

BatchResult CatalaBackend::service_rg(Year annee, const ServiceRgIn& in, const ServiceRgOut& out) const {
    const std::size_t n = in.person.size();
    if (in.pension_mensuelle.size() != n || in.date_effet.size() != n || out.pension_mensuelle.size() != n ||
        (!in.pension_totale.empty() && in.pension_totale.size() != n) || (!in.serie.empty() && in.serie.size() != n)) {
        return whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const std::optional<RevalorisationAnnuelle> coefficient = baremes_.revalorisation(annee);
    const std::optional<RevalorisationAnnuelle> coefficient_public =
        in.serie.empty() ? coefficient : baremes_.revalorisation(annee, SerieRevalorisation::FonctionPublique);
    if (!coefficient || !coefficient_public) {
        return whole_batch_failure(LegislationError::MissingBareme, in.person);
    }
    const ServiceBatch batch{annee, &in, &out, &*coefficient, &*coefficient_public, &reforme_};
    return detail::to_batch_result(detail::run_rows(n, &service_row, &batch, detail::kRowsPerFreeLight),
                                   in.person);
}

std::string_view catala_version() noexcept {
    return MICROSIM_CATALA_VERSION;
}

std::string_view gmp_library_version() noexcept {
    return ::gmp_version;  // macro de gmp.h : __gmp_version
}

}  // namespace microsim::legislation
