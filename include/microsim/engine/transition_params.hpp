#pragma once

// Paramètres du moteur temporel (tâche 6) : mortalité, marché du travail, salaires
// à l'entrée en emploi, fécondité, vie des unions (J2, tâche 3).
//
// Phase 1 : valeurs arbitraires, sans réalisme statistique (SPEC.md § 4.3). Les
// initialiseurs de membres forment le jeu par défaut ; check_params() vérifie la
// cohérence et l'inclusion dans ValidationBounds, ce qui rend la simulation
// valide par construction. Tous les risques sont annuels (convertis par jour
// dans engine/hazard.hpp).

#include "microsim/engine/alignment.hpp"
#include "microsim/population/enums.hpp"
#include "microsim/population/synthetic_params.hpp"
#include "microsim/population/validate.hpp"
#include "microsim/types.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <string_view>

namespace microsim {

struct MortalityParams {
    /// Loi de Gompertz : risque annuel a · exp(b · âge), âge en années révolues.
    std::array<double, 2> gompertz_a{5e-5, 3e-5};  // Male, Female
    double gompertz_b = 0.095;
    /// Âge ω : décès certain au ω-ième anniversaire (risque infini). <= max_age.
    std::chrono::years omega{115};

    [[nodiscard]] double annual_rate(Sex s, int age) const noexcept {
        const double a = gompertz_a[s == Sex::Male ? 0U : 1U];
        return a * std::exp(gompertz_b * static_cast<double>(age));
    }
};

/// Une ligne par état d'origine, une colonne par état de destination (indices
/// career_index, synthetic_params.hpp). La retraite est hors matrice : on n'en revient pas par ce marché.
using RateMatrix = std::array<TransitionRow, kCareerStateCount>;

struct LabourParams {
    /// Risque annuel de base de l'état i vers l'état j. La diagonale est un
    /// changement d'emploi (nouvel épisode, nouveau salaire) : nulle hors emploi.
    /// Le chômage indemnisé ne suit qu'un emploi (colonne nulle hors emploi).
    RateMatrix annual_rates{{
        // Priv  FpSed  FpAct  UnCmp  UnUnc  Sick   Stud   Inact
        {0.080, 0.010, 0.005, 0.080, 0.020, 0.030, 0.005, 0.030},  // EmploymentPrivate
        {0.020, 0.030, 0.005, 0.010, 0.005, 0.030, 0.000, 0.010},  // EmploymentFpSedentaire
        {0.020, 0.010, 0.030, 0.010, 0.005, 0.040, 0.000, 0.010},  // EmploymentFpActive
        {0.900, 0.100, 0.050, 0.000, 0.050, 0.050, 0.030, 0.050},  // UnemploymentCompensated
        {0.600, 0.060, 0.030, 0.000, 0.000, 0.050, 0.030, 0.200},  // UnemploymentUncompensated
        {0.500, 0.100, 0.050, 0.000, 0.150, 0.000, 0.000, 0.300},  // SicknessDisability
        {0.350, 0.080, 0.030, 0.000, 0.100, 0.000, 0.000, 0.050},  // Studies
        {0.150, 0.030, 0.010, 0.000, 0.080, 0.030, 0.020, 0.000},  // Inactivity
    }};

    /// Multiplicateur par tranche d'âge : [.., cut0), [cut0, cut1), [cut1, cut2), [cut2, ..).
    std::array<int, 3> age_cuts{25, 50, 60};
    std::array<double, 4> age_multiplier{1.3, 1.0, 0.8, 0.6};

