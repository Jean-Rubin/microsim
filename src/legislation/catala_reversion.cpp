// Réversion du régime général : lot de lignes (bénéficiaire, défunt) calculé par
// ReversionRg (legislation/regime_general/rg_reversion.catala_fr).

#include "microsim/legislation/catala_backend.hpp"

#include "batch_checks.hpp"
#include "catala_backend_rows.hpp"
#include "catala_glue.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <optional>
#include <span>

namespace microsim::legislation {
namespace {

using detail::contexte;
using detail::to_catala;

struct ReversionBatch {
    const ReversionRgIn* in;
    const ReversionRgOut* out;
    const BaremesRg* baremes;
    const ReformeRg* reforme;
};

CATALA_BOOL booleen(bool b) { return catala_new_bool(b ? 1 : 0); }

const RgReversion__Ressources* ressources(const RessourcesRg& r, std::size_t i) {
    auto* out = static_cast<RgReversion__Ressources*>(catala_malloc(sizeof(RgReversion__Ressources)));
    out->RgReversion__activite_abattable = to_catala(r.activite_abattable[i]);
    out->RgReversion__autres = to_catala(r.autres[i]);
    return out;
}

const catala_array* mariages(const MariagesRg& m, std::size_t i) {
    const std::size_t first = m.offsets[i];
    const std::size_t last = m.offsets[i + 1];
    auto* liste = static_cast<catala_array*>(catala_malloc(sizeof(catala_array)));
    auto** elements = static_cast<const void**>(catala_malloc((last - first) * sizeof(void*)));
    for (std::size_t k = first; k < last; ++k) {
        auto* mariage = static_cast<RgReversion__Mariage*>(catala_malloc(sizeof(RgReversion__Mariage)));
        mariage->RgReversion__debut = to_catala(m.debut[k]);
        mariage->RgReversion__fin = to_catala(m.fin[k]);
        mariage->RgReversion__est_celui_du_beneficiaire = booleen(m.ayant_droit[k] == AyantDroit::Beneficiaire);
        elements[k - first] = mariage;
    }
    liste->size = last - first;
    liste->elements = elements;
    return liste;
}

StatutReversion statut(const RgReversion__ReversionRg& r) {
    if (*r.RgReversion__date_effet_recevable == 0) {
        return StatutReversion::EffetTropTot;
    }
    if (*r.RgReversion__ressources_admises == 0) {
        return StatutReversion::RessourcesTropElevees;
    }
    return *r.RgReversion__reduite != 0 ? StatutReversion::Reduite : StatutReversion::Entiere;
}

// Appelée sous catala_do : aucun objet non trivialement destructible.
std::optional<LegislationError> reversion_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const ReversionBatch*>(context);
    const ReversionRgIn& x = *b.in;

    // Barèmes vérifiés avant toute allocation Catala : SMIC et PASS de l'année de la
    // date de calcul, séries de la réversion en vigueur à cette date.
    const Date calcul = x.date_calcul[i];
    const ValeursAnnuellesRg* valeurs = b.baremes->valeurs(std::chrono::year_month_day{calcul}.year());
    const std::optional<Cents> minimum = montant_en_vigueur(b.baremes->reversion_minimum, calcul);
    const std::optional<Cents> plafond_majoration =
        montant_en_vigueur(b.baremes->reversion_plafond_majoration, calcul);
    if (valeurs == nullptr || !minimum || !plafond_majoration) {
        return LegislationError::MissingBareme;
    }
    if (x.mariages.offsets[i] == x.mariages.offsets[i + 1]) {
        return LegislationError::InvalidInput;  // le partage au prorata des mariages n'a pas de sens
    }

