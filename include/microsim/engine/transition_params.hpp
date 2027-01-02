#pragma once

// Paramètres du moteur temporel (tâche 6) : mortalité, marché du travail, salaires
// à l'entrée en emploi, fécondité, vie des unions (J2, tâche 3).
//
// Mortalité et fécondité : tables de l'Insee dès qu'un scénario les charge (J5, tâche 8). Les
// initialiseurs de membres forment le jeu par défaut ; check_params() vérifie la
// cohérence et l'inclusion dans ValidationBounds, ce qui rend la simulation
// valide par construction. Tous les risques sont annuels (convertis par jour
// dans engine/hazard.hpp).

#include "microsim/calendar.hpp"
#include "microsim/engine/alignment.hpp"
#include "microsim/population/carriere.hpp"
#include "microsim/population/demographie.hpp"
#include "microsim/population/enums.hpp"
#include "microsim/population/immigration.hpp"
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
    /// Quotients de l'Insee, par diplôme (population/demographie.hpp) : calculés au chargement. Vides, la loi
    /// de Gompertz vaut, sans écart entre diplômes ni progrès : essais seulement.
    TauxMortalite table;
    /// Loi de Gompertz : risque annuel a · exp(b · âge), âge en années révolues.
    std::array<double, 2> gompertz_a{5e-5, 3e-5};  // Male, Female
    double gompertz_b = 0.095;
    /// Âge ω : décès certain au ω-ième anniversaire (risque infini). <= max_age.
    std::chrono::years omega{115};

    [[nodiscard]] double gompertz(Sex s, int age) const noexcept {
        return gompertz_a[sex_index(s)] * std::exp(gompertz_b * static_cast<double>(age));
    }
    /// Risque annuel au jour `d` d'une personne née le `birth`.
    [[nodiscard]] double annual_rate(Sex s, Diploma dip, Date birth, Date d) const noexcept {
        if (table.vide()) {
            return gompertz(s, age_on(birth, d));
        }
        const int annee = static_cast<int>(year_of(d));
        return table.risque(s, dip, annee, annee - static_cast<int>(year_of(birth)));
    }
};

struct FertilityParams {
    /// Taux de l'Insee (population/demographie.hpp) : calculés au chargement. Vides, un risque uniforme
    /// aux âges `ages`, sans effet du rang : essais seulement.
    TauxFecondite table;
    /// Âges féconds [min, max) : dans les bornes d'écart parent-enfant.
    YearRange ages{std::chrono::years{15}, std::chrono::years{45}};
    double annual_rate = 0.065;
    /// Multiplicateurs du risque selon la vie en couple le jour même (union en
    /// cours ou non). Avec la table, seul leur rapport compte.
    double in_union_multiplier = 1.6;
    double single_multiplier = 0.3;
    /// Avec la table : multiplicateur selon le nombre d'enfants déjà nés (0, 1, 2, 3 ou plus).
    std::array<double, TauxFecondite::kRangs> rang_multiplier{1.6, 1.8, 0.6, 0.45};
    /// Délai minimal entre deux accouchements ; >= 183 jours, d'où au plus deux par an.
    std::chrono::days min_gap{274};
    double p_twins = 0.015;
    double p_female = 0.488;