    /// Seuil d'ancienneté dans l'état d'origine (0 : aucun) et multiplicateur par
    /// destination au-delà. Par défaut : fin d'indemnisation du chômage à 730 jours
    /// (EAD-002), le passage au chômage non indemnisé devient 20 fois plus probable.
    std::array<std::chrono::days, kCareerStateCount> duration_threshold{
        std::chrono::days{0}, std::chrono::days{0}, std::chrono::days{0}, std::chrono::days{730},
        std::chrono::days{0}, std::chrono::days{0}, std::chrono::days{0}, std::chrono::days{0}};
    RateMatrix after_threshold{{
        {1, 1, 1, 1, 1, 1, 1, 1},
        {1, 1, 1, 1, 1, 1, 1, 1},
        {1, 1, 1, 1, 1, 1, 1, 1},
        {1, 1, 1, 1, 20, 1, 1, 1},
        {1, 1, 1, 1, 1, 1, 1, 1},
        {1, 1, 1, 1, 1, 1, 1, 1},
        {1, 1, 1, 1, 1, 1, 1, 1},
        {1, 1, 1, 1, 1, 1, 1, 1},
    }};

    /// Âge minimal de sortie des études, par diplôme (None, Secondary, Higher).
    std::array<int, 3> studies_min_exit_age{16, 18, 21};

    /// Salaire annuel tiré à l'entrée en emploi, uniforme, par diplôme.
    std::array<CentsRange, 3> annual_wage{{{Cents{1'200'000}, Cents{3'000'000}},
                                           {Cents{1'500'000}, Cents{4'500'000}},
                                           {Cents{2'500'000}, Cents{9'000'000}}}};

    /// Risque annuel de i vers j, à l'âge et à l'ancienneté donnés (hors multiplicateur d'alignement).
    [[nodiscard]] double annual_rate(EpisodeState from, EpisodeState to, Diploma diploma, int age,
                                     bool after_duration_threshold) const noexcept {
        const std::size_t i = career_index(from);
        const std::size_t j = career_index(to);
        if (from == EpisodeState::Studies &&
            age < studies_min_exit_age[static_cast<std::size_t>(diploma)]) {
            return 0.0;
        }
        std::size_t band = 0;
        while (band < age_cuts.size() && age >= age_cuts[band]) {
            ++band;
        }
        double r = annual_rates[i][j] * age_multiplier[band];
        if (after_duration_threshold) {
            r *= after_threshold[i][j];
        }
        return r;
    }
};

struct FertilityParams {
    /// Âges féconds [min, max) : dans les bornes d'écart parent-enfant.
    YearRange ages{std::chrono::years{15}, std::chrono::years{45}};
    double annual_rate = 0.065;
    /// Multiplicateurs du risque selon la vie en couple le jour même (union en
    /// cours ou non). Avec une femme sur deux en couple, le risque moyen reste
    /// proche de annual_rate.
    double in_union_multiplier = 1.6;
    double single_multiplier = 0.3;
    /// Délai minimal entre deux accouchements ; >= 183 jours, d'où au plus deux par an.
    std::chrono::days min_gap{274};
    double p_twins = 0.015;
    double p_female = 0.488;
    std::array<double, 3> diploma_weights{0.30, 0.45, 0.25};  // None, Secondary, Higher

    [[nodiscard]] double annual_rate_at(int age, bool in_union) const noexcept {
        return age >= ages.min.count() && age < ages.max.count()
                   ? annual_rate * (in_union ? in_union_multiplier : single_multiplier)
                   : 0.0;
    }
};

/// Vie des unions en cours (engine/matrimonial.hpp).
struct UnionParams {
    static constexpr std::size_t kCuts = 3;

    /// Coupures d'ancienneté de l'union (depuis unions::Start), croissantes et > 0.
    std::array<std::chrono::years, kCuts> seniority_cuts{std::chrono::years{5}, std::chrono::years{15},
                                                         std::chrono::years{30}};
    /// Risque annuel de séparation d'un couple non marié, par tranche
    /// d'ancienneté : [0, cut0), [cut0, cut1), [cut1, cut2), [cut2, ..).
    std::array<double, kCuts + 1> separation_annual_rates{0.060, 0.040, 0.020, 0.005};
    /// Multiplicateur du risque de séparation à partir du mariage.
    double married_multiplier = 0.5;
    /// Risque annuel de mariage d'un couple non marié.
    double marriage_annual_rate = 0.040;

    [[nodiscard]] double separation_annual_rate(std::size_t band, bool married) const noexcept {
        return separation_annual_rates[band] * (married ? married_multiplier : 1.0);
    }
};

/// Formation des unions : entrée en recherche et score des paires (engine/matching.hpp).
struct MatchingParams {
    static constexpr std::size_t kAgeCuts = 4;

