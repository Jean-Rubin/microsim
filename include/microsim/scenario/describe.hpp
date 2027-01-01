#pragma once

// Descripteurs des paramètres et du scénario (SPEC.md § 8.2, tâche 10).
//
// Un descripteur liste chaque membre d'une structure une fois, avec sa clé TOML
// et sa documentation. Le même descripteur sert à plusieurs visiteurs (lecture
// TOML, écriture canonique, schéma commenté, comptage) : c'est la seule
// définition du schéma. Les valeurs par défaut sont les initialiseurs de membres.
//
// Protocole du visiteur V :
//   v.field(clé, membre, doc)  membre feuille ou structure décrite (table TOML) ;
//   v.flatten(membre)          champs d'une structure décrite, à plat dans la table courante ;
//   v.omit(membre, raison)     membre absent du TOML (fourni ailleurs) ; compté seulement.
//
// Garde-fou : static_assert(fully_described<T>()) compare le nombre de membres
// décrits au nombre de membres de l'agrégat (sondage par initialisation entre
// accolades). Un membre ajouté sans descripteur ne compile pas.
//
// Unités : les durées sont des entiers (années, mois, jours, heures), l'argent
// est en centimes, les taux légaux (Taux) en cent-millièmes.

#include "microsim/engine/alignment.hpp"
#include "microsim/engine/transition_params.hpp"
#include "microsim/legislation/backend.hpp"
#include "microsim/population/synthetic_params.hpp"
#include "microsim/scenario/scenario.hpp"

#include <cstddef>
#include <optional>
#include <string_view>
#include <type_traits>
#include <utility>

