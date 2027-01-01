#include "microsim/engine/transition_params.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <numeric>
#include <utility>

namespace microsim {

namespace {

using Result = std::expected<void, EngineParamsError>;

[[nodiscard]] Result fail(std::string_view field, std::string_view reason) {
    return std::unexpected(EngineParamsError{field, reason});
}

[[nodiscard]] bool is_probability(double p) noexcept {
    return p >= 0.0 && p <= 1.0;  // faux pour NaN
}

[[nodiscard]] bool is_rate(double r) noexcept {
    return r >= 0.0 && std::isfinite(r);
}

/// Bornes ordonnées d'un temps partiel.
[[nodiscard]] bool est_partielle(const QuotiteRange& q) noexcept {
    return q.min > Quotite{0} && q.min <= q.max && q.max < kTempsPlein;
}

}  // namespace

/// Risques de départ : ceux du module HasardCale, ou ceux des départs passés.
Result check_hasard(const HasardCaleParams& hc, std::chrono::years age_examen, const ValidationBounds& b) {
    if (hc.age_certain < age_examen || hc.age_certain > b.max_age) {
        return fail("departure.hasard.age_certain", "hors de [âge d'examen, âge maximal]");
    }
    if (hc.decote_cuts[0] < Trimestres{1} || hc.decote_cuts[1] <= hc.decote_cuts[0]) {
        return fail("departure.hasard.decote_cuts", "non strictement croissantes ou inférieures à 1");
    }
    for (const double r : hc.risque_decote) {
        if (!is_rate(r)) {
            return fail("departure.hasard.risque_decote", "négatif ou non fini");
        }
    }
    if (!is_rate(hc.risque_taux_plein)) {
        return fail("departure.hasard.risque_taux_plein", "négatif ou non fini");
    }
    if (!is_rate(hc.risque_surcote)) {
        return fail("departure.hasard.risque_surcote", "négatif ou non fini");
    }
    if (hc.age_cuts[1] <= hc.age_cuts[0]) {
        return fail("departure.hasard.age_cuts", "non strictement croissantes");
    }
    for (const double x : hc.age_multiplier) {
        if (!is_rate(x)) {
            return fail("departure.hasard.age_multiplier", "négatif ou non fini");
        }
    }
    return {};
}

/// Préférences et revenus du module ValeurOption.
Result check_valeur_option(const ValeurOptionParams& vo, std::chrono::years age_examen, const ValidationBounds& b) {
    if (vo.age_limite < age_examen || vo.age_limite > b.max_age) {
        return fail("departure.valeur.age_limite", "hors de [âge d'examen, âge maximal]");
    }
    for (std::size_t s = 0; s < 2; ++s) {
        const double mediane = vo.preference_mediane[s];
        const double centile = vo.preference_premier_centile[s];
        if (!is_rate(mediane)) {
            return fail("departure.valeur.preference_mediane", "négative ou non finie");
        }
        if (!is_rate(centile) || centile > mediane || (centile == 0.0 && mediane > 0.0)) {
            return fail("departure.valeur.preference_premier_centile", "nul ou supérieur à la médiane");
        }
    }
    if (!is_rate(vo.hausse_preference)) {
        return fail("departure.valeur.hausse_preference", "négative ou non finie");
    }
    if (!is_rate(vo.escompte)) {
        return fail("departure.valeur.escompte", "négatif ou non fini");
    }
    if (!(vo.aversion >= 0.0 && vo.aversion < 1.0)) {
        return fail("departure.valeur.aversion", "hors de [0, 1[");
    }
    for (const auto& [champ, part] : {std::pair{"departure.valeur.part_nette_salaire", vo.part_nette_salaire},
                                      std::pair{"departure.valeur.part_nette_pension", vo.part_nette_pension},
                                      std::pair{"departure.valeur.allocation_chomage", vo.allocation_chomage}}) {
        if (!is_probability(part)) {
            return fail(champ, "hors de [0, 1]");
        }
    }
    return {};
}

Result check_params(const EngineParams& p, const ValidationBounds& b) {
    using std::chrono::days;
    using std::chrono::years;

    if (p.departure.age_examen < b.min_liquidation_age || p.departure.age_examen > b.max_age) {
        return fail("departure.age_examen", "hors de [âge minimal de liquidation, âge maximal]");
    }
    // Vérifié même si le module choisi est TauxPlein : un scénario ne porte pas de
    // valeurs absurdes en attente.
    for (const HasardCaleParams* hc : {&p.departure.hasard, &p.departure.passes.hommes, &p.departure.passes.femmes}) {
        if (auto ok = check_hasard(*hc, p.departure.age_examen, b); !ok) {
            return ok;
        }
    }

    if (auto ok = check_valeur_option(p.departure.valeur, p.departure.age_examen, b); !ok) {
        return ok;
    }

    // Retraite progressive.
    const auto& rp = p.departure.progressive;
    if (!std::ranges::all_of(rp.propension, [](double x) { return is_probability(x); })) {
        return fail("departure.progressive.propension", "probabilité hors de [0, 1]");
    }
    if (!est_partielle(rp.quotite)) {
        return fail("departure.progressive.quotite", "bornes non ordonnées ou hors de ]0, 100[");
    }
    if (p.history_start_age < years{0}) {
        return fail("history_start_age", "négatif");
    }

    // Mortalité.
    const auto& m = p.mortality;
    for (const double a : m.gompertz_a) {
        if (!is_rate(a)) {
            return fail("mortality.gompertz_a", "négatif ou non fini");
        }
    }
    if (!is_rate(m.gompertz_b)) {
        return fail("mortality.gompertz_b", "négatif ou non fini");
    }
    if (m.omega <= years{0} || m.omega > b.max_age) {
        return fail("mortality.omega", "hors de ]0, ValidationBounds::max_age]");
    }

    // Diplômes.
    const auto& dip = p.diplomes;
    for (std::size_t k = 1; k < DiplomeParams::kCuts; ++k) {
        if (dip.generation_cuts[k] <= dip.generation_cuts[k - 1]) {
            return fail("diplomes.generation_cuts", "non strictement croissantes");
        }
    }
    for (const auto& par_generation : dip.poids) {
        for (const DiplomeParams::Poids& w : par_generation) {
            if (!std::ranges::all_of(w, is_rate) || w[0] + w[1] + w[2] <= 0.0) {
                return fail("diplomes.poids", "négatifs, non finis ou de somme nulle");
            }
        }
    }

    // Marché du travail.
    const auto& l = p.labour;
    if (!std::ranges::all_of(l.acces_prive_diplome, is_rate) || !std::ranges::all_of(l.perte_diplome, is_rate) ||
        !std::ranges::all_of(l.acces_public[0], is_rate) || !std::ranges::all_of(l.acces_public[1], is_rate) ||
        !is_rate(l.acces_public_tardif) || !std::ranges::all_of(l.inactivite_sexe, is_rate)) {
        return fail("labour", "multiplicateur négatif ou non fini");
    }
    const auto& seniors = p.sorties_seniors;
    if (seniors.ages[0] < 0 || seniors.ages[1] <= seniors.ages[0]) {
        return fail("sorties_seniors.ages", "négatifs ou non strictement croissants");
    }
    for (const auto& par_age : seniors.multiplicateur) {
        if (!std::ranges::all_of(par_age, is_rate)) {
            return fail("sorties_seniors.multiplicateur", "négatif ou non fini");
        }
    }
    const InaptitudeParams& sante = l.inaptitude;
    for (const InaptitudeParams::Loi* loi : {&sante.inaptes, &sante.ex_invalides}) {
        if (!std::ranges::all_of(loi->part, is_probability) || !is_probability(loi->part_avant)) {
            return fail("labour.inaptitude.part", "hors de [0, 1]");
        }
        if (loi->ages[0] < 0 || loi->ages[1] <= loi->ages[0] || loi->ages[2] <= loi->ages[1]) {
            return fail("labour.inaptitude.ages", "négatifs ou non strictement croissants");
        }
        for (const auto& par_sexe : {loi->acces, loi->perte}) {
            if (!std::ranges::all_of(par_sexe[0], is_rate) || !std::ranges::all_of(par_sexe[1], is_rate)) {
                return fail("labour.inaptitude", "multiplicateur négatif ou non fini");
            }
        }
    }
    if (!is_rate(sante.cessation) || !is_rate(sante.reprise) || sante.age_carriere < 0) {
        return fail("labour.inaptitude", "risque ou âge négatif ou non fini");
    }
    if (!std::ranges::all_of(sante.diplome, is_rate) ||
        *std::ranges::max_element(sante.diplome) <= 0.0) {
        return fail("labour.inaptitude.diplome", "négatifs, non finis ou tous nuls");
    }
    for (const Sex s : {Sex::Male, Sex::Female}) {
        for (const DiplomeParams::Poids& w : p.diplomes.poids[sex_index(s)]) {
            for (std::size_t d = 0; d < 3; ++d) {
                const double part = sante.part(Inaptitude::Inapte, s, d, w) + sante.part(Inaptitude::ExInvalide, s, d, w);
                if (!(part <= 1.0)) {
                    return fail("labour.inaptitude.part", "plus d'une personne sur une, pour un diplôme");
                }
            }
        }
    }
    if (!std::ranges::all_of(sante.depart_par_annee, is_probability) ||
        std::accumulate(sante.depart_par_annee.begin(), sante.depart_par_annee.end(), 0.0) > 1.0 + 1e-9) {
        return fail("labour.inaptitude.depart_par_annee", "hors de [0, 1], ou de somme supérieure à 1");
    }
    const auto& enfants = l.enfants;
    if (!is_rate(enfants.exposant_acces) || !is_rate(enfants.exposant_retrait) ||
        !std::ranges::all_of(enfants.acces_age, is_rate) || !std::ranges::all_of(enfants.retrait_age, is_rate) ||
        !std::ranges::all_of(enfants.chances, [&](const auto& ligne) {
            return std::ranges::all_of(ligne, [&](double c) { return is_rate(c) && c > 0.0; });
        })) {
        return fail("labour.enfants", "chances nulles, ou valeur négative ou non finie");
    }
    if (std::ranges::adjacent_find(enfants.annees, std::greater_equal{}) != enfants.annees.end()) {
        return fail("labour.enfants.annees", "non strictement croissantes");
    }
    for (std::size_t i = 0; i < kCareerStateCount; ++i) {
        const bool from_employment = is_employment(career_state(i));
        for (std::size_t j = 0; j < kCareerStateCount; ++j) {
            if (!is_rate(l.annual_rates[i][j]) || !is_rate(l.after_threshold[i][j])) {
                return fail("labour.annual_rates", "risque ou multiplicateur négatif ou non fini");
            }
        }
        if (!from_employment && l.annual_rates[i][i] != 0.0) {
            return fail("labour.annual_rates", "changement d'épisode sans changement d'état hors emploi");
        }
        if (!from_employment && l.annual_rates[i][career_index(EpisodeState::UnemploymentCompensated)] != 0.0) {
            return fail("labour.annual_rates", "chômage indemnisé hors sortie d'emploi");
        }
        if (l.duration_threshold[i] < days{0}) {
            return fail("labour.duration_threshold", "négatif");
        }
    }
    for (std::size_t k = 0; k < l.age_cuts.size(); ++k) {
        if (k > 0 && l.age_cuts[k] < l.age_cuts[k - 1]) {
            return fail("labour.age_cuts", "non croissants");
        }
    }
    for (const double x : l.age_multiplier) {
        if (!is_rate(x)) {
            return fail("labour.age_multiplier", "négatif ou non fini");
        }
    }
    const auto& s = p.salaire;
    if (s.plancher < Cents{1} || s.exces_median[0] < Cents{1} || s.exces_median[1] < Cents{1} ||
        s.exces_median[2] < Cents{1}) {
        return fail("salaire", "montant nul ou négatif");
    }
    if (!(s.exces_femmes > 0.0 && s.volume_femmes > 0.0) || !is_rate(s.exces_femmes) ||
        !is_rate(s.volume_femmes) || !std::ranges::all_of(s.dispersion_public, [](double x) { return x > 0.0 && x <= 2.0; }) ||
        !std::ranges::all_of(s.median_public, [](Cents x) { return x > Cents{0}; })) {
        return fail("salaire", "multiplicateur nul, négatif ou non fini");
    }
    if (!(s.sigma_effet >= 0.0 && s.sigma_effet <= 1.0 && s.sigma_emploi >= 0.0 && s.sigma_emploi <= 1.0)) {
        return fail("salaire", "écart type hors de [0, 1]");
    }
    if (!(s.persistance >= 0.0 && s.persistance <= 1.0)) {
        return fail("salaire.persistance", "hors de [0, 1]");
    }
    for (std::size_t k = 0; k < SalaireParams::kPoints; ++k) {
        if (!(s.profil[k] > 0.0) || !is_rate(s.profil[k]) || (k > 0 && s.profil_ages[k] <= s.profil_ages[k - 1])) {
            return fail("salaire.profil", "coefficients nuls ou négatifs, ou âges non strictement croissants");
        }
    }
    for (std::size_t k = 0; k < SalaireParams::kAnnees; ++k) {
        if (!(s.structure[k] > 0.0) || !is_rate(s.structure[k]) ||
            (k > 0 && s.structure_annees[k] <= s.structure_annees[k - 1])) {
            return fail("salaire.structure", "années non croissantes, ou correction nulle, négative ou non finie");
        }
    }

    // Fécondité.
    const auto& f = p.fertility;
    if (f.ages.min > f.ages.max || f.ages.min < b.min_parent_gap || f.ages.max > b.max_parent_gap) {
        return fail("fertility.ages", "hors des bornes d'écart d'âge parent-enfant");
    }
    if (!is_rate(f.annual_rate)) {
        return fail("fertility.annual_rate", "négatif ou non fini");
    }
    if (!is_rate(f.in_union_multiplier) || !is_rate(f.single_multiplier)) {
        return fail("fertility.multipliers", "négatif ou non fini");
    }
    if (!std::ranges::all_of(f.rang_multiplier, [](double x) { return x > 0.0 && std::isfinite(x); })) {
        return fail("fertility.rang_multiplier", "négatif, nul ou non fini");
    }
    if (f.min_gap < days{183}) {
        return fail("fertility.min_gap", "moins de 183 jours (plus de deux accouchements par an)");
    }
    if (!is_probability(f.p_twins) || !is_probability(f.p_female)) {
        return fail("fertility", "probabilité hors de [0, 1]");
    }
    // Unions.
    const auto& u = p.unions;
    for (std::size_t k = 0; k < UnionParams::kCuts; ++k) {
        if (u.seniority_cuts[k] <= (k == 0 ? years{0} : u.seniority_cuts[k - 1])) {
            return fail("unions.seniority_cuts", "non strictement croissantes ou non strictement positives");
        }
    }
    for (const double r : u.separation_annual_rates) {
        if (!is_rate(r)) {
            return fail("unions.separation_annual_rates", "négatif ou non fini");
        }
    }
    if (!is_rate(u.married_multiplier)) {
        return fail("unions.married_multiplier", "négatif ou non fini");
    }
    if (!std::ranges::all_of(u.marriage_annual_rates, is_rate)) {
        return fail("unions.marriage_annual_rates", "négatif ou non fini");
    }

    // Formation des unions.
    const auto& g = p.matching;
    for (std::size_t k = 0; k < MatchingParams::kAgeCuts; ++k) {
        if (g.age_cuts[k] <= (k == 0 ? years{0} : g.age_cuts[k - 1])) {
            return fail("matching.age_cuts", "non strictement croissantes ou non strictement positives");
        }
    }
    for (const auto& row : g.entry_annual_rates) {
        for (const double r : row) {
            if (!is_rate(r)) {
                return fail("matching.entry_annual_rates", "négatif ou non fini");
            }
        }
    }
    if (!is_rate(g.repartner_multiplier)) {
        return fail("matching.repartner_multiplier", "négatif ou non fini");
    }
    if (!is_probability(g.p_same_sex)) {
        return fail("matching.p_same_sex", "probabilité hors de [0, 1]");
    }
    if (g.max_age_gap < years{0} || g.max_age_gap > b.max_age) {
        return fail("matching.max_age_gap", "hors de [0, ValidationBounds::max_age]");
    }
    if (!is_rate(g.diploma_weight) || !is_rate(g.noise_weight)) {
        return fail("matching", "poids du score négatif ou non fini");
    }

    // Ménages.
    const auto& h = p.households;
    if (h.leave_home_age.min > h.leave_home_age.max || h.leave_home_age.min < b.min_union_age ||
        h.leave_home_age.max > b.max_age) {
        return fail("households.leave_home_age", "bornes non ordonnées ou hors de [majorité, âge maximal]");
    }
    if (!is_probability(h.p_custody_mother) || !is_probability(h.p_raised_by_ex)) {
        return fail("households", "probabilité hors de [0, 1]");
    }

    // Immigration.
    const auto& i = p.immigration;
    if (!std::ranges::all_of(i.diplomes, is_rate) || i.diplomes[0] + i.diplomes[1] + i.diplomes[2] <= 0.0) {
        return fail("immigration.diplomes", "poids négatif ou non fini, ou somme nulle");
    }
    if (i.age_diplome < years{0} || i.age_diplome > b.max_age) {
        return fail("immigration.age_diplome", "hors de [0, âge maximal]");
    }
    if (i.age_fin_etudes < p.history_start_age || i.age_fin_etudes > b.max_age) {
        return fail("immigration.age_fin_etudes", "hors de [âge d'entrée dans l'historique, âge maximal]");
    }
    if (!std::ranges::all_of(i.part_en_emploi, is_probability)) {
        return fail("immigration.part_en_emploi", "probabilité hors de [0, 1]");
    }
    if (i.age_emploi_max < i.age_fin_etudes || i.age_emploi_max > b.max_age) {
        return fail("immigration.age_emploi_max", "hors de [âge de fin d'études, âge maximal]");
    }
    if (i.age_parent.min > i.age_parent.max || i.age_parent.min < b.min_parent_gap ||
        i.age_parent.max > b.max_parent_gap) {
        return fail("immigration.age_parent", "bornes non ordonnées ou hors des écarts parent-enfant permis");
    }
    if (i.age_hote.min >= i.age_hote.max || i.age_hote.min < b.min_union_age || i.age_hote.max > b.max_age) {
        return fail("immigration.age_hote", "bornes non ordonnées ou hors de [majorité, âge maximal]");
    }

    // Emploi après le départ.
    const auto& c = p.cumul_emploi;
    for (std::size_t k = 0; k < CumulEmploiParams::kAgeCuts; ++k) {
        if (c.age_cuts[k] <= (k == 0 ? years{0} : c.age_cuts[k - 1])) {
            return fail("cumul_emploi.age_cuts", "non strictement croissantes ou non strictement positives");
        }
    }
    for (std::size_t k = 0; k < CumulEmploiParams::kAncienneteCuts; ++k) {
        if (c.anciennete_cuts[k] <= (k == 0 ? years{0} : c.anciennete_cuts[k - 1])) {
            return fail("cumul_emploi.anciennete_cuts", "non strictement croissantes ou non strictement positives");
        }
    }
    if (!std::ranges::all_of(c.reprise_annual_rates, is_rate)) {
        return fail("cumul_emploi.reprise_annual_rates", "négatif ou non fini");
    }
    if (!std::ranges::all_of(c.anciennete_multiplier, is_rate)) {
        return fail("cumul_emploi.anciennete_multiplier", "négatif ou non fini");
    }
    if (!std::ranges::all_of(c.diploma_multiplier, is_rate)) {
        return fail("cumul_emploi.diploma_multiplier", "négatif ou non fini");
    }
    if (!std::ranges::all_of(c.arret_annual_rates, is_rate)) {
        return fail("cumul_emploi.arret_annual_rates", "négatif ou non fini");
    }
    if (!is_probability(c.p_temps_partiel)) {
        return fail("cumul_emploi.p_temps_partiel", "probabilité hors de [0, 1]");
    }
    if (!est_partielle(c.quotite_partielle)) {
        return fail("cumul_emploi.quotite_partielle", "bornes non ordonnées ou hors de ]0, 100[");
    }

    // Alignement.
    if (const auto reason = check_alignment(p.alignment)) {
        return fail("alignment", *reason);
    }
    return {};
}

AlignmentParams fictive_alignment(const EngineParams& base, Year first, Year last) {
    using std::chrono::years;
    AlignmentParams out;
    const MortalityParams& m = base.mortality;
    const FertilityParams& f = base.fertility;
    for (Year y = first; y <= last; y += years{1}) {
        const double improvement = std::pow(0.99, static_cast<double>(static_cast<int>(y) - 2020));
        // Décès : l'âge exact passe de a − 1 à a dans l'année ; risque moyen des deux âges.
        const auto death_rate = [&](Sex s, int a) {
            const double mu = 0.5 * (m.gompertz(s, a - 1) + m.gompertz(s, a)) * improvement;
            return TargetRate{1.0 - std::exp(-mu)};
        };
        for (const Sex s : {Sex::Male, Sex::Female}) {
            for (int a = 1; a <= 99; ++a) {
                out.targets.push_back(TargetBand{y, DemographicEvent::Death, s, a, a, death_rate(s, a)});
            }
            out.targets.push_back(TargetBand{y, DemographicEvent::Death, s, 100, kMaxAlignmentAge, death_rate(s, 102)});
        }
        // Naissances : 0,6 à 1,4 fois le taux de base, maximum à 30 ans.
        const int a_min = static_cast<int>(f.ages.min.count());
        const int a_max = static_cast<int>(f.ages.max.count());
        for (int a = a_min; a <= a_max; ++a) {
            const double z = (static_cast<double>(a) - 30.0) / 7.0;
            double rate = f.annual_rate * (0.6 + 0.8 * std::exp(-z * z));
            if (a == a_min || a == a_max) {
                rate *= 0.5;
            }
            out.targets.push_back(TargetBand{y, DemographicEvent::Birth, Sex::Female, a, a, TargetRate{rate}});
        }
    }
    return out;
}

}  // namespace microsim