    /// Âges exacts où un accouchement est possible, [min, max).
    [[nodiscard]] YearRange exposed_ages() const noexcept {
        return table.vide() ? ages
                            : YearRange{std::chrono::years{TauxFecondite::kAgeMin - 1},
                                        std::chrono::years{TauxFecondite::kAgeMax + 1}};
    }
    /// Risque annuel au jour `d` d'une femme née le `birth`, qui a déjà `enfants` enfants.
    [[nodiscard]] double annual_rate_at(Date birth, Date d, std::uint32_t enfants, bool in_union) const noexcept {
        const double couple = in_union ? in_union_multiplier : single_multiplier;
        if (!table.vide()) {
            const int annee = static_cast<int>(year_of(d));
            return table.base(annee, annee - static_cast<int>(year_of(birth))) * couple *
                   rang_multiplier[std::min<std::size_t>(enfants, TauxFecondite::kRangs - 1)];
        }
        const int age = age_on(birth, d);
        return age >= ages.min.count() && age < ages.max.count() ? annual_rate * couple : 0.0;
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
    std::array<double, kCuts + 1> separation_annual_rates{0.120, 0.070, 0.045, 0.010};
    /// Multiplicateur du risque de séparation à partir du mariage.
    double married_multiplier = 0.3;
    /// Risque annuel de mariage d'un couple non marié, par tranche d'ancienneté. Un pacs compte pour un mariage
    /// (EAD-086).
    std::array<double, kCuts + 1> marriage_annual_rates{0.160, 0.090, 0.050, 0.030};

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
    /// Âge de départ du foyer, uniforme sur [min, max] en années entières, aussi dans le
    /// générateur. Le minimum est au moins la majorité.
    YearRange leave_home_age{std::chrono::years{18}, std::chrono::years{28}};
    /// Séparation d'un couple de sexes différents : probabilité que la mère garde
    /// le logement et les enfants communs.
    double p_custody_mother = 0.8;
    /// Probabilité qu'un enfant mineur à la séparation soit élevé par l'ex-parent
    /// aussi. Même loi dans le générateur, comme p_custody_mother.
    double p_raised_by_ex = 0.5;
};

/// Immigration nette (engine/immigration.hpp). Sources et choix : docs/sources-J5.md, § 13 ; EAD-087.
struct ImmigrationParams {
    /// Arrivées par année, sexe et âge : calculées au chargement. Vides : aucune immigration.
    FluxMigratoires flux;
    /// Vie en couple par sexe et âge des habitants à T0, prise pour les arrivants.
    SituationConjugale situation;
    /// Poids de None, Secondary, Higher parmi les entrants d'au moins `age_diplome` (Insee Première n° 2051,
    /// entrées de 2023) ; avant cet âge, ceux de la génération.
    DiplomeParams::Poids diplomes{22.0, 26.0, 52.0};
    std::chrono::years age_diplome{25};
    /// Âge à partir duquel un arrivant a fini ses études.
    std::chrono::years age_fin_etudes{23};
    /// Part en emploi privé le jour de l'arrivée, de cet âge à `age_emploi_max` (Insee Première n° 2107 : entrés en
    /// 2024, situation au début de 2025) ; les autres sont inactifs.
    std::array<double, 2> part_en_emploi{0.41, 0.26};  // Male, Female
    std::chrono::years age_emploi_max{60};
    /// Âge, à la naissance de l'enfant, du parent choisi parmi les arrivants.
    YearRange age_parent{std::chrono::years{18}, std::chrono::years{45}};
    /// Âge de l'habitant qui héberge un mineur arrivé sans parent, [min, max).
    YearRange age_hote{std::chrono::years{25}, std::chrono::years{55}};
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
enum class DepartureModule : std::uint8_t { TauxPlein, HasardCale, ValeurOption };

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

/// Retraite progressive (J4 bis, tâche 9) : comportement exogène, commun à tous les modules de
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
/// partants le mois même) et un en surcote ; réglage sur le COR, de 2000 à 2019 : EAD-057. Les deux sexes
/// ont les mêmes risques par défaut : leurs carrières font la différence.
struct DepartsPassesParams {
    HasardCaleParams hommes{.risque_decote = {0.023, 0.023, 0.023}, .risque_taux_plein = 3.0, .risque_surcote = 0.2};
    HasardCaleParams femmes{.risque_decote = {0.023, 0.023, 0.023}, .risque_taux_plein = 3.0, .risque_surcote = 0.2};
    /// Avant cette année, aucun retraité ne reprend d'emploi (EAD-058).
    Year emploi_de_retraite_depuis{2009};