namespace microsim {

// --- Lois du générateur --------------------------------------------------------

template <class V>
constexpr void describe(V& v, DayRange& r) {
    v.field("min", r.min, "jours");
    v.field("max", r.max, "jours");
}
template <class V>
constexpr void describe(V& v, YearRange& r) {
    v.field("min", r.min, "années");
    v.field("max", r.max, "années");
}
template <class V>
constexpr void describe(V& v, CentsRange& r) {
    v.field("min", r.min, "centimes");
    v.field("max", r.max, "centimes");
}

template <class V>
constexpr void describe(V& v, SyntheticParams::UnionLaw& p) {
    v.field("p_same_sex", p.p_same_sex, "part des couples de même sexe à T0");
    v.field("age_gap_mean", p.age_gap_mean, "écart d'âge moyen homme − femme, années");
    v.field("age_gap_sd", p.age_gap_sd, "écart type de cet écart, années");
    v.field("max_age_gap", p.max_age_gap, "écart d'âge maximal d'un couple");
    v.field("generations", p.generations, "générations de la femme entre lesquelles les lois par génération varient");
    v.field("start_age", p.start_age, "âge moyen de la femme à la mise en couple, par génération");
    v.field("start_age_sd", p.start_age_sd, "écart type de cet âge");
    v.field("late_share", p.late_share, "part des mises en couple à tout âge depuis la majorité, par génération");
    v.field("unmarried_duration", p.unmarried_duration, "échelle de durée d'une union libre en cours, années");
    v.field("marriage_delay_years", p.marriage_delay_years,
            "années de mise en couple entre lesquelles le délai maximal avant mariage passe de 0 à son maximum");
    v.field("max_marriage_delay", p.max_marriage_delay, "délai maximal avant le mariage, années");
    v.field("separation_duration", p.separation_duration, "échelle de durée d'une union rompue, années");
    v.field("separation_before_1975", p.separation_before_1975, "poids d'une rupture avant 1975");
    v.field("past_cohabitation", p.past_cohabitation,
            "part des hommes célibataires qui ont déjà vécu en couple, par génération");
}
template <class V>
constexpr void describe(V& v, SyntheticParams::PastFertility& p) {
    v.field("generations", p.generations, "générations des points de la correction");
    v.field("multiplier", p.multiplier, "multiplicateur de la fécondité d'avant T0, linéaire entre ces points");
}
template <class V>
constexpr void describe(V& v, SyntheticParams::ArriveesTardives& p) {
    v.field("part", p.part, "part des personnes arrivées après les études, par sexe (Male, Female)");
    v.field("age", p.age, "âge d'arrivée, uniforme ; sans effet s'il est atteint après T0");
}
template <class V>
constexpr void describe(V& v, SyntheticParams::EdgeCases& p) {
    v.field("birth_feb29", p.birth_feb29, "naissance un 29 février");
    v.field("birth_jan1", p.birth_jan1, "naissance un 1er janvier");
    v.field("union_at_min_age", p.union_at_min_age, "union le jour où le plus jeune devient majeur");
    v.field("parent_gap_min", p.parent_gap_min, "écart parent-enfant minimal");
    v.field("parent_gap_max", p.parent_gap_max, "écart parent-enfant maximal");
    v.field("repartner_same_day", p.repartner_same_day, "nouvelle union le jour de la fin");
    v.field("birth_on_union_start", p.birth_on_union_start, "naissance le jour du début d'union");
    v.field("birth_on_partner_death", p.birth_on_partner_death, "naissance le jour du décès du conjoint");
}
template <class V>
constexpr void describe(V& v, SyntheticParams& p) {
    v.field("t0", p.t0, "année T0 : population observée au 1er janvier");
    v.omit(p.households, "taille de population : run.households");
    v.omit(p.situation, "calculée au chargement depuis [legislation].demographie");
    v.field("max_alive", p.max_alive, "âge maximal d'une personne vivante à T0");
    v.field("unions", p.unions, "passé des couples");
    v.field("past_fertility", p.past_fertility, "correction de la fécondité d'avant T0, par génération de la mère");
    v.field("arrivees", p.arrivees, "arrivées tardives dans les régimes français");
    v.field("edge", p.edge, "cas limites produits volontairement");
}

// --- Moteur ------------------------------------------------------------------

template <class V>
constexpr void describe(V& v, MortalityParams& p) {
    v.omit(p.table, "calculé au chargement depuis [legislation].demographie");
    v.field("gompertz_a", p.gompertz_a, "sans table de mortalité : Gompertz a · exp(b · âge), a par sexe (Male, Female)");
    v.field("gompertz_b", p.gompertz_b, "sans table de mortalité : Gompertz b");
    v.field("omega", p.omega, "âge de décès certain");
}
template <class V>
constexpr void describe(V& v, DiplomeParams& p) {
    v.field("generation_cuts", p.generation_cuts, "première génération de chaque tranche, à partir de la deuxième");
    v.field("hommes", p.poids[0], "poids de None, Secondary, Higher, par tranche de générations");
    v.field("femmes", p.poids[1], "poids de None, Secondary, Higher, par tranche de générations");
}
template <class V>
constexpr void describe(V& v, EffetEnfants& p) {
    v.field("annees", p.annees, "années des rapports de chances, linéaires entre elles");
    v.field("chances", p.chances,
            "rapport des chances d'être active, mère et femme sans enfant ; par année, 1, 2, 3 enfants × plus jeune de moins "
            "de 3 ans, 3 à 5, 6 à 17 (5 × 9)");
    v.field("exposant_acces", p.exposant_acces, "accès à l'emploi d'une mère : chances à cette puissance");
    v.field("exposant_retrait", p.exposant_retrait, "passage d'une mère à l'inactivité : inverse des chances à cette puissance");
    v.field("acces_age", p.acces_age, "multiplicateur de cet accès, plus jeune de moins de 3 ans, de 3 à 5, de 6 à 17");
    v.field("retrait_age", p.retrait_age, "multiplicateur de ce passage, selon les mêmes âges");
}
template <class V>
constexpr void describe(V& v, InaptitudeParams::Loi& p) {
    v.field("part", p.part, "part d'une génération, par sexe (Male, Female)");
    v.field("ages", p.ages, "début : âges atteints, bornes des deux tranches, la dernière exclue");
    v.field("part_avant", p.part_avant, "probabilité que le début tombe dans la première tranche");
    v.field("acces", p.acces, "multiplicateur de l'accès à l'emploi, par sexe, avant puis après le début (2 × 2)");
    v.field("perte", p.perte, "multiplicateur de la perte d'emploi, par sexe, avant puis après le début (2 × 2)");
}
template <class V>
constexpr void describe(V& v, InaptitudeParams& p) {
    v.field("active", p.active, "faux : ni inapte ni ex-invalide, comme avant la tâche 13 ter de J5");
    v.field("inaptes", p.inaptes, "inaptes au travail, sans pension d'invalidité");
    v.field("ex_invalides", p.ex_invalides, "pensionnés d'invalidité ; après le début, cessation et reprise seules comptent");
    v.field("age_carriere", p.age_carriere, "âge à partir duquel leur carrière s'écarte de celle des autres");
    v.field("diplome", p.diplome, "risque relatif d'être inapte ou ex-invalide, par diplôme (None, Secondary, Higher)");
    v.field("cessation", p.cessation, "risque annuel d'un invalide de cesser un emploi privé");
    v.field("reprise", p.reprise, "risque annuel d'un invalide de reprendre un emploi");
    v.field("depart_par_annee", p.depart_par_annee,
            "inaptes : part des départs par année depuis l'âge où l'inaptitude ouvre le droit ; le reste ensuite");
}
template <class V>
constexpr void describe(V& v, LabourParams& p) {
    v.field("annual_rates", p.annual_rates, "risques annuels de l'état i vers l'état j (8 × 8)");
    v.field("age_cuts", p.age_cuts, "coupures d'âge des multiplicateurs");
    v.field("age_multiplier", p.age_multiplier, "multiplicateur par tranche d'âge");
    v.field("duration_threshold", p.duration_threshold, "seuil d'ancienneté par état d'origine, jours (0 : aucun)");
    v.field("after_threshold", p.after_threshold, "multiplicateurs au-delà du seuil (8 × 8)");
    v.field("acces_prive_diplome", p.acces_prive_diplome, "multiplicateur de l'accès à l'emploi privé, par diplôme");
    v.field("perte_diplome", p.perte_diplome, "multiplicateur de la perte d'emploi, par diplôme");
    v.field("acces_public", p.acces_public, "multiplicateur de l'accès à l'emploi public, par sexe et diplôme (2 × 3)");
    v.field("age_public", p.age_public, "âge à partir duquel l'accès à l'emploi public se réduit");
    v.field("acces_public_tardif", p.acces_public_tardif, "multiplicateur de l'accès à l'emploi public à partir de cet âge");
    v.field("inactivite_sexe", p.inactivite_sexe, "multiplicateur du passage de l'emploi à l'inactivité, par sexe");
    v.field("enfants", p.enfants, "effet des enfants sur l'activité de leur mère");
    v.field("inaptitude", p.inaptitude, "inaptes au travail et ex-invalides");
    v.omit(p.acces, "calculé au chargement depuis [baremes].taux_emploi");
    v.field("age_min_fin_etudes", p.age_min_fin_etudes,
            "âge minimal de sortie des études par diplôme, et au plus tôt à la fin de la scolarité obligatoire");
    v.field("generation_seize_ans", p.generation_seize_ans,
            "première génération soumise à la scolarité jusqu'à 16 ans (14 ans avant)");
}
template <class V>
constexpr void describe(V& v, SortiesSeniorsParams& p) {
    v.field("ages", p.ages, "début de la première tranche d'âge, puis de la seconde (ans révolus)");
    v.field("multiplicateur", p.multiplicateur,
            "multiplicateur des sorties d'emploi vers le chômage, la maladie ou l'inactivité, par sexe et tranche (2 × 2)");
}
template <class V>
constexpr void describe(V& v, SalaireParams& p) {
    v.field("plancher", p.plancher, "salaire annuel brut le plus bas à temps complet, euros de 2020, à profil 1");
    v.field("exces_median", p.exces_median, "médiane de ce qui dépasse le plancher, homme du privé, par diplôme");
    v.field("exces_femmes", p.exces_femmes, "multiplicateur de cette médiane pour les femmes");
    v.field("median_public", p.median_public, "salaire médian d'un fonctionnaire (centimes de 2020), par diplôme");
    v.field("dispersion_public", p.dispersion_public, "dispersion de ses salaires, rapportée à celle du privé, par diplôme");
    v.field("volume_femmes", p.volume_femmes, "temps de travail des femmes, rapporté à celui des hommes");
    v.field("sigma_effet", p.sigma_effet, "écart type de l'écart permanent, en logarithme");
    v.field("sigma_emploi", p.sigma_emploi, "écart type de l'écart propre à un emploi, en logarithme");
    v.field("persistance", p.persistance, "corrélation des écarts propres à deux emplois successifs");
    v.field("profil_ages", p.profil_ages, "âges des points du profil de salaire");
    v.field("profil", p.profil, "profil de salaire à ces âges, linéaire entre eux, constant en dehors");
    v.field("structure_annees", p.structure_annees, "années des points de la correction de structure");
    v.field("structure", p.structure, "correction qui garde le salaire moyen du modèle au niveau du SMPT, par année");
}
template <class V>
constexpr void describe(V& v, FertilityParams& p) {
    v.omit(p.table, "calculé au chargement depuis [legislation].demographie");
    v.field("ages", p.ages, "sans table de fécondité : âges féconds [min, max)");
    v.field("annual_rate", p.annual_rate, "sans table de fécondité : risque annuel d'accouchement");
    v.field("in_union_multiplier", p.in_union_multiplier, "multiplicateur du risque pour une femme en couple");
    v.field("single_multiplier", p.single_multiplier, "multiplicateur du risque pour une femme hors couple");
    v.field("rang_multiplier", p.rang_multiplier, "multiplicateur du risque selon les enfants déjà nés : 0, 1, 2, 3 ou plus");
    v.field("min_gap", p.min_gap, "délai minimal entre deux accouchements, jours");
    v.field("p_twins", p.p_twins, "probabilité de jumeaux");
    v.field("p_female", p.p_female, "probabilité d'une fille");
}
template <class V>
constexpr void describe(V& v, UnionParams& p) {
    v.field("seniority_cuts", p.seniority_cuts, "coupures d'ancienneté de l'union");
    v.field("separation_annual_rates", p.separation_annual_rates,
            "risque annuel de séparation hors mariage, par tranche d'ancienneté");
    v.field("married_multiplier", p.married_multiplier, "multiplicateur du risque de séparation à partir du mariage");
    v.field("marriage_annual_rates", p.marriage_annual_rates,
            "risque annuel de mariage (ou de pacs) d'un couple non marié, par tranche d'ancienneté");
}
template <class V>
constexpr void describe(V& v, MatchingParams& p) {
    v.field("age_cuts", p.age_cuts, "coupures d'âge du risque d'entrée en recherche");
    v.field("entry_annual_rates", p.entry_annual_rates,
            "risque annuel d'entrée en recherche, par sexe (Male, Female) et tranche d'âge");
    v.field("repartner_multiplier", p.repartner_multiplier, "multiplicateur du risque d'entrée après une union");
    v.field("p_same_sex", p.p_same_sex, "probabilité de chercher un partenaire de même sexe");
    v.field("max_age_gap", p.max_age_gap, "écart d'âge maximal d'une paire");
    v.field("diploma_weight", p.diploma_weight, "score : années d'écart d'âge équivalentes à un niveau de diplôme");
    v.field("noise_weight", p.noise_weight, "score : amplitude du bruit propre à la paire, en années d'écart d'âge");
}
template <class V>
constexpr void describe(V& v, HouseholdParams& p) {
    v.field("leave_home_age", p.leave_home_age, "âge de départ du foyer, uniforme sur [min, max]");
    v.field("p_custody_mother", p.p_custody_mother,
            "probabilité que la mère garde le logement et les enfants communs à la séparation");
    v.field("p_raised_by_ex", p.p_raised_by_ex, "probabilité qu'un enfant mineur soit élevé aussi par l'ex-parent");
}
template <class V>
constexpr void describe(V& v, ImmigrationParams& p) {
    v.omit(p.flux, "calculé au chargement depuis [immigration].file");
    v.omit(p.situation, "calculée au chargement depuis [legislation].demographie");
    v.field("diplomes", p.diplomes, "poids de None, Secondary, Higher parmi les entrants adultes");
    v.field("age_diplome", p.age_diplome, "âge à partir duquel ces poids valent ; avant, ceux de la génération");
    v.field("age_fin_etudes", p.age_fin_etudes, "âge à partir duquel un arrivant a fini ses études");
    v.field("part_en_emploi", p.part_en_emploi,
            "part en emploi privé le jour de l'arrivée, études finies, par sexe (Male, Female) ; les autres sont inactifs");
    v.field("age_emploi_max", p.age_emploi_max, "âge à partir duquel personne n'arrive en emploi");
    v.field("age_parent", p.age_parent, "âge, à la naissance d'un mineur arrivé, de son parent arrivé avec lui");
    v.field("age_hote", p.age_hote, "âge de l'habitant qui héberge un mineur arrivé sans parent, [min, max[");
}
template <class V>
constexpr void describe(V& v, QuotiteRange& r) {
    v.field("min", r.min, "centièmes d'un temps complet");
    v.field("max", r.max, "centièmes d'un temps complet");
}
template <class V>
constexpr void describe(V& v, CumulEmploiParams& p) {
    v.field("age_cuts", p.age_cuts, "coupures d'âge des deux risques");
    v.field("reprise_annual_rates", p.reprise_annual_rates,
            "risque annuel qu'un retraité reprenne un emploi privé, par tranche d'âge");
    v.field("anciennete_cuts", p.anciennete_cuts, "coupures d'ancienneté du départ, années");
    v.field("anciennete_multiplier", p.anciennete_multiplier,
            "multiplicateur du risque de reprise, par tranche d'ancienneté du départ");
    v.field("diploma_multiplier", p.diploma_multiplier, "multiplicateur du risque de reprise, par diplôme");
    v.field("arret_annual_rates", p.arret_annual_rates, "risque annuel de quitter cet emploi, par tranche d'âge");
    v.field("p_temps_partiel", p.p_temps_partiel, "probabilité que cet emploi soit à temps partiel");
    v.field("quotite_partielle", p.quotite_partielle, "quotité d'un temps partiel, uniforme sur [min, max]");
}
template <class V>
constexpr void describe(V& v, HasardCaleParams& p) {
    v.field("age_certain", p.age_certain, "âge auquel le départ est certain");
    v.field("decote_cuts", p.decote_cuts, "bornes des classes de trimestres de décote (incluses)");
    v.field("risque_decote", p.risque_decote, "risque mensuel avec décote, par classe");
    v.field("risque_taux_plein", p.risque_taux_plein, "risque mensuel au taux plein, sans surcote");
    v.field("risque_surcote", p.risque_surcote, "risque mensuel avec au moins un trimestre de surcote");
    v.field("age_cuts", p.age_cuts, "bornes des classes d'âge");
    v.field("age_multiplier", p.age_multiplier, "multiplicateur du risque, par classe d'âge");
}
template <class V>
constexpr void describe(V& v, DepartsPassesParams& p) {
    v.field("hommes", p.hommes, "risque mensuel de départ des hommes, quand le droit est ouvert");
    v.field("femmes", p.femmes, "risque mensuel de départ des femmes, quand le droit est ouvert");
    v.field("emploi_de_retraite_depuis", p.emploi_de_retraite_depuis,
            "première année où un retraité du passé peut reprendre un emploi");
}
template <class V>
constexpr void describe(V& v, RetraiteProgressiveParams& p) {
    v.field("propension", p.propension, "probabilité d'être disposé à une retraite progressive, par sexe (Male, Female)");
    v.field("quotite", p.quotite, "quotité du temps partiel, uniforme sur [min, max]");
}
template <class V>
constexpr void describe(V& v, ValeurOptionParams& p) {
    v.field("age_limite", p.age_limite, "dernier âge de départ envisagé ; le départ y est certain");
    v.field("preference_mediane", p.preference_mediane,
            "préférence pour le loisir à 60 ans, par sexe (Male, Female) : médiane");
    v.field("preference_premier_centile", p.preference_premier_centile, "la même : premier centile");
    v.field("hausse_preference", p.hausse_preference, "hausse de cette préférence par année d'âge");
    v.field("escompte", p.escompte, "dépréciation annuelle du futur");
    v.field("aversion", p.aversion, "aversion au risque, dans [0, 1[");
    v.field("part_nette_salaire", p.part_nette_salaire, "part nette d'un salaire brut");
    v.field("part_nette_pension", p.part_nette_pension, "part nette d'une pension brute");
    v.field("allocation_chomage", p.allocation_chomage,
            "allocation nette d'un chômeur indemnisé, en part du salaire brut qu'elle remplace");
}
template <class V>
constexpr void describe(V& v, DepartureParams& p) {
    v.field("module", p.module, "module de départ : taux_plein, hasard_cale ou valeur_option");
    v.field("age_examen", p.age_examen, "âge à partir duquel on cherche une date de départ (filtre de coût)");
    v.field("hasard", p.hasard, "module hasard_cale : risque mensuel de départ");
    v.field("valeur", p.valeur, "module valeur_option : préférences et revenus nets");
    v.field("passes", p.passes, "départs d'avant T0, quel que soit le module");
    v.field("progressive", p.progressive, "retraite progressive : propension et quotité, communes à tous les modules");
}
template <class V>
constexpr void describe(V& v, ThetaBounds& p) {
    v.field("min", p.min, "θ minimal");
    v.field("max", p.max, "θ maximal");
}
template <class V>
constexpr void describe(V& v, EngineParams& p) {
    v.field("history_start_age", p.history_start_age, "âge d'entrée dans l'historique d'épisodes");
    v.field("mortality", p.mortality, "mortalité");
    v.field("diplomes", p.diplomes, "diplôme, par sexe et génération, dès la population initiale");
    v.field("labour", p.labour, "marché du travail, dès les carrières passées");
    v.field("sorties_seniors", p.sorties_seniors, "sorties d'emploi des seniors, à partir de T0 seulement");
    v.field("salaire", p.salaire, "salaires, dès les carrières passées");
    v.field("fertility", p.fertility, "fécondité");
    v.field("unions", p.unions, "vie des unions : séparation et mariage");
    v.field("matching", p.matching, "formation des unions : entrée en recherche et score des paires");
    v.field("households", p.households, "ménages : départ des enfants, garde après une séparation");
    v.field("immigration", p.immigration, "immigration nette : qui arrive ; le volume vient de la section [immigration]");
    v.field("cumul_emploi", p.cumul_emploi, "emploi des retraités : reprise, arrêt, quotité");
    v.omit(p.alignment, "section [alignment]");
    v.omit(p.departure, "section [departure]");
}

template <class V>
constexpr void describe(V& v, CalageParams& p) {
    v.field("marges", p.marges, "familles de marges à tenir (vide : ni calage, ni duplication)");
    v.field("personnes", p.personnes, "personnes vivantes visées à T0 (0 : autant que la population générée)");
    v.field("rapport_min", p.rapport_min, "rapport minimal entre le poids d'un foyer et le poids de départ, dans [0, 1[");
    v.field("rapport_max", p.rapport_max, "rapport maximal, supérieur à 1");
}

}  // namespace microsim

