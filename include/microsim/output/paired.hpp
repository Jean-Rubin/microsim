#pragma once

// Écarts appariés référence / réforme (tâche 11, SPEC.md § 9 et § 10).
//
// Les deux populations viennent de la même population rejouée, copiée puis
// simulée sous deux législations (app/compare) : mêmes personnes, mêmes
// identifiants de personne, mêmes naissances et mêmes décès (nombres aléatoires
// communs). Les autres tables ne font que croître et leurs identifiants se
// décalent dès qu'une personne diverge : tout se compare donc PAR PERSONNE.
//
// Champ : personnes vivantes au 1er janvier de T0 ou nées ensuite.
//
// Sous-populations, figées dans la référence :
//   - génération (année de naissance), sexe ;
//   - décile de salaire de carrière dans la génération (career_deciles), calculé
//     UNE fois sur la population de référence et appliqué aux deux scénarios :
//     personne ne change de groupe, les écarts ne mêlent pas un effet de
//     composition à l'effet de la réforme.
//
// Conventions d'indicateur (pas du droit) :
//   - montants en euros constants de l'année de base (indice des prix,
//     macro/hypotheses.hpp), arrondis au centime ;
//   - pension cumulée : pour chaque mois m d'une année simulée, si le 1er de m
//     est postérieur ou égal à la date d'effet et antérieur au décès, le montant
//     mensuel en vigueur pendant l'année (revalorisé au 1er janvier) ; arrondi
//     après conversion, une fois par (pension, année). Droit propre et réversion ;
//     pour celle-ci, les mensualités de l'année sont dans droits_reversion::ServiAnnee ;
//   - jours d'emploi : jours en emploi salarié (privé ou public) du bilan, sur
//     [1/1/T0, 1/1/(dernière année + 1)).

#include "microsim/engine/simulate.hpp"
#include "microsim/macro/hypotheses.hpp"
#include "microsim/output/table_data.hpp"
#include "microsim/output/tables.hpp"
#include "microsim/population/population.hpp"
#include "microsim/types.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace microsim::output {

/// Décile de salaire de carrière dans la génération : 1 (plus bas) à 10.
enum class Decile : std::uint8_t {};

/// Fenêtre du salaire de carrière : [start_age, min(end_age, décès, fin d'horizon)).
/// end_age = 55 ans, l'âge d'examen de TauxPlein : avant tout départ possible, donc
/// avant tout effet d'une réforme de l'âge de départ. Le décile est alors en plus
/// invariant par construction (testé), ce qui ne dispense pas de le figer.
struct CareerWindow {
    std::chrono::years start_age{16};
    std::chrono::years end_age{55};
};

/// Décile de chaque personne de `pop` (indexé par PersonId). Absent : hors champ,
/// ou aucune année civile avec au moins un jour d'emploi dans la fenêtre.
///
/// Salaire de carrière = somme des salaires du bilan (euros de l'année de base,
/// comparables entre générations) sur la fenêtre, divisée par le nombre d'années
/// civiles qui y comptent au moins un jour d'emploi. Dans chaque génération,
/// tri par (salaire de carrière, PersonId), puis décile = ⌊10 · rang / n⌋ + 1.
/// Les générations nées après last_year − 55 ont une fenêtre tronquée par l'horizon.
[[nodiscard]] std::vector<std::optional<Decile>> career_deciles(const Population& pop, Year t0, Year last_year,
                                                                CareerWindow window = {});

/// Pensions servies depuis T0, cumulées par personne, en euros constants.
/// Appeler before_year(pop) avant de simuler l'année y, after_year(pop, y) après.
class PensionCumul {
public:
    explicit PensionCumul(const macro::IndicesMacro& indices) noexcept : indices_{&indices} {}

    /// Instantané des montants en vigueur pendant l'année qui commence.
    void before_year(const Population& pop);
    /// Ajoute les mois servis en y : montant de l'instantané pour les pensions
    /// antérieures à y, montant à la date d'effet pour celles prises en y.
    void after_year(const Population& pop, Year y);

    /// Cumul par personne (indexé par PersonId ; une personne absente vaut 0).
    [[nodiscard]] std::span<const Cents> by_person() const noexcept { return by_person_; }

private:
    const macro::IndicesMacro* indices_;
    std::vector<Cents> snapshot_;
    std::vector<Cents> by_person_;
};

/// Simule les années de pop.first_unsimulated_year() à options.last_year, une à
/// une, en alimentant le cumul des pensions et, s'il est donné, les tables
/// annuelles. Boucle commune à `microsim compare` et aux tests de la tâche 11.
template <class S, class Modules>
[[nodiscard]] std::expected<void, YearFailure> simulate_tracked(Population& pop,
                                                                const Scheduler<S, Population, Modules>& scheduler,
                                                                SimulationOptions options, PensionCumul& cumul,
                                                                YearlyTables* yearly = nullptr) {
    const Year last = options.last_year;
    for (Year y = pop.first_unsimulated_year(); y <= last; y += std::chrono::years{1}) {
        cumul.before_year(pop);
        options.last_year = y;
        if (auto r = simulate(pop, scheduler, options); !r) {
            return r;
        }
        cumul.after_year(pop, y);
        if (yearly != nullptr) {
            yearly->add_year(pop, y);
        }
    }
    return {};
}

/// Où commence la divergence d'une personne entre les deux scénarios.
enum class DivergenceKind : std::uint8_t {
    None,                  ///< trajectoires identiques (épisodes, droits, pensions, décès)
    AtReferenceDeparture,  ///< première différence le jour où la référence part en retraite
    LegislationOnly,       ///< épisodes identiques, droits ou pensions différents
    Other,                 ///< ailleurs : la référence n'est pas dans un état absorbant
};
inline constexpr std::size_t kDivergenceKindCount = 4;

