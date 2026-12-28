// Backend Catala, cumul d'un emploi et d'une retraite (legislation/commun/cumul.catala_fr ;
// J4 bis, tâche 6).

#include "microsim/legislation/catala_backend.hpp"

#include "batch_checks.hpp"
#include "catala_glue.hpp"

extern "C" {
#include <Cumul.h>
}

#include <array>
#include <chrono>
#include <cstddef>
#include <optional>

namespace microsim::legislation {

namespace {

using detail::contexte;
using detail::to_catala;

/// Barèmes de l'année, communs à toutes les lignes du lot.
struct CumulBatch {
    const CumulIn* in;
    const CumulOut* out;
    const ReformeRg* reforme;
    const ReformeCumul* reforme_cumul;
    const ParametresCumul* parametres;
    std::optional<Cents> seuil;
    Cents smic_horaire;
    Cents minimum_garanti;
    std::array<Date, 12> mois;
};

template <class T>
T* reserver(std::size_t n = 1) {
    return static_cast<T*>(catala_malloc(n * sizeof(T)));
}

catala_array* liste(std::size_t n, const void**& elements) {
    auto* a = reserver<catala_array>();
    elements = reserver<const void*>(n == 0 ? 1 : n);
    a->size = n;
    a->elements = elements;
    return a;
}

const Cumul__Pension* pension(const PensionsCumul& p, std::size_t i) {
    auto* etat = reserver<Cumul__EtatPension>();
    switch (p.etat[i]) {
        case EtatPension::SansDroit: etat->code = Cumul__EtatPension__SANSDROIT; break;
        case EtatPension::NonDemandee: etat->code = Cumul__EtatPension__NONDEMANDEE; break;
        case EtatPension::Prise:
            etat->code = Cumul__EtatPension__PRISE;
            etat->payload.Cumul__EtatPension__PRISE = to_catala(p.effet[i]);
            break;
    }
    auto* out = reserver<Cumul__Pension>();
    out->Cumul__etat = etat;
    out->Cumul__montant_mensuel = to_catala(p.montant[i]);
    return out;
}

const catala_array* douze_mois(const CumulBatch& b, std::size_t i) {
    const void** elements = nullptr;
    const catala_array* out = liste(b.mois.size(), elements);
    for (std::size_t m = 0; m < b.mois.size(); ++m) {
        auto* e = reserver<Cumul__MoisCivil>();
        e->Cumul__premier_jour = to_catala(b.mois[m]);
        e->Cumul__revenu = to_catala(b.in->revenus[i][m]);
        elements[m] = e;
    }
    return out;
}

const catala_array* emplois(const EmploisCumul& e, std::size_t i) {
    const std::size_t debut = e.offsets[i];
    const std::size_t n = e.offsets[i + 1] - debut;
    const void** elements = nullptr;
    const catala_array* out = liste(n, elements);
    for (std::size_t k = 0; k < n; ++k) {
        auto* x = reserver<Cumul__Emploi>();
        x->Cumul__debut = to_catala(e.debut[debut + k]);
        const std::optional<Date>& fin = e.fin[debut + k];
        x->Cumul__fin = fin ? catala_some(to_catala(*fin)) : CATALA_NONE;
        elements[k] = x;
    }
    return out;
}

/// Recopie quatre montants ; faux si l'un ne tient pas dans Cents.
bool montants(const Cumul__ParRegime& r, const ParPension<std::span<Cents>>& out, std::size_t i) {
    const auto copier = [&](PensionPropre p, CATALA_MONEY v) {
        const std::optional<Cents> c = detail::to_cents(v);
        out[p][i] = c.value_or(Cents{0});
        return c.has_value();
    };
    return copier(PensionPropre::Publique, r.Cumul__publique) &&
           copier(PensionPropre::RegimeGeneral, r.Cumul__regime_general) &&
           copier(PensionPropre::AgircArrco, r.Cumul__agirc_arrco) && copier(PensionPropre::Rafp, r.Cumul__rafp);
}

// Appelée sous catala_do : aucun objet non trivialement destructible.
std::optional<LegislationError> cumul_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const CumulBatch*>(context);
    const CumulIn& in = *b.in;
    const ParametresCumul& p = *b.parametres;
    Cumul__Cumul_in x{};
    x.Cumul__date_naissance_in = to_catala(in.date_naissance[i]);
    x.Cumul__date_deces_in = in.date_deces[i] ? catala_some(to_catala(*in.date_deces[i])) : CATALA_NONE;
    x.Cumul__douze_mois_in = douze_mois(b, i);
    x.Cumul__emplois_in = emplois(in.emplois, i);
    x.Cumul__publique_in = pension(in.pensions[PensionPropre::Publique], i);
    x.Cumul__regime_general_in = pension(in.pensions[PensionPropre::RegimeGeneral], i);
    x.Cumul__agirc_arrco_in = pension(in.pensions[PensionPropre::AgircArrco], i);
    x.Cumul__rafp_in = pension(in.pensions[PensionPropre::Rafp], i);
    x.Cumul__trimestres_manquants_in = to_catala(in.trimestres_manquants[i]);
    x.Cumul__dernier_salaire_in = to_catala(in.dernier_salaire[i]);
    x.Cumul__coefficient_dernier_salaire_in = to_catala(in.coefficient_dernier_salaire[i]);
    x.Cumul__effet_retraite_progressive_in =
        in.effet_retraite_progressive[i] ? catala_some(to_catala(*in.effet_retraite_progressive[i])) : CATALA_NONE;
    x.Cumul__nouvelles_regles_debut_in = to_catala(p.nouvelles_regles_debut);
    x.Cumul__seuil_annuel_in = b.seuil ? catala_some(to_catala(*b.seuil)) : CATALA_NONE;
    x.Cumul__part_avant_age_legal_en_vigueur_in = to_catala(p.part_avant_age_legal);
    x.Cumul__part_apres_age_legal_en_vigueur_in = to_catala(p.part_apres_age_legal);
    x.Cumul__plafond_smic_in = to_catala(p.plafond_smic);
    x.Cumul__plafond_smic_heures_in = to_catala(p.plafond_smic_heures);
    x.Cumul__part_revenu_csg_in = to_catala(p.part_revenu_csg);
    x.Cumul__smic_horaire_1er_janvier_in = to_catala(b.smic_horaire);
    x.Cumul__minimum_garanti_annuel_in = to_catala(b.minimum_garanti);
    x.Cumul__date_application_in = contexte(b.reforme_cumul->date_application);
    x.Cumul__coefficient_seuil_in = contexte(b.reforme_cumul->coefficient_seuil);
    x.Cumul__part_avant_age_legal_in = contexte(b.reforme_cumul->part_avant_age_legal);
    x.Cumul__part_apres_age_legal_in = contexte(b.reforme_cumul->part_apres_age_legal);
    x.Cumul__decalage_age_ouverture_droits_in = contexte(b.reforme->decalage_age_ouverture_droits);
    x.Cumul__decalage_aod_nes_a_partir_du_in = contexte(b.reforme->decalage_aod_nes_a_partir_du);
    x.Cumul__decalage_aod_effet_a_partir_du_in = contexte(b.reforme->decalage_aod_effet_a_partir_du);
    x.Cumul__age_annulation_decote_in = contexte(b.reforme->age_annulation_decote);