namespace microsim::legislation {

template <class V>
constexpr void describe(V& v, ReformeRg& p) {
    v.field("heures_smic_par_trimestre", p.heures_smic_par_trimestre, "heures de SMIC par trimestre (R. 351-9 : 150)");
    v.field("jours_chomage_par_trimestre", p.jours_chomage_par_trimestre, "jours de chômage indemnisé par trimestre (R. 351-12 : 50)");
    v.field("trimestres_max_par_annee", p.trimestres_max_par_annee, "trimestres validés au plus par année (4)");
    v.field("trimestres_maternite", p.trimestres_maternite, "trimestres de maternité par enfant (L. 351-4 : 4)");
    v.field("trimestres_education", p.trimestres_education, "trimestres d'éducation par enfant (L. 351-4 : 4)");
    v.field("decalage_age_ouverture_droits", p.decalage_age_ouverture_droits, "mois ajoutés à l'âge d'ouverture des droits");
    v.field("decalage_aod_nes_a_partir_du", p.decalage_aod_nes_a_partir_du,
            "décalage de l'âge d'ouverture : assurés nés à compter de cette date (absente : toutes les générations)");
    v.field("decalage_aod_effet_a_partir_du", p.decalage_aod_effet_a_partir_du,
            "décalage de l'âge d'ouverture : pensions prenant effet à compter de cette date, un 1er janvier, "
            "après T0 (obligatoire avec le décalage)");
    v.field("decalage_duree_requise", p.decalage_duree_requise, "trimestres ajoutés à la durée requise");
    v.field("decalage_duree_effet_a_partir_du", p.decalage_duree_effet_a_partir_du,
            "décalage de la durée requise : pensions prenant effet à compter de cette date, un 1er janvier, "
            "après T0 (obligatoire avec le décalage)");
    v.field("age_annulation_decote", p.age_annulation_decote, "âge d'annulation de la décote, en mois (67 ans = 804)");
    v.field("taux_plein", p.taux_plein, "taux plein, cent-millièmes (50 % = 50000)");
    v.field("coefficient_minoration_par_trimestre", p.coefficient_minoration_par_trimestre, "décote par trimestre, cent-millièmes (1,25 % = 1250 ; davantage pour les générations nées avant 1953)");
    v.field("taux_surcote_par_trimestre", p.taux_surcote_par_trimestre, "surcote par trimestre accompli depuis 2009, cent-millièmes (1,25 % = 1250)");
    v.field("age_ouverture_surcote_parentale", p.age_ouverture_surcote_parentale,
            "surcote parentale : âge d'ouverture des droits minimal (63 ans = 756 mois)");
    v.field("anticipation_surcote_parentale", p.anticipation_surcote_parentale,
            "surcote parentale : avance du début de la surcote sur l'âge d'ouverture (12 mois)");
    v.field("nombre_enfants_majoration_pension", p.nombre_enfants_majoration_pension,
            "enfants eus ouvrant la majoration de pension (3)");
    v.field("taux_majoration_enfants", p.taux_majoration_enfants,
            "majoration de pension pour enfants, cent-millièmes (10 % = 10000)");
    v.field("taux_maximum_pension", p.taux_maximum_pension, "maximum de la pension avant surcote, en part du plafond de la sécurité sociale, cent-millièmes (50 % = 50000)");
    v.field("nombre_annees_sam", p.nombre_annees_sam, "années du salaire annuel moyen (25 ; de 10 à 24 pour les générations nées avant 1948)");
    v.field("reduction_annees_sam_un_enfant", p.reduction_annees_sam_un_enfant,
            "années retranchées du salaire annuel moyen pour un enfant donnant une majoration de durée, "
            "effet à compter du 1/9/2026 (1)");
    v.field("reduction_annees_sam_plusieurs_enfants", p.reduction_annees_sam_plusieurs_enfants,
            "années retranchées pour deux enfants ou plus (2)");
    v.field("reversion_effet_a_partir_du", p.reversion_effet_a_partir_du,
            "leviers de la réversion : réversions prenant effet à compter de cette date, un 1er janvier, "
            "après T0 (obligatoire avec l'un d'eux)");
    v.field("plafond_ressources_reversion", p.plafond_ressources_reversion, "réversion : condition de ressources");
    v.field("taux_reversion", p.taux_reversion, "taux de réversion, cent-millièmes (54 % = 54000)");
    v.field("age_reversion", p.age_reversion, "réversion : âge minimal, en mois (55 ans = 660)");
    v.field("heures_smic_plafond_reversion", p.heures_smic_plafond_reversion,
            "réversion : plafond annuel de ressources d'une personne seule, en heures de SMIC (2080)");
    v.field("coefficient_menage_reversion", p.coefficient_menage_reversion,
            "réversion : plafond d'un ménage, en part de celui d'une personne seule, cent-millièmes (1,6 = 160000)");
    v.field("abattement_activite_reversion", p.abattement_activite_reversion,
            "réversion : abattement sur les revenus d'activité dès 55 ans, cent-millièmes (30 % = 30000)");
    v.field("taux_majoration_reversion", p.taux_majoration_reversion,
            "réversion : majoration à l'âge du taux plein automatique, cent-millièmes (11,1 % = 11100)");
    v.field("minimum_effet_a_partir_du", p.minimum_effet_a_partir_du,
            "leviers du minimum contributif : pensions prenant effet à compter de cette date, un 1er janvier, "
            "après T0 (obligatoire avec l'un d'eux)");
    v.field("coefficient_minimum_simple", p.coefficient_minimum_simple,
            "minimum contributif : multiplie le montant simple, cent-millièmes (inchangé = 100000)");
    v.field("coefficient_minimum_majore", p.coefficient_minimum_majore,
            "minimum contributif : multiplie le montant majoré, cent-millièmes (inchangé = 100000)");
    v.field("seuil_minimum_majore", p.seuil_minimum_majore,
            "minimum contributif : trimestres cotisés ouvrant le montant majoré (D. 351-2-2 : 120)");
    v.field("coefficient_plafond_minimum", p.coefficient_plafond_minimum,
            "minimum contributif : multiplie le plafond des pensions personnelles, cent-millièmes (inchangé = 100000)");
    v.field("sous_indexation", p.sous_indexation, "points retranchés au coefficient de revalorisation, cent-millièmes");
}

template <class V>
constexpr void describe(V& v, ReformeAgircArrco& p) {
    v.field("effet_a_partir_du", p.effet_a_partir_du,
            "date d'effet de tous les leviers ci-dessous, un 1er janvier, après T0 (obligatoire avec l'un d'eux)");
    v.field("taux_tranche_1", p.taux_tranche_1,
            "taux de calcul des points jusqu'au plafond de la sécurité sociale, cent-millièmes (6,20 % = 6200)");
    v.field("taux_tranche_2", p.taux_tranche_2,
            "taux de calcul des points de un à huit plafonds, cent-millièmes (17 % = 17000)");
    v.field("coefficient_valeur_achat", p.coefficient_valeur_achat,
            "multiplie la valeur d'achat du point, cent-millièmes (inchangée = 100000)");
    v.field("coefficient_valeur_service", p.coefficient_valeur_service,
            "multiplie la valeur de service du point, pensions en cours comprises, cent-millièmes (inchangée = 100000)");
    v.field("sous_indexation", p.sous_indexation,
            "points retranchés chaque année à l'évolution de la valeur de service, cent-millièmes");
}

template <class V>
constexpr void describe(V& v, ReformeAspa& p) {
    v.field("effet_a_partir_du", p.effet_a_partir_du,
            "date d'effet de tous les leviers ci-dessous, un 1er janvier, après T0 (obligatoire avec l'un d'eux)");
    v.field("coefficient_montant_seul", p.coefficient_montant_seul,
            "multiplie le montant et le plafond d'une personne seule, cent-millièmes (inchangés = 100000)");
    v.field("coefficient_montant_couple", p.coefficient_montant_couple,
            "multiplie le montant et le plafond d'un couple, cent-millièmes (inchangés = 100000)");
    v.field("age", p.age, "âge d'ouverture, en mois (65 ans = 780 ; au moins 720)");
    v.field("age_carriere_longue", p.age_carriere_longue,
            "âge d'ouverture après une retraite anticipée pour carrière longue, en mois (62 ans = 744 ; au moins 720)");
}

template <class V>
constexpr void describe(V& v, ReformeFp& p) {
    v.field("effet_a_partir_du", p.effet_a_partir_du,
            "date d'effet du levier ci-dessous : pensions publiques prenant effet à compter de cette date, un 1er "
            "janvier, après T0 (obligatoire avec lui)");
    v.field("annees_traitement_reference", p.annees_traitement_reference,
            "traitement de référence : moyenne de ce nombre de meilleures années, au lieu du dernier traitement "
            "(1 à 100)");
}

template <class V>
constexpr void describe(V& v, ReformeCumul& p) {
    v.field("date_application", p.date_application,
            "nouvelles règles : assurés dont la première pension de base prend effet à compter de cette date, un 1er "
            "janvier, au plus tôt celui de 2027 (en vigueur : 2027-01-01 ; une date lointaine les écarte)");
    v.field("coefficient_seuil", p.coefficient_seuil,
            "nouvelles règles : multiplie le seuil annuel de revenus, cent-millièmes (inchangé = 100000)");
    v.field("part_avant_age_legal", p.part_avant_age_legal,
            "nouvelles règles, avant l'âge légal : part du revenu retenue sur les pensions, cent-millièmes (100 % = "
            "100000)");
    v.field("part_apres_age_legal", p.part_apres_age_legal,
            "nouvelles règles, de l'âge légal au cumul intégral : part retenue du revenu au-delà du seuil, "
            "cent-millièmes (50 % = 50000)");
}

template <class V>
constexpr void describe(V& v, AvpfParams& p) {
    v.field("affiliation", p.affiliation,
            "qui relève de l'assurance vieillesse des parents au foyer, avant T0 et ensuite : personne (aucune), ou "
            "des parents selon leurs enfants et leur emploi (imputee)");
    v.field("part_meres_avant_1978", p.part_meres_avant_1978,
            "part affiliée des mères éligibles, de juillet 1972 à 1977, cent-millièmes");
    v.field("part_jeune_enfant", p.part_jeune_enfant,
            "part affiliée des mères éligibles d'un enfant de moins de trois ans, depuis 1978, cent-millièmes");
    v.field("part_famille_nombreuse", p.part_famille_nombreuse,
            "part affiliée des mères éligibles d'au moins trois enfants, depuis 1978, cent-millièmes");
    v.field("part_peres", p.part_peres, "part affiliée des pères éligibles, depuis 1985, cent-millièmes");
}

template <class V>
constexpr void describe(V& v, NonRecoursAspaParams& p) {
    v.field("coefficient", p.coefficient,
            "multiplie les taux ci-dessous, cent-millièmes (taux publiés = 100000) ; 0 : chacun demande l'allocation");
    v.field("personnes_seules", p.personnes_seules,
            "taux de non-recours par tranche de 100 € du montant mensuel dû, en euros de 2016 (moins de 100 €, …, "
            "700 € et plus), cent-millièmes");
    v.field("couples", p.couples, "de même, pour chaque membre d'un couple (hypothèse : aucun taux publié)");
}

}  // namespace microsim::legislation

