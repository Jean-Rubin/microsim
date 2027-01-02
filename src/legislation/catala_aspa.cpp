// Backend Catala, allocation de solidarité aux personnes âgées
// (legislation/commun/aspa.catala_fr ; J3, tâche 9).

#include "microsim/calendar.hpp"
#include "microsim/legislation/catala_backend.hpp"

#include "batch_checks.hpp"
#include "catala_glue.hpp"

extern "C" {
#include <Aspa.h>
}

#include <cstddef>
#include <optional>

namespace microsim::legislation {

namespace {

using detail::contexte;
using detail::to_catala;

struct AspaBatch {
    const AspaIn* in;
    const AspaOut* out;
    const BaremesRg* baremes;
    const ReformeAspa* reforme;
};

// Appelée sous catala_do : aucun objet non trivialement destructible.
std::optional<LegislationError> aspa_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const AspaBatch*>(context);
    const Date calcul = b.in->date_calcul[i];
    const std::optional<AspaDatee> montants = aspa_en_vigueur(b.baremes->aspa, calcul);
    const ValeursAnnuellesRg* valeurs = b.baremes->valeurs(year_of(calcul));
    if (!montants || valeurs == nullptr) {
        return LegislationError::MissingBareme;
    }
    Aspa__Allocation_in in{};
    in.Aspa__date_calcul_in = to_catala(calcul);
    in.Aspa__date_naissance_in = to_catala(b.in->date_naissance[i]);
    const auto option = [](const std::optional<Date>& d) { return d ? catala_some(to_catala(*d)) : CATALA_NONE; };
    in.Aspa__date_naissance_partenaire_in = option(b.in->date_naissance_partenaire[i]);
    in.Aspa__effet_carriere_longue_in = option(b.in->effet_carriere_longue[i]);
    in.Aspa__effet_carriere_longue_partenaire_in = option(b.in->effet_carriere_longue_partenaire[i]);
    const auto demande = [](std::uint8_t d) { return detail::some_contexte(catala_new_bool(d)); };
    // Colonne absente, valeur par défaut ; sinon une option, même vide.
    const auto contexte_facultatif = [&](std::span<const std::optional<Date>> c, std::size_t k) {
        return c.empty() ? CATALA_NONE : detail::some_contexte(option(c[k]));
    };
    in.Aspa__effet_inaptitude_in = contexte_facultatif(b.in->effet_inaptitude, i);
    in.Aspa__effet_inaptitude_partenaire_in = contexte_facultatif(b.in->effet_inaptitude_partenaire, i);
    in.Aspa__demande_in = demande(b.in->demande[i]);
    in.Aspa__demande_partenaire_in = demande(b.in->demande_partenaire[i]);
    in.Aspa__pensions_mensuelles_in = to_catala(b.in->pensions[i]);
    in.Aspa__revenus_activite_in = to_catala(b.in->revenus_activite[i]);
    in.Aspa__autres_ressources_in = to_catala(b.in->autres_ressources[i]);
    in.Aspa__montant_seul_in = to_catala(montants->seul);
    in.Aspa__montant_couple_in = to_catala(montants->couple);
    in.Aspa__smic_horaire_1er_janvier_in = to_catala(valeurs->smic_horaire_1er_janvier);
    const ReformeAspa& r = *b.reforme;
    in.Aspa__coefficient_montant_seul_in = contexte(r.coefficient_montant_seul);
    in.Aspa__coefficient_montant_couple_in = contexte(r.coefficient_montant_couple);
    in.Aspa__age_aspa_in = contexte(r.age);
    in.Aspa__age_carriere_longue_in = contexte(r.age_carriere_longue);
    in.Aspa__reforme_effet_a_partir_du_in = contexte(r.effet_a_partir_du);
    in.Aspa__abattement_seul_in = CATALA_NONE;
    in.Aspa__abattement_couple_in = CATALA_NONE;
    const Aspa__Allocation* res = Aspa__allocation(&in);
    const auto allocation = detail::to_cents(res->Aspa__allocation);
    const auto allocation_partenaire = detail::to_cents(res->Aspa__allocation_partenaire);
    if (!allocation || !allocation_partenaire) {
        return LegislationError::Overflow;
    }
    b.out->allocation[i] = *allocation;
    b.out->allocation_partenaire[i] = *allocation_partenaire;
    return std::nullopt;
}

}  // namespace

BatchResult CatalaBackend::aspa(const AspaIn& in, const AspaOut& out) const {
    const std::size_t n = in.person.size();
    if (in.date_calcul.size() != n || in.date_naissance.size() != n || in.date_naissance_partenaire.size() != n ||
        in.effet_carriere_longue.size() != n || in.effet_carriere_longue_partenaire.size() != n ||
        in.pensions.size() != n || in.revenus_activite.size() != n || in.autres_ressources.size() != n ||
        in.demande.size() != n || in.demande_partenaire.size() != n ||
        !detail::facultative(in.effet_inaptitude, n) || !detail::facultative(in.effet_inaptitude_partenaire, n) ||
        out.allocation.size() != n || out.allocation_partenaire.size() != n) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const AspaBatch batch{&in, &out, &baremes_, &reforme_aspa_};
    return detail::to_batch_result(detail::run_rows(n, &aspa_row, &batch, detail::kRowsPerFreeLight), in.person);
}

}  // namespace microsim::legislation