    RgReversion__ReversionRg_in in{};
    in.RgReversion__date_naissance_defunt_in = to_catala(x.naissance_defunt[i]);
    in.RgReversion__date_deces_in = to_catala(x.deces[i]);
    in.RgReversion__duree_assurance_defunt_in = to_catala(x.duree_assurance_defunt[i]);
    in.RgReversion__pension_base_in = to_catala(x.pension_base[i]);
    in.RgReversion__pension_base_taux_plein_in = to_catala(x.pension_base_taux_plein[i]);
    in.RgReversion__montant_surcote_in = to_catala(x.montant_surcote[i]);
    in.RgReversion__mariages_in = mariages(x.mariages, i);
    in.RgReversion__date_naissance_in = to_catala(x.naissance[i]);
    in.RgReversion__date_effet_in = to_catala(x.date_effet[i]);
    in.RgReversion__date_calcul_in = to_catala(calcul);
    in.RgReversion__en_menage_in = booleen(x.situation[i] == SituationFamiliale::EnMenage);
    in.RgReversion__ressources_trimestre_in = ressources(x.ressources_trimestre, i);
    in.RgReversion__ressources_annee_in = ressources(x.ressources_annee, i);
    in.RgReversion__autres_reversions_in = to_catala(x.autres_reversions[i]);
    in.RgReversion__droits_personnels_en_attente_in = booleen(x.droits_personnels[i] == DroitsPersonnels::EnAttente);
    const std::optional<Date>& derniere = x.derniere_pension_personnelle[i];
    in.RgReversion__date_derniere_pension_personnelle_in = derniere ? catala_some(to_catala(*derniere)) : CATALA_NONE;
    in.RgReversion__nombre_enfants_eus_in = to_catala(x.nombre_enfants_eus[i]);
    in.RgReversion__reversion_definitive_in = booleen(x.etat[i] != EtatReversion::Revisable);
    in.RgReversion__montant_reduit_definitif_in =
        x.etat[i] == EtatReversion::DefinitiveReduite ? catala_some(to_catala(x.montant_reduit[i])) : CATALA_NONE;
    in.RgReversion__pensions_trimestre_in = to_catala(x.pensions_trimestre[i]);
    in.RgReversion__reversions_majorables_trimestre_in = to_catala(x.reversions_majorables_trimestre[i]);
    in.RgReversion__smic_horaire_1er_janvier_in = to_catala(valeurs->smic_horaire_1er_janvier);
    in.RgReversion__plafond_annuel_in = to_catala(valeurs->plafond_annuel);
    in.RgReversion__minimum_annuel_in = to_catala(*minimum);
    in.RgReversion__plafond_trimestriel_majoration_in = to_catala(*plafond_majoration);

    const ReformeRg& r = *b.reforme;
    in.RgReversion__taux_reversion_in = contexte(r.taux_reversion);
    in.RgReversion__age_reversion_in = contexte(r.age_reversion);
    in.RgReversion__heures_smic_du_plafond_in = contexte(r.heures_smic_plafond_reversion);
    in.RgReversion__coefficient_menage_in = contexte(r.coefficient_menage_reversion);
    in.RgReversion__abattement_activite_in = contexte(r.abattement_activite_reversion);
    in.RgReversion__taux_majoration_reversion_in = contexte(r.taux_majoration_reversion);
    in.RgReversion__plafond_de_ressources_applique_in =
        r.plafond_ressources_reversion
            ? detail::some_contexte(booleen(*r.plafond_ressources_reversion == PlafondRessources::Applique))
            : CATALA_NONE;
    in.RgReversion__reforme_effet_a_partir_du_in = contexte(r.reversion_effet_a_partir_du);
    in.RgReversion__age_annulation_decote_defunt_in = contexte(r.age_annulation_decote);
    in.RgReversion__age_annulation_decote_beneficiaire_in = contexte(r.age_annulation_decote);
    in.RgReversion__decalage_age_ouverture_droits_in = contexte(r.decalage_age_ouverture_droits);
    in.RgReversion__decalage_aod_nes_a_partir_du_in = contexte(r.decalage_aod_nes_a_partir_du);
    in.RgReversion__decalage_aod_effet_a_partir_du_in = contexte(r.decalage_aod_effet_a_partir_du);
    in.RgReversion__taux_maximum_pension_in = contexte(r.taux_maximum_pension);
    in.RgReversion__nombre_enfants_majoration_pension_in = contexte(r.nombre_enfants_majoration_pension);
    in.RgReversion__taux_majoration_enfants_in = contexte(r.taux_majoration_enfants);