namespace microsim::scenario {

template <class V>
constexpr void describe(V& v, RunSection& s) {
    v.field("seed", s.seed, "graine (32 bits)");
    v.field("households", s.households, "taille de population : foyers d'origine (≈ 2,3 personnes vivantes chacun)");
    v.field("replications", s.replications, "nombre de réplications (flux aléatoires indépendants)");
    v.field("last_year", s.last_year, "dernière année simulée, incluse (la première est synthetic.t0)");
}
template <class V>
constexpr void describe(V& v, LegislationSection& s) {
    v.field("backend", s.backend,
            "backend législatif : catala (référence) ou native (liquidation native, mêmes résultats)");
    v.field("baremes", s.baremes, "dossier des barèmes publiés (legislation/baremes), obligatoire");
    v.field("hypotheses_macro", s.hypotheses_macro, "hypothèses macroéconomiques (CSV), obligatoire");
    v.field("fonction_publique", s.fonction_publique, "parts des versants et des primes (CSV), obligatoire");
    v.field("carriere_longue", s.carriere_longue, "âges de départ pour carrière longue (CSV), obligatoire");
    v.field("duree_requise_avant_2023", s.duree_requise_avant_2023,
            "durée requise des pensions prenant effet avant le 1er septembre 2023 (CSV), obligatoire");
    v.field("cumul_emploi_retraite", s.cumul_emploi_retraite,
            "seuils et dates du cumul d'un emploi et d'une retraite (CSV), obligatoire");
    v.field("retraite_progressive", s.retraite_progressive,
            "conditions de la retraite progressive (CSV), obligatoire");
    v.field("taux_emploi", s.taux_emploi, "taux d'emploi observés, par sexe et âge (CSV), obligatoire");
    v.field("demographie", s.demographie,
            "dossier de la mortalité, de la fécondité et de la situation conjugale (CSV), obligatoire");
    v.field("reforme_rg", s.reforme_rg, "variables contexte du régime général ; absente : droit en vigueur");
    v.field("reforme_agirc_arrco", s.reforme_agirc_arrco,
            "variables contexte de l'Agirc-Arrco ; absente : droit en vigueur");
    v.field("reforme_aspa", s.reforme_aspa, "variables contexte de l'ASPA ; absente : droit en vigueur");
    v.field("reforme_fp", s.reforme_fp,
            "variables contexte propres à la pension publique ; absente : droit en vigueur");
    v.field("reforme_cumul", s.reforme_cumul,
            "variables contexte du cumul d'un emploi et d'une retraite ; absente : droit en vigueur");
    v.field("date_annonce", s.date_annonce,
            "jour où les réformes du scénario sont annoncées (module valeur_option) ; absente : connues d'avance");
    v.field("avpf", s.avpf, "imputation de l'assurance vieillesse des parents au foyer (L. 381-1 CSS)");
    v.field("non_recours_aspa", s.non_recours_aspa, "non-recours à l'ASPA : qui y a droit et ne la demande pas");
}
template <class V>
constexpr void describe(V& v, AlignmentSection& s) {
    v.field("source", s.source, "origine des cibles");
    v.field("file", s.file, "fichier des cibles (CSV), si source = \"file\"");
    v.field("theta", s.theta, "bornes du multiplicateur d'alignement");
}
template <class V>
constexpr void describe(V& v, ImmigrationSection& s) {
    v.field("source", s.source, "origine du volume : aucune immigration (none), ou fichier (file)");
    v.field("file", s.file, "population et solde migratoire de l'Insee (CSV), si source = \"file\"");
}
template <class V>
constexpr void describe(V& v, CalageSection& s) {
    v.flatten(s.params);
    v.field("population", s.population, "population de l'Insee au 1er janvier (CSV), obligatoire avec des marges");
    v.field("moments", s.moments, "moments publiés (CSV), obligatoire avec des marges");
}
template <class V>
constexpr void describe(V& v, ChecksSection& s) {
    v.field("alignment", s.alignment, "cellule impossible : signalée (report) ou erreur (fail)");
    v.field("validate_each_year", s.validate_each_year, "validate après chaque année (auto : en Debug)");
    v.field("audit", s.audit, "recalcul des droits et pensions de l'année");
}
template <class V>
constexpr void describe(V& v, OutputSection& s) {
    v.field("panel", s.panel, "tables du panel individuel (vide : pas de panel)");
    v.field("compression", s.compression, "compression Parquet");
    v.field("row_group_rows", s.row_group_rows, "lignes par groupe de lignes Parquet");
}
template <class V>
constexpr void describe(V& v, Scenario& s) {
    v.field("name", s.name, "nom ([a-z0-9_-]), préfixe du dossier d'exécution, obligatoire");
    v.field("run", s.run, "exécution");
    v.field("departure", s.departure, "départ à la retraite");
    v.field("legislation", s.legislation, "législation");
    v.field("alignment", s.alignment, "alignement démographique");
    v.field("immigration", s.immigration, "immigration nette");
    v.field("calage", s.calage, "calage de la population de départ sur des marges publiées, puis duplication des foyers");
    v.field("checks", s.checks, "contrôles pendant la simulation");
    v.field("output", s.output, "sorties");
    v.field("synthetic", s.synthetic, "population synthétique initiale");
    v.field("engine", s.engine, "moteur temporel");
}

}  // namespace microsim::scenario