    [[nodiscard]] const HasardCaleParams& de(Sex s) const noexcept { return s == Sex::Male ? hommes : femmes; }
};

/// Module ValeurOption (engine/valeur_option.hpp) : préférences et revenus nets. Points de départ, à caler à la
/// tâche 14 (EAD-090). Préférences : Bachelet, Beffy et Blanchet (2011), p. 132, calibrage dit « Stock et
/// Wise », qui n'est pas une estimation.
struct ValeurOptionParams {
    /// Dernier âge envisagé : au droit ouvert, le départ est alors certain.
    std::chrono::years age_limite{70};
    /// Préférence pour le loisir à 60 ans, κ, par sexe (Male, Female) : loi log-normale, de médiane et de
    /// premier centile donnés. Une médiane nulle : le loisir n'a pas de valeur, pour personne.
    std::array<double, 2> preference_mediane{1.5, 1.8};
    std::array<double, 2> preference_premier_centile{1.0, 1.0};
    /// Hausse de κ par année d'âge.
    double hausse_preference = 0.01;
    /// Dépréciation annuelle du futur, ρ, hors mortalité. L'article la fait varier d'une personne à l'autre
    /// (premier centile 2,5 %) ; sa médiane vaut ici pour tous.
    double escompte = 0.20;
    /// Aversion au risque, γ, dans [0, 1[.
    double aversion = 0.5;
    /// Part nette d'un salaire brut et d'une pension brute ; allocation nette d'un chômeur indemnisé, en
    /// part du salaire brut qu'elle remplace.
    double part_nette_salaire = 0.78;
    double part_nette_pension = 0.909;
    double allocation_chomage = 0.57;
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
    ValeurOptionParams valeur;
    DepartsPassesParams passes;
    RetraiteProgressiveParams progressive;
    /// Inaptes au travail (persons::Inaptitude) : part de ceux qui partent dans chacune des années qui suivent l'âge où
    /// l'inaptitude ouvre le droit (EAD-092). Le reste part à l'issue de la dernière. Commun à tous les modules.
    std::array<double, 5> delai_inaptes{0.689, 0.169, 0.057, 0.054, 0.031};
};

/// Sorties d'emploi des seniors (J5, tâche 13 bis) : multiplicateur, par sexe et tranche d'âge, des risques de
/// quitter un emploi pour un état sans emploi (chômage, maladie, inactivité). Seul le module Transitions le lit : les
/// carrières d'avant T0, que tire le générateur, n'en dépendent pas. Ni l'accès à l'emploi, ni les changements
/// d'emploi, ni le départ en retraite ne passent par lui. Neutre à 1.
struct SortiesSeniorsParams {
    /// Première tranche : [ages[0], ages[1]) ; seconde : à partir de ages[1]. Âge révolu.
    std::array<int, 2> ages{55, 60};
    std::array<std::array<double, 2>, 2> multiplicateur{{{1.0, 1.0}, {1.0, 1.0}}};  // Male, Female

    [[nodiscard]] double operator()(EpisodeState from, EpisodeState to, Sex s, int age) const noexcept {
        if (age < ages[0] || !is_employment(from) || is_employment(to)) {
            return 1.0;
        }
        return multiplicateur[sex_index(s)][age < ages[1] ? 0U : 1U];
    }
};

struct EngineParams {
    /// Âge d'entrée dans l'historique d'épisodes (études), aussi pour la population initiale.
    std::chrono::years history_start_age{14};
    MortalityParams mortality;
    /// Diplôme et marché du travail : mêmes lois pour les carrières passées du générateur.
    DiplomeParams diplomes;
    LabourParams labour;
    SortiesSeniorsParams sorties_seniors;
    SalaireParams salaire;
    FertilityParams fertility;
    UnionParams unions;
    MatchingParams matching;
    HouseholdParams households;
    ImmigrationParams immigration;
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
