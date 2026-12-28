// Backend Catala, nouvelle pension d'un retraité en cumul intégral
// (legislation/regime_general/rg_nouvelle_pension.catala_fr ; J4 bis, tâche 7).

#include "microsim/legislation/catala_backend.hpp"

#include "batch_checks.hpp"
#include "catala_glue.hpp"

extern "C" {
#include <Rg_nouvelle_pension.h>
}

#include <chrono>
#include <cstddef>
#include <optional>

namespace microsim::legislation {

namespace {

using detail::contexte;
using detail::to_catala;

struct NouvellePensionBatch {
    const NouvellePensionRgIn* in;
    const NouvellePensionRgOut* out;
    const BaremesRg* baremes;
    const ReformeRg* reforme;
};

template <class T>
T* reserver(std::size_t n = 1) {
    return static_cast<T*>(catala_malloc(n * sizeof(T)));
}

/// Coefficient d'un salaire de l'année `annee` : 1 l'année de l'effet (L. 351-11 CSS).
std::optional<Coefficient> revalorisation(const TableCoefficientsRg& table, Year annee, Year annee_effet) {
    return annee < annee_effet ? coefficient(table, annee) : std::optional{Coefficient{1000}};
}

const catala_array* carriere(const CarriereCumul& c, std::size_t i, const BaremesRg& baremes,
                             const TableCoefficientsRg& table, Year annee_effet) {
    const std::size_t premiere = c.offsets[i];
    const std::size_t n = c.offsets[i + 1] - premiere;
    auto* out = reserver<catala_array>();
    auto** elements = reserver<const void*>(n == 0 ? 1 : n);
    out->size = n;
    out->elements = elements;
    for (std::size_t j = 0; j < n; ++j) {
        const std::size_t k = premiere + j;
        auto* ligne = reserver<RgNouvellePension__AnneeDeCumul>();
        ligne->RgNouvellePension__annee = detail::to_catala_int(static_cast<int>(c.annee[k]));
        ligne->RgNouvellePension__salaire_porte_au_compte = to_catala(c.salaire_porte_au_compte[k]);
        ligne->RgNouvellePension__coefficient_revalorisation =
            to_catala(*revalorisation(table, c.annee[k], annee_effet));
        ligne->RgNouvellePension__trimestres_valides = to_catala(c.trimestres[k]);
        ligne->RgNouvellePension__jours = to_catala(c.jours[k]);
        ligne->RgNouvellePension__plafond_annuel = to_catala(baremes.valeurs(c.annee[k])->plafond_annuel);
        elements[j] = ligne;
    }
    return out;
}

const catala_option* premiere_pension(const std::optional<Date>& effet, Trimestres trimestres) {
    if (!effet) {
        return CATALA_NONE;
    }
    auto* out = reserver<RgNouvellePension__PremierePension>();
    out->RgNouvellePension__date_effet = to_catala(*effet);
    out->RgNouvellePension__trimestres_de_l_annee = to_catala(trimestres);
    return catala_some(out);
}

// Appelée sous catala_do : aucun objet non trivialement destructible.
std::optional<LegislationError> nouvelle_pension_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const NouvellePensionBatch*>(context);
    const NouvellePensionRgIn& x = *b.in;
    const Date effet = x.date_effet[i];
    const Year annee_effet = std::chrono::year_month_day{effet}.year();

    // Barèmes vérifiés avant toute allocation Catala.
    const ValeursAnnuellesRg* valeurs = b.baremes->valeurs(annee_effet);
    const TableCoefficientsRg* table = b.baremes->table(effet);
    if (valeurs == nullptr || table == nullptr) {
        return LegislationError::MissingBareme;
    }
    for (std::size_t k = x.carriere.offsets[i]; k < x.carriere.offsets[i + 1]; ++k) {
        if (b.baremes->valeurs(x.carriere.annee[k]) == nullptr ||
            !revalorisation(*table, x.carriere.annee[k], annee_effet)) {
            return LegislationError::MissingBareme;
        }
    }

    const ParametresCumul& p = *b.baremes->cumul;
    RgNouvellePension__NouvellePensionRg_in in{};
    in.RgNouvellePension__date_naissance_in = to_catala(x.date_naissance[i]);
    in.RgNouvellePension__date_effet_in = to_catala(effet);
    in.RgNouvellePension__date_deces_in = x.date_deces[i] ? catala_some(to_catala(*x.date_deces[i])) : CATALA_NONE;
    in.RgNouvellePension__carriere_in = carriere(x.carriere, i, *b.baremes, *table, annee_effet);
    in.RgNouvellePension__premiere_pension_in =
        premiere_pension(x.effet_premiere_pension[i], x.trimestres_premiere_pension[i]);
    in.RgNouvellePension__plafond_annuel_in = to_catala(valeurs->plafond_annuel);
    in.RgNouvellePension__premier_effet_possible_in = to_catala(p.seconde_pension_debut);
    in.RgNouvellePension__part_du_plafond_in = to_catala(p.seconde_pension_plafond);
    in.RgNouvellePension__plafond_abroge_a_partir_du_in = to_catala(p.seconde_pension_plafond_abrogation);
    in.RgNouvellePension__taux_plein_in = contexte(b.reforme->taux_plein);
    in.RgNouvellePension__decalage_duree_requise_in = contexte(b.reforme->decalage_duree_requise);
    in.RgNouvellePension__decalage_duree_effet_a_partir_du_in = contexte(b.reforme->decalage_duree_effet_a_partir_du);
    in.RgNouvellePension__trimestres_max_par_annee_in = contexte(b.reforme->trimestres_max_par_annee);

    const RgNouvellePension__NouvellePensionRg* r = RgNouvellePension__nouvelle_pension_rg(&in);
    const auto trimestres = detail::to_trimestres(r->RgNouvellePension__trimestres);
    const auto salaire = detail::to_cents(r->RgNouvellePension__salaire_annuel_moyen);
    const auto pension = detail::to_cents(r->RgNouvellePension__pension_mensuelle);
    if (!trimestres || !salaire || !pension) {
        return LegislationError::Overflow;
    }
    b.out->trimestres[i] = *trimestres;
    b.out->salaire_annuel_moyen[i] = *salaire;
    b.out->pension_mensuelle[i] = *pension;
    return std::nullopt;
}

}  // namespace

BatchResult CatalaBackend::nouvelle_pension_rg(const NouvellePensionRgIn& in, const NouvellePensionRgOut& out) const {
    if (!detail::nouvelle_pension_valide(in, out)) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    if (!baremes_.cumul) {
        return detail::whole_batch_failure(LegislationError::MissingBareme, in.person);
    }
    const NouvellePensionBatch batch{&in, &out, &baremes_, &reforme_};
    return detail::to_batch_result(detail::run_rows(in.person.size(), &nouvelle_pension_row, &batch), in.person);
}

}  // namespace microsim::legislation