namespace microsim::scenario::detail {

/// Visiteur de comptage : un membre par appel.
struct FieldCounter {
    std::size_t n = 0;
    template <class T>
    constexpr void field(std::string_view, T&, std::string_view) {
        ++n;
    }
    template <class T>
    constexpr void flatten(T&) {
        ++n;
    }
    template <class T>
    constexpr void omit(T&, std::string_view) {
        ++n;
    }
};

template <class T>
inline constexpr bool kIsOptional = false;
template <class T>
inline constexpr bool kIsOptional<std::optional<T>> = true;

/// Convertible en tout type de membre, sauf std::optional (initialisé par son
/// constructeur convertissant, sinon l'initialisation serait ambiguë).
/// Utilisé seulement dans des expressions non évaluées (requires) : le corps
/// n'existe que pour Clang, qui refuse une fonction inline utilisée sans
/// définition (-Wundefined-inline).
struct AnyInit {
    template <class T>
        requires(!kIsOptional<T>)
    [[noreturn]] operator T() const {  // NOLINT(google-explicit-constructor)
        std::unreachable();
    }
};

template <class T, class... A>
consteval std::size_t aggregate_field_count() {
    if constexpr (sizeof...(A) < 64 && requires { T{A{}..., AnyInit{}}; }) {
        return aggregate_field_count<T, A..., AnyInit>();
    } else {
        return sizeof...(A);
    }
}

}  // namespace microsim::scenario::detail

namespace microsim::scenario {

/// Structure dotée d'un descripteur.
template <class T>
concept Described = requires(detail::FieldCounter& c, T& t) { describe(c, t); };

template <Described T>
consteval std::size_t described_field_count() {
    T t{};
    detail::FieldCounter c;
    describe(c, t);
    return c.n;
}

/// Vrai si le descripteur mentionne autant de membres que l'agrégat en a.
template <Described T>
consteval bool fully_described() {
    return described_field_count<T>() == detail::aggregate_field_count<T>();
}

}  // namespace microsim::scenario