    /// Coupures d'âge du risque d'entrée en recherche, strictement croissantes.
    std::array<std::chrono::years, kAgeCuts> age_cuts{std::chrono::years{25}, std::chrono::years{35},
                                                      std::chrono::years{50}, std::chrono::years{65}};
    /// Risque annuel d'entrée en recherche d'une personne majeure sans union, par
    /// sexe (Male, Female) et tranche d'âge : [majorité, cut0), …, [cut3, ..).
    std::array<std::array<double, kAgeCuts + 1>, 2> entry_annual_rates{{{0.10, 0.20, 0.12, 0.05, 0.02},
                                                                        {0.14, 0.20, 0.10, 0.04, 0.01}}};
    /// Multiplicateur du risque d'entrée après au moins une union.
    double repartner_multiplier = 0.8;
    /// Probabilité, tirée à l'entrée en recherche, de chercher un partenaire de même sexe.
    double p_same_sex = 0.03;
    /// Écart d'âge maximal d'une paire : borne aussi le coût de la recherche.
    std::chrono::years max_age_gap{15};
    /// Score d'une paire, en années d'écart d'âge équivalentes : écart d'âge
    /// + diploma_weight × écart de diplôme (0 à 2) + noise_weight × uniforme.
    double diploma_weight = 3.0;
    double noise_weight = 10.0;

    [[nodiscard]] double entry_annual_rate(Sex s, std::size_t band, bool past_union) const noexcept {
        return entry_annual_rates[s == Sex::Male ? 0U : 1U][band] * (past_union ? repartner_multiplier : 1.0);
    }
};

/// Ménages et éducation des enfants (engine/households.hpp).
struct HouseholdParams {
    /// Âge de départ du foyer, uniforme sur [min, max] en années entières : même
    /// loi que SyntheticParams::Children::leave_home_age. Le minimum est au moins la majorité.
    YearRange leave_home_age{std::chrono::years{18}, std::chrono::years{28}};
    /// Séparation d'un couple de sexes différents : probabilité que la mère garde
    /// le logement et les enfants communs.
    double p_custody_mother = 0.8;
    /// Probabilité qu'un enfant mineur à la séparation soit élevé par l'ex-parent
    /// aussi : même sens que SyntheticParams::Children::p_raised_by_ex.
    double p_raised_by_ex = 0.5;
};

/// Quotités possibles d'un temps partiel, bornes incluses.
struct QuotiteRange {
    Quotite min;
    Quotite max;
};

/// Quotité uniforme en points entiers de `q`, bornes comprises. `u` dans [0, 1).
[[nodiscard]] constexpr Quotite quotite_uniforme(const QuotiteRange& q, double u) noexcept {
    const std::int32_t span = (q.max - q.min).value() + 1;
    const auto drawn = static_cast<std::int32_t>(u * static_cast<double>(span));
    return q.min + Quotite{std::min(drawn, span - 1)};
}

/// Emploi après le départ (engine/transitions.hpp) : un retraité reprend un emploi privé, puis le
/// quitte. Risques exogènes : ils ne dépendent ni de la pension, ni des règles de cumul (EAD-058).
/// Valeurs arbitraires en phase 1, choisies pour approcher la part de cumulants par âge que publie
/// la DREES (docs/plan-J4-bis.md) ; à caler en J5.
struct CumulEmploiParams {
    static constexpr std::size_t kAgeCuts = 3;
    static constexpr std::size_t kAncienneteCuts = 2;

