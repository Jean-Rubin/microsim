// Acquisition annuelle native du régime général (J5, tâche 11 ; SPEC.md § 7.3).
//
// Réécriture de AcquisitionAnnuelle (legislation/regime_general/rg_acquisition.catala_fr), qui reste
// la source du droit. Une ligne par personne et par année, plus une par essai du module de départ qui
// projette l'année en cours, pour deux divisions entières et quelques minimums. Unités : centimes.
//   trimestres_max = min(maximum par année, trimestres avant l'arrêt du compte)
//   cotisés        = min(⌊salaire / seuil⌋, trimestres_max)
//   AVPF           = min(⌊(salaire + assiette × mois) / seuil⌋, trimestres_max) − cotisés
//   assimilés      = min(⌊jours de chômage / jours par trimestre⌋ + invalidité, trimestres_max − cotisés − AVPF)
//   porté au compte = min(salaire + assiette × mois, plafond)
// Le seuil est le salaire validant un trimestre : celui du barème avant 2014, sinon SMIC × heures.
//
// Un lot dont une ligne sort du domaine des assertions, ou d'un ordre de grandeur plausible, est
// confié en entier à Catala, qui rend ses échecs.

#include "microsim/legislation/native_backend.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace microsim::legislation {

BatchResult NativeBackend::acquisition_rg(Year annee, const AcquisitionRgIn& in, const AcquisitionRgOut& out) const {
    // Sous ces bornes, toutes les valeurs tiennent dans 64 bits, et les trimestres dans leur type.
    constexpr std::int64_t kMontantMax = 1'000'000'000'000'000;  // centimes
    constexpr std::int64_t kHeuresMax = 100'000;
    const std::size_t n = in.person.size();
    const ValeursAnnuellesRg* v = baremes().valeurs(annee);
    const auto montant = [](Cents c) { return c > Cents{0} && c.value() <= kMontantMax; };
    const bool dimensions =
        in.salaire_annuel.size() == n && in.jours_chomage_indemnise.size() == n &&
        in.trimestres_avant_arret.size() == n && out.salaire_porte_au_compte.size() == n &&
        out.trimestres_cotises.size() == n && out.trimestres_assimiles.size() == n &&
        (in.trimestres_invalidite.empty() || in.trimestres_invalidite.size() == n) &&
        (in.mois_avpf.empty() || (in.mois_avpf.size() == n && out.trimestres_avpf.size() == n)) &&
        (out.trimestres_avpf.empty() || out.trimestres_avpf.size() == n);
    if (!dimensions || v == nullptr || !montant(v->smic_horaire_1er_janvier) || !montant(v->plafond_annuel) ||
        v->assiette_avpf_mensuelle < Cents{0} || v->assiette_avpf_mensuelle.value() > kMontantMax) {
        return catala_.acquisition_rg(annee, in, out);
    }
    const std::int64_t heures = reforme().heures_smic_par_trimestre.value_or(std::chrono::hours{150}).count();
    const std::int64_t jours_par_trimestre = reforme().jours_chomage_par_trimestre.value_or(Jours{50}).value();
    const std::int64_t max_par_annee = reforme().trimestres_max_par_annee.value_or(Trimestres{4}).value();
    if (heures <= 0 || heures > kHeuresMax || jours_par_trimestre <= 0 || max_par_annee < 0) {
        return catala_.acquisition_rg(annee, in, out);
    }
    // L'assertion smic > 0 vaut même quand le barème donne le seuil.
    __extension__ using i128 = __int128;  // extension de GCC et Clang (-Wpedantic)
    const i128 calcule = i128{v->smic_horaire_1er_janvier.value()} * heures;
    if ((v->salaire_validant_un_trimestre && !montant(*v->salaire_validant_un_trimestre)) || calcule > kMontantMax) {
        return catala_.acquisition_rg(annee, in, out);
    }
    const std::int64_t seuil = v->salaire_validant_un_trimestre ? v->salaire_validant_un_trimestre->value()
                                                                : static_cast<std::int64_t>(calcule);
    const std::int64_t assiette = v->assiette_avpf_mensuelle.value();
    const auto mois = [&](std::size_t i) { return in.mois_avpf.empty() ? std::int64_t{0} : std::int64_t{in.mois_avpf[i].count()}; };
    const auto invalidite = [&](std::size_t i) {
        return in.trimestres_invalidite.empty() ? std::int64_t{0} : std::int64_t{in.trimestres_invalidite[i].value()};
    };
    for (std::size_t i = 0; i < n; ++i) {
        const std::int64_t m = mois(i);
        const std::int64_t arret = in.trimestres_avant_arret[i].value();
        if (in.salaire_annuel[i] < Cents{0} || in.salaire_annuel[i].value() > kMontantMax ||
            in.jours_chomage_indemnise[i] < Jours{0} || arret < 0 || arret > 4 || m < 0 || m > 12 ||
            invalidite(i) < 0 || invalidite(i) > 4 ||
            (m > 0 && assiette == 0)) {
            return catala_.acquisition_rg(annee, in, out);
        }
    }
    const std::int64_t plafond = v->plafond_annuel.value();
    for (std::size_t i = 0; i < n; ++i) {
        const std::int64_t salaire = in.salaire_annuel[i].value();
        const std::int64_t total = salaire + assiette * mois(i);
        const std::int64_t maximum = std::min<std::int64_t>(max_par_annee, in.trimestres_avant_arret[i].value());
        const std::int64_t cotises = std::min(salaire / seuil, maximum);
        const std::int64_t avpf = total == salaire ? 0 : std::min(total / seuil, maximum) - cotises;
        const std::int64_t assimiles =
            std::min(in.jours_chomage_indemnise[i].value() / jours_par_trimestre + invalidite(i), maximum - cotises - avpf);
        out.salaire_porte_au_compte[i] = Cents{std::min(total, plafond)};
        out.trimestres_cotises[i] = Trimestres{static_cast<Trimestres::rep>(cotises)};
        out.trimestres_assimiles[i] = Trimestres{static_cast<Trimestres::rep>(assimiles)};
        if (!out.trimestres_avpf.empty()) {
            out.trimestres_avpf[i] = Trimestres{static_cast<Trimestres::rep>(avpf)};
        }
    }
    return {};
}

}  // namespace microsim::legislation