    const RgReversion__ReversionRg& res = *RgReversion__reversion_rg(&in);

    const auto plafond = detail::to_cents(res.RgReversion__plafond_ressources);
    const auto maximum = detail::to_cents(res.RgReversion__maximum_annuel);
    const auto avant = detail::to_cents(res.RgReversion__montant_avant_ressources);
    const auto apres = detail::to_cents(res.RgReversion__montant_apres_ressources);
    const auto montant = detail::to_cents(res.RgReversion__montant);
    const auto enfants = detail::to_cents(res.RgReversion__majoration_enfants);
    const auto majoration = detail::to_cents(res.RgReversion__majoration_reversion);
    const auto pension = detail::to_cents(res.RgReversion__pension_mensuelle);
    if (!plafond || !maximum || !avant || !apres || !montant || !enfants || !majoration || !pension) {
        return LegislationError::Overflow;
    }
    const ReversionRgOut& o = *b.out;
    o.statut[i] = statut(res);
    o.date_effet_au_plus_tot[i] = detail::to_date(res.RgReversion__date_effet_au_plus_tot);
    o.plafond_ressources[i] = *plafond;
    o.maximum_annuel[i] = *maximum;
    o.montant_avant_ressources[i] = *avant;
    o.montant_apres_ressources[i] = *apres;
    o.montant[i] = *montant;
    o.majoration_enfants[i] = *enfants;
    o.majoration_reversion[i] = *majoration;
    o.pension_mensuelle[i] = *pension;
    o.date_definitive[i] = detail::to_optional_date(res.RgReversion__date_definitive);
    return std::nullopt;
}

bool mariages_valides(const MariagesRg& m, std::size_t n) {
    const std::size_t lignes = m.debut.size();
    return m.fin.size() == lignes && m.ayant_droit.size() == lignes && m.offsets.size() == n + 1 &&
           m.offsets.front() == 0 && m.offsets.back() == lignes && std::ranges::is_sorted(m.offsets);
}

bool reversion_valide(const ReversionRgIn& in, const ReversionRgOut& out) {
    const std::size_t n = in.person.size();
    const auto entrees = {
        in.naissance_defunt.size(), in.deces.size(), in.duree_assurance_defunt.size(), in.pension_base.size(),
        in.pension_base_taux_plein.size(), in.montant_surcote.size(), in.naissance.size(), in.date_effet.size(),
        in.date_calcul.size(), in.situation.size(), in.ressources_trimestre.activite_abattable.size(),
        in.ressources_trimestre.autres.size(), in.ressources_annee.activite_abattable.size(),
        in.ressources_annee.autres.size(), in.autres_reversions.size(), in.droits_personnels.size(),
        in.derniere_pension_personnelle.size(), in.nombre_enfants_eus.size(), in.etat.size(),
        in.montant_reduit.size(), in.pensions_trimestre.size(), in.reversions_majorables_trimestre.size()};
    const auto sorties = {out.statut.size(), out.date_effet_au_plus_tot.size(), out.plafond_ressources.size(),
                          out.maximum_annuel.size(), out.montant_avant_ressources.size(),
                          out.montant_apres_ressources.size(), out.montant.size(), out.majoration_enfants.size(),
                          out.majoration_reversion.size(), out.pension_mensuelle.size(), out.date_definitive.size()};
    const auto longueur_n = [n](std::size_t taille) { return taille == n; };
    return std::ranges::all_of(entrees, longueur_n) && std::ranges::all_of(sorties, longueur_n) &&
           mariages_valides(in.mariages, n);
}

}  // namespace

BatchResult CatalaBackend::reversion_rg(const ReversionRgIn& in, const ReversionRgOut& out) const {
    if (!reversion_valide(in, out)) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const ReversionBatch batch{&in, &out, &baremes_, &reforme_};
    return detail::to_batch_result(
        detail::run_rows(in.person.size(), &reversion_row, &batch, detail::kRowsPerFreeLight), in.person);
}

}  // namespace microsim::legislation