    /// Coupures d'âge des deux risques, strictement croissantes.
    std::array<std::chrono::years, kAgeCuts> age_cuts{std::chrono::years{65}, std::chrono::years{70},
                                                      std::chrono::years{75}};
    /// Risque annuel de reprise d'un emploi, par tranche d'âge : [.., cut0), …, [cut2, ..).
    std::array<double, kAgeCuts + 1> reprise_annual_rates{0.060, 0.032, 0.024, 0.005};
    /// Coupures d'ancienneté du départ, strictement croissantes, et multiplicateur du risque de
    /// reprise par tranche.
    std::array<std::chrono::years, kAncienneteCuts> anciennete_cuts{std::chrono::years{1}, std::chrono::years{5}};
    std::array<double, kAncienneteCuts + 1> anciennete_multiplier{3.0, 1.0, 0.4};
    /// Multiplicateur du risque de reprise par diplôme (None, Secondary, Higher).
    std::array<double, 3> diploma_multiplier{0.8, 0.9, 1.4};
    /// Risque annuel de quitter cet emploi, par tranche d'âge.
    std::array<double, kAgeCuts + 1> arret_annual_rates{0.35, 0.38, 0.42, 0.45};
    /// Probabilité que l'emploi soit à temps partiel, et sa quotité, uniforme en points entiers.
    double p_temps_partiel = 0.70;
    QuotiteRange quotite_partielle{Quotite{20}, Quotite{80}};

    /// Tranche d'une grandeur : nombre de coupures atteintes.
    [[nodiscard]] std::size_t age_band(int age) const noexcept {
        std::size_t band = 0;
        while (band < kAgeCuts && age >= static_cast<int>(age_cuts[band].count())) {
            ++band;
        }
        return band;
    }
    [[nodiscard]] double reprise_annual_rate(int age, std::size_t anciennete_band, Diploma d) const noexcept {
        return reprise_annual_rates[age_band(age)] * anciennete_multiplier[anciennete_band] *
               diploma_multiplier[static_cast<std::size_t>(d)];
    }
    [[nodiscard]] double arret_annual_rate(int age) const noexcept { return arret_annual_rates[age_band(age)]; }
};

/// Module de départ à la retraite (SPEC.md § 5.3) : une valeur par variante de
/// DepartureSlot (engine/departure.hpp).
enum class DepartureModule : std::uint8_t { TauxPlein, HasardCale };

/// Module HasardCale : risque mensuel de départ λ, d'où une probabilité 1 − exp(−λ)
/// de partir dans le mois. λ = risque selon l'écart au taux plein × multiplicateur
/// d'âge. Nul tant que le droit n'est pas ouvert. Valeurs arbitraires en phase 1, à
/// caler en J5.
struct HasardCaleParams {
    /// Départ certain au premier mois où cet âge est atteint (droit ouvert).
    std::chrono::years age_certain{70};
    /// Trimestres de décote : jusqu'à cuts[0], jusqu'à cuts[1], au-delà.
    std::array<Trimestres, 2> decote_cuts{Trimestres{4}, Trimestres{12}};
    std::array<double, 3> risque_decote{0.03, 0.01, 0.003};
    /// Taux plein, sans trimestre de surcote : le mois où il est atteint, et les
    /// suivants tant que rien ne s'y ajoute.
    double risque_taux_plein = 0.35;
    /// Au moins un trimestre de surcote.
    double risque_surcote = 0.08;
    /// Multiplicateur par classe d'âge : avant cuts[0], avant cuts[1], …, au-delà.
    std::array<std::chrono::years, 2> age_cuts{std::chrono::years{65}, std::chrono::years{67}};
    std::array<double, 3> age_multiplier{1.0, 1.2, 1.5};