    const Cumul__Cumul* r = Cumul__cumul(&x);
    b.out->regle[i] =
        r->Cumul__regles->code == Cumul__Regles__NOUVELLES ? RegleCumul::Nouvelles : RegleCumul::Anciennes;
    b.out->date_cumul_integral[i] = detail::to_optional_date(r->Cumul__date_cumul_integral);
    MoisCivils suspendus;
    for (std::size_t m = 0; m < r->Cumul__mois_suspendus->size; ++m) {
        if (*static_cast<const int*>(r->Cumul__mois_suspendus->elements[m]) != 0) {
            suspendus.ajouter(std::chrono::month{static_cast<unsigned>(m) + 1U});
        }
    }
    b.out->mois_suspendus[i] = suspendus;
    if (!montants(*r->Cumul__reductions, b.out->reductions, i) ||
        !montants(*r->Cumul__suspensions, b.out->suspensions, i)) {
        return LegislationError::Overflow;
    }
    return std::nullopt;
}

}  // namespace

BatchResult CatalaBackend::cumul(Year annee, const CumulIn& in, const CumulOut& out) const {
    const std::size_t n = in.person.size();
    if (!detail::cumul_valide(in, out)) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const Date jan1 = std::chrono::sys_days{annee / std::chrono::January / std::chrono::day{1}};
    const ValeursAnnuellesRg* valeurs = baremes_.valeurs(annee);
    const std::optional<Cents> minimum_garanti = montant_en_vigueur(baremes_.minimum_garanti, jan1);
    if (!baremes_.cumul || valeurs == nullptr || !minimum_garanti) {
        return detail::whole_batch_failure(LegislationError::MissingBareme, in.person);
    }
    CumulBatch batch{&in,
                     &out,
                     &reforme_,
                     &reforme_cumul_,
                     &*baremes_.cumul,
                     montant_en_vigueur(baremes_.cumul_seuil, jan1),
                     valeurs->smic_horaire_1er_janvier,
                     *minimum_garanti,
                     {}};
    for (std::size_t m = 0; m < batch.mois.size(); ++m) {
        batch.mois[m] = std::chrono::sys_days{annee / std::chrono::month{static_cast<unsigned>(m) + 1U} /
                                              std::chrono::day{1}};
    }
    return detail::to_batch_result(detail::run_rows(n, &cumul_row, &batch), in.person);
}

}  // namespace microsim::legislation