struct PairedPerson {
    PersonId person;
    Date birth;
    Year generation;
    Sex sex;
    std::optional<Decile> decile;
    bool concerned = false;  ///< visé par la réforme (génération)

    std::optional<Date> departure_ref;  ///< premier épisode Retirement
    std::optional<Date> departure_reform;
    std::optional<Cents> pension_liq_ref;  ///< montant à la date d'effet, euros constants
    std::optional<Cents> pension_liq_reform;
    Cents pension_cumul_ref{0};
    Cents pension_cumul_reform{0};
    Jours emploi_ref{0};
    Jours emploi_reform{0};

    std::optional<Date> divergence;
    DivergenceKind divergence_kind = DivergenceKind::None;
};

struct PairingSpec {
    Year t0;
    Year last_year;
    /// Nés à compter de cette date : concernés. Absente : personne.
    std::optional<Date> concerned_from;
    const macro::IndicesMacro* indices = nullptr;
};

/// Écarts appariés, une entrée par personne du champ, dans l'ordre des PersonId.
/// Erreur si les deux populations n'ont pas les mêmes personnes (taille, dates de
/// naissance, sexe) : elles ne viennent pas de la même population initiale.
[[nodiscard]] std::expected<std::vector<PairedPerson>, std::string> pair_individuals(
    const Population& ref, const Population& reform, std::span<const Cents> cumul_ref,
    std::span<const Cents> cumul_reform, std::span<const std::optional<Decile>> deciles, const PairingSpec& spec);

/// Effectifs par catégorie de divergence (indice : valeur de DivergenceKind).
[[nodiscard]] std::array<std::int64_t, kDivergenceKindCount> count_divergences(std::span<const PairedPerson> paired);

[[nodiscard]] std::string_view divergence_kind_name(DivergenceKind k) noexcept;

/// Clés des tables appariées : scenario (la réforme), replication, reference.
struct PairedKeys {
    std::string reform;
    std::string reference;
    std::uint32_t replication = 0;
};

/// paired/individuals : une ligne par personne du champ.
[[nodiscard]] TableData paired_individuals_table(std::span<const PairedPerson> paired, const PairedKeys& keys);

/// paired/aggregates : une ligne par (génération, sexe, décile) non vide ;
/// effectifs et sommes exactes, jamais de moyennes.
[[nodiscard]] TableData paired_aggregates_table(std::span<const PairedPerson> paired, const PairedKeys& keys);

// --- Incertitude Monte Carlo (tâche 11, point 6) ------------------------------------
//
// Pour une génération g, un indicateur et une réplication r : moyenne par tête
// dans chaque scénario, sur sa propre population, M_ref(g,r) et M_reforme(g,r),
// puis D(g,r) = M_reforme − M_ref. Sur R réplications :
//   sd_crn   = écart-type empirique de D(g,·) (nombres aléatoires communs) ;
//   sd_indep = √(Var M_ref + Var M_reforme) : écart-type qu'aurait D avec des
//              graines indépendantes, les réplications étant indépendantes
//              entre elles par construction ;
//   variance_ratio = sd_indep² / sd_crn², gain des nombres aléatoires communs.
// Variances empiriques au dénominateur R − 1. Ce sont des statistiques, en
// double : jamais des montants du modèle.

enum class Indicator : std::uint8_t {
    PensionCumul,        ///< pensions cumulées par tête, centimes d'euros constants
    JoursEmploi,         ///< jours d'emploi par tête
    AgeDepartureMonths,  ///< âge au départ en mois, parmi les partants du scénario
    PensionLiq,          ///< pension à la liquidation, centimes constants, parmi les partants
};
inline constexpr std::size_t kIndicatorCount = 4;

[[nodiscard]] std::string_view indicator_name(Indicator i) noexcept;

/// Moyennes d'une génération dans une réplication. Indicateurs conditionnels
/// (âge au départ, pension à la liquidation) absents si le scénario n'a aucun partant.
struct GenerationMeans {
    Year generation;
    std::array<std::optional<double>, kIndicatorCount> ref{};
    std::array<std::optional<double>, kIndicatorCount> reform{};
};

/// Une entrée par génération présente, dans l'ordre des générations.
[[nodiscard]] std::vector<GenerationMeans> generation_means(std::span<const PairedPerson> paired);

struct MonteCarloStats {
    std::int32_t replications = 0;
    double mean_ref = 0.0;
    double mean_reform = 0.0;
    double mean_delta = 0.0;
    std::optional<double> sd_crn;    ///< absent si R < 2
    std::optional<double> sd_indep;  ///< absent si R < 2
};

/// Statistiques de R couples (M_ref(r), M_reforme(r)) appariés par réplication.
[[nodiscard]] MonteCarloStats monte_carlo_stats(std::span<const double> ref, std::span<const double> reform);

/// paired/by_generation : une ligne par (génération, indicateur) ; R compte les
/// réplications où l'indicateur est défini dans les deux scénarios.
/// `replications[r]` : generation_means de la réplication r.
[[nodiscard]] TableData paired_by_generation_table(std::span<const std::vector<GenerationMeans>> replications,
                                                   const std::string& reform, const std::string& reference);

/// Âge en mois révolus à une date.
[[nodiscard]] std::int32_t age_in_months(Date birth, Date d) noexcept;
/// Écart en mois entre deux 1ers du mois (b − a).
[[nodiscard]] std::int32_t months_between(Date a, Date b) noexcept;

}  // namespace microsim::output
