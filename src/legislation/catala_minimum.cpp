// Backend Catala, minimum contributif (legislation/regime_general/rg_minimum.catala_fr ;
// J3, tâche 7).

#include "microsim/legislation/catala_backend.hpp"

#include "batch_checks.hpp"
#include "catala_glue.hpp"

extern "C" {
#include <Rg_minimum.h>
}

#include <cstddef>
#include <optional>

namespace microsim::legislation {

namespace {

using detail::to_catala;

struct MinimumBatch {
    const MinimumRgIn* in;
    const MinimumRgOut* out;
    const BaremesRg* baremes;
    const ReformeRg* reforme;
};

// Appelée sous catala_do : aucun objet non trivialement destructible.
std::optional<LegislationError> minimum_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const MinimumBatch*>(context);
    const std::optional<MinimumContributifDate> montants = minimum_en_vigueur(b.baremes->minimum_contributif, b.in->date_effet[i]);
    const std::optional<Cents> plafond =
        montant_en_vigueur(b.baremes->minimum_contributif_plafond, b.in->date_effet[i]);
    // Aucun plafond avant 2012 : sa série commence là, et le texte Catala l'ignore jusque-là.
    constexpr Date kPremierPlafond = std::chrono::sys_days{std::chrono::year{2012} / 1 / 1};
    if (!montants || (!plafond && b.in->date_effet[i] >= kPremierPlafond)) {
        return LegislationError::MissingBareme;
    }
    RgMinimum__MinimumRg_in in{};
    in.RgMinimum__date_effet_in = to_catala(b.in->date_effet[i]);
    in.RgMinimum__pension_base_in = to_catala(b.in->pension_base[i]);
    in.RgMinimum__surcote_in = to_catala(b.in->surcote.empty() ? Cents{0} : b.in->surcote[i]);
    in.RgMinimum__pension_complementaire_in = to_catala(b.in->pension_complementaire[i]);
    in.RgMinimum__pension_publique_in = to_catala(b.in->pension_publique[i]);
    in.RgMinimum__pension_publique_base_in = to_catala(b.in->pension_publique_base[i]);
    in.RgMinimum__surcote_publique_in = to_catala(b.in->surcote_publique[i]);
    in.RgMinimum__complement_minimum_garanti_in = to_catala(b.in->complement_minimum_garanti[i]);
    in.RgMinimum__rente_additionnelle_in = to_catala(b.in->rente_additionnelle[i]);
    in.RgMinimum__trimestres_decote_in = to_catala(b.in->trimestres_decote[i]);
    in.RgMinimum__duree_assurance_in = to_catala(b.in->duree_assurance[i]);
    in.RgMinimum__duree_tous_regimes_in = to_catala(b.in->duree_tous_regimes[i]);
    in.RgMinimum__duree_proratisation_in = to_catala(b.in->duree_proratisation[i]);
    in.RgMinimum__trimestres_cotises_in = to_catala(b.in->trimestres_cotises[i]);
    in.RgMinimum__trimestres_cotises_tous_regimes_in = to_catala(b.in->trimestres_cotises_tous_regimes[i]);
    in.RgMinimum__nombre_enfants_eus_in = to_catala(b.in->nombre_enfants_eus[i]);
    in.RgMinimum__montant_simple_in = to_catala(montants->simple);
    in.RgMinimum__montant_majore_in = to_catala(montants->majore);
    in.RgMinimum__plafond_mensuel_in = to_catala(plafond.value_or(Cents{0}));
    const ReformeRg& r = *b.reforme;
    in.RgMinimum__coefficient_montant_simple_in = detail::contexte(r.coefficient_minimum_simple);
    in.RgMinimum__coefficient_montant_majore_in = detail::contexte(r.coefficient_minimum_majore);
    in.RgMinimum__coefficient_plafond_in = detail::contexte(r.coefficient_plafond_minimum);
    in.RgMinimum__seuil_trimestres_cotises_in = detail::contexte(r.seuil_minimum_majore);
    in.RgMinimum__reforme_effet_a_partir_du_in = detail::contexte(r.minimum_effet_a_partir_du);
    in.RgMinimum__nombre_enfants_majoration_pension_in = detail::contexte(r.nombre_enfants_majoration_pension);
    in.RgMinimum__taux_majoration_enfants_in = detail::contexte(r.taux_majoration_enfants);
    const RgMinimum__MinimumRg* res = RgMinimum__minimum_rg(&in);
    const auto complement = detail::to_cents(res->RgMinimum__complement);
    const auto servi = detail::to_cents(res->RgMinimum__complement_servi);
    if (!complement || !servi) {
        return LegislationError::Overflow;
    }
    b.out->complement[i] = *complement;
    b.out->complement_servi[i] = *servi;
    return std::nullopt;
}

}  // namespace

BatchResult CatalaBackend::minimum_rg(const MinimumRgIn& in, const MinimumRgOut& out) const {
    const std::size_t n = in.person.size();
    if (in.date_effet.size() != n || in.pension_base.size() != n || in.pension_complementaire.size() != n ||
        in.pension_publique.size() != n || in.pension_publique_base.size() != n || in.surcote_publique.size() != n ||
        in.complement_minimum_garanti.size() != n || in.rente_additionnelle.size() != n ||
        in.trimestres_decote.size() != n || in.duree_assurance.size() != n || in.duree_tous_regimes.size() != n ||
        in.duree_proratisation.size() != n || in.trimestres_cotises.size() != n ||
        in.trimestres_cotises_tous_regimes.size() != n || in.nombre_enfants_eus.size() != n ||
        (!in.surcote.empty() && in.surcote.size() != n) || out.complement.size() != n ||
        out.complement_servi.size() != n) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const MinimumBatch batch{&in, &out, &baremes_, &reforme_};
    return detail::to_batch_result(detail::run_rows(n, &minimum_row, &batch, detail::kRowsPerFreeLight), in.person);
}

}  // namespace microsim::legislation