    /// Risque du mois, le droit étant ouvert. `age` en années révolues.
    [[nodiscard]] double risque_mensuel(int age, Trimestres decote, Trimestres surcote) const noexcept {
        if (age >= static_cast<int>(age_certain.count())) {
            return std::numeric_limits<double>::infinity();
        }
        double r = surcote > Trimestres{0} ? risque_surcote : risque_taux_plein;
        if (decote > Trimestres{0}) {
            r = risque_decote[decote <= decote_cuts[0] ? 0 : decote <= decote_cuts[1] ? 1 : 2];
        }
        std::size_t k = 0;
        while (k < age_cuts.size() && age >= static_cast<int>(age_cuts[k].count())) {
            ++k;
        }
        return r * age_multiplier[k];
    }
};

/// Retraite progressive (J4 bis, tâche 9) : comportement exogène, commun aux deux modules de
/// départ. Qui y est disposé la demande au premier mois où tous ses régimes la lui accordent
/// (engine/departure.hpp). Disposition et quotité sont tirées une fois par personne
/// (engine/progressive.hpp). Valeurs arbitraires (EAD-065).
struct RetraiteProgressiveParams {
    /// Probabilité d'y être disposé, par sexe (Male, Female).
    std::array<double, 2> propension{0.02, 0.035};
    /// Quotité du temps partiel, uniforme en points entiers. Hors de [40, 80], la loi la refuse.
    QuotiteRange quotite{Quotite{40}, Quotite{80}};
};

/// Départs d'avant T0, que le rejeu tire (population/replay.hpp ; J5, tâche 6) : même loi que
/// HasardCale, avec ses propres risques, par sexe. Elle ne dépend pas du module choisi pour la
/// simulation : le passé est le même pour tous. Un risque avec décote, un au taux plein (3 : 95 % des
/// partants le mois même) et un en surcote ; réglage sur le COR, de 2000 à 2019 : EAD-057.
struct DepartsPassesParams {
    HasardCaleParams hommes{.risque_decote = {0.05, 0.05, 0.05}, .risque_taux_plein = 3.0, .risque_surcote = 0.2};
    HasardCaleParams femmes{.risque_decote = {0.0075, 0.0075, 0.0075}, .risque_taux_plein = 3.0, .risque_surcote = 0.2};
    /// Avant cette année, aucun retraité ne reprend d'emploi (EAD-058).
    Year emploi_de_retraite_depuis{2009};

    [[nodiscard]] const HasardCaleParams& de(Sex s) const noexcept { return s == Sex::Male ? hommes : femmes; }
};

/// Départ à la retraite : choix du module, et ses paramètres.
struct DepartureParams {
    DepartureModule module = DepartureModule::TauxPlein;
    /// Âge, atteint au plus tard le 31 décembre de l'année planifiée, à partir
    /// duquel on cherche une date de départ. Filtre de coût, PAS une règle de
    /// droit : il doit rester sous l'âge d'ouverture des droits de toutes les
    /// générations (vérifié par tests/engine/test_departure.cpp contre Catala).
    std::chrono::years age_examen{55};
    HasardCaleParams hasard;
    DepartsPassesParams passes;
    RetraiteProgressiveParams progressive;
};

struct EngineParams {
    /// Âge d'entrée dans l'historique d'épisodes (études), comme
    /// SyntheticParams::ages::career_start pour la population initiale.
    std::chrono::years history_start_age{16};
    MortalityParams mortality;
    LabourParams labour;
    FertilityParams fertility;
    UnionParams unions;
    MatchingParams matching;
    HouseholdParams households;
    CumulEmploiParams cumul_emploi;
    /// Cibles d'alignement des décès et des naissances (engine/alignment.hpp).
    /// Aucune par défaut : risques de base seuls, comme à la tâche 6.
    AlignmentParams alignment;
    DepartureParams departure;
};

struct EngineParamsError {
    std::string_view field;
    std::string_view reason;
};

/// Cibles fictives de phase 1, en taux par tête, pour les années [first, last] :
///   - décès, âges atteints 1 à 99 un par un, puis 100 à 120 regroupés : quotient
///     du Gompertz de `base`, réduit de 1 % par an depuis 2020 (amélioration
///     fictive de la mortalité : θ doit dériver sous 1) ;
///   - naissances, âges atteints de la mère 15 à 45 : profil en cloche centré sur
///     30 ans, au lieu du taux plat de `base` (θ varie avec l'âge) ; demi-taux aux
///     âges extrêmes, exposés une demi-année en moyenne.
/// Bornes de θ par défaut.
[[nodiscard]] AlignmentParams fictive_alignment(const EngineParams& base, Year first, Year last);

/// Cohérence des paramètres et inclusion dans les bornes de validation.
[[nodiscard]] std::expected<void, EngineParamsError> check_params(const EngineParams& params,
                                                                  const ValidationBounds& bounds = {});

}  // namespace microsim
