#pragma once

// Écarts appariés référence / réforme (tâche 11, SPEC.md § 9 et § 10).
//
// Les deux populations viennent de la même population rejouée, copiée puis
// simulée sous deux législations (app/compare) : mêmes personnes, mêmes
// identifiants de personne, mêmes naissances et mêmes décès (nombres aléatoires
// communs). Les autres tables ne font que croître et leurs identifiants se
// décalent dès qu'une personne diverge : tout se compare donc PAR PERSONNE.
//
// Champ : personnes vivantes au 1er janvier de T0, nées ensuite, ou arrivées ensuite (module NetImmigration :
// les mêmes dans les deux scénarios).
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
//   - pension cumulée (droit propre) : pour chaque mois m d'une année simulée, si le 1er de m
//     est postérieur ou égal à la date d'effet et antérieur au décès, le montant
//     mensuel en vigueur pendant l'année (revalorisé au 1er janvier) ; arrondi
//     après conversion, une fois par (pension, année) ;
//   - un cumul par régime (général, Agirc-Arrco, SRE, CNRACL, RAFP), droit propre et
//     réversion séparés ;
//   - réversion cumulée du régime général, de la fonction publique et de la RAFP : mensualités
//     de l'année, que la législation compte dans droits_reversion::ServiAnnee, converties et
//     arrondies de même ; celle de l'Agirc-Arrco, comme la pension cumulée, jusqu'à son
//     extinction par un remariage ;
//   - ASPA cumulée : montant fixé au 1er janvier, dû pour chaque mois de l'année jusqu'au
//     décès ;
//   - total : somme des cumuls des cinq régimes et de l'ASPA. Comme eux, un montant DÛ ;
//   - retenues du cumul d'un emploi et d'une retraite : réductions des pensions de base, puis des
//     complémentaires, et suspensions (reductions_cumul), converties et arrondies de même, une fois
//     par année. Dans aucun des cumuls ci-dessus ;
//   - total servi = total − retenues. Son écart est le gain net de la réforme ;
//   - capitaux de la RAFP (droit propre et réversion) : à part, dans aucun total. Un versement
//     unique n'est pas une pension ;
//   - jours d'emploi : jours en emploi salarié (privé ou public) du bilan, sur
//     [1/1/T0, 1/1/(dernière année + 1)).

#include "microsim/engine/simulate.hpp"
#include "microsim/legislation/backend.hpp"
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
/// end_age = 55 ans, l'âge d'examen des modules de départ : avant tout départ possible, donc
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
                                                                CareerWindow window = {},
                                                                const SalaireParams* salaires = nullptr);

/// Montants de l'horizon, en euros constants. Les pensions sont celles qui sont dues ; ce que le
/// cumul d'un emploi et d'une retraite en retient est à part.
struct Servi {
    Cents pension{0};           ///< régime général, droit propre
    Cents reversion{0};         ///< régime général
    Cents aa_pension{0};        ///< Agirc-Arrco, droit propre
    Cents aa_reversion{0};
    Cents sre_pension{0};       ///< fonction publique de l'État, droit propre
    Cents sre_reversion{0};
    Cents cnracl_pension{0};    ///< fonctions publiques territoriale et hospitalière, droit propre
    Cents cnracl_reversion{0};
    Cents rafp_pension{0};      ///< rentes de la RAFP, droit propre
    Cents rafp_reversion{0};    ///< rentes de la RAFP
    Cents aspa{0};
    Cents rafp_capital{0};      ///< capitaux de la RAFP, droit propre et réversion : hors du total
    // Retenues du cumul : hors du total, déduites de total_servi.
    Cents reduction_base{0};
    Cents reduction_complementaire{0};
    Cents suspension{0};        ///< pensions de base

    /// Toutes les pensions dues, et l'ASPA.
    [[nodiscard]] constexpr Cents total() const noexcept {
        return pension + reversion + aa_pension + aa_reversion + sre_pension + sre_reversion + cnracl_pension +
               cnracl_reversion + rafp_pension + rafp_reversion + aspa;
    }
    /// Ce qui est versé : le total, moins les retenues du cumul.
    [[nodiscard]] constexpr Cents total_servi() const noexcept {
        return total() - reduction_base - reduction_complementaire - suspension;
    }
    friend bool operator==(const Servi&, const Servi&) = default;
};

/// Champ de Servi où va une pension : un par régime, droit propre ou réversion. Une nouvelle
/// pension (cumul intégral) s'ajoute à la première, une retraite progressive à la pension complète
/// qui la suit.
[[nodiscard]] constexpr Cents Servi::* cumul_de(Regime regime, PensionKind kind) noexcept {
    const bool propre = !is_reversion(kind);
    switch (regime) {
        case Regime::Rg: return propre ? &Servi::pension : &Servi::reversion;
        case Regime::AgircArrco: return propre ? &Servi::aa_pension : &Servi::aa_reversion;
        case Regime::Sre: return propre ? &Servi::sre_pension : &Servi::sre_reversion;
        case Regime::Cnracl: return propre ? &Servi::cnracl_pension : &Servi::cnracl_reversion;
        case Regime::Rafp: return propre ? &Servi::rafp_pension : &Servi::rafp_reversion;
    }
    return nullptr;
}

/// Pensions, allocations et retenues du cumul depuis T0, par personne, en euros constants.
/// Appeler before_year(pop) avant de simuler l'année y, after_year(pop, y) après.
class PensionCumul {
public:
    explicit PensionCumul(const macro::IndicesMacro& indices) noexcept : indices_{&indices} {}

    /// Instantané des montants en vigueur pendant l'année qui commence.
    void before_year(const Population& pop);
    /// Ajoute les mois servis en y : montant de l'instantané pour les pensions
    /// antérieures à y, montant à la date d'effet pour celles prises en y. Un capital
    /// de la RAFP compte une fois, l'année de son effet.
    void after_year(const Population& pop, Year y);

    /// Cumul d'une personne ; nul si elle est absente.
    [[nodiscard]] Servi de(PersonId p) const noexcept {
        return p.value() < servi_.size() ? servi_[p.value()] : Servi{};
    }

private:
    const macro::IndicesMacro* indices_;
    std::vector<Cents> snapshot_;       ///< Pensions
    std::vector<Cents> snapshot_aspa_;  ///< Allocations
    std::vector<Servi> servi_;          ///< indexé par PersonId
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
        if (yearly != nullptr) {
            yearly->before_year(pop);
        }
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
    None,                  ///< trajectoires identiques (épisodes, droits, pensions, ASPA, réductions, décès)
    AtReferenceDeparture,  ///< première différence le jour où la référence part en retraite, avant la réforme
    LegislationOnly,       ///< épisodes identiques ; droits, pensions, réversions, ASPA ou réductions différents
    Other,                 ///< ailleurs : avant tout, le jour où la réforme part, si elle part la première
};
inline constexpr std::size_t kDivergenceKindCount = 4;

/// Ce par quoi une personne dépend d'une personne visée (ReformScope).
enum class Link : std::uint8_t {
    None,
    Aspa,       ///< par l'ASPA seulement : tout le reste est identique
    Reversion,  ///< par la réversion, et peut-être aussi par l'ASPA
};

/// Pensions mensuelles de droit propre à leur date d'effet, en euros constants ; absente :
/// pension non ouverte. Une prestation de la RAFP versée en capital n'en est pas une.
struct Liquidation {
    std::optional<Cents> rg;
    std::optional<Cents> aa;
    std::optional<Cents> sre;
    std::optional<Cents> cnracl;
    std::optional<Cents> rafp;

    /// Somme des pensions ouvertes, chacune à sa date ; absente s'il n'y en a aucune.
    [[nodiscard]] constexpr std::optional<Cents> total() const noexcept {
        std::optional<Cents> t;
        for (const std::optional<Cents>& x : {rg, aa, sre, cnracl, rafp}) {
            if (x) {
                t = t.value_or(Cents{0}) + *x;
            }
        }
        return t;
    }
    friend bool operator==(const Liquidation&, const Liquidation&) = default;
};

struct PairedPerson {
    PersonId person;
    Date birth;
    Year generation;
    Sex sex;
    std::optional<Decile> decile;
    bool concerned = false;  ///< visé par la réforme (ReformScope)
    Link link = Link::None;  ///< une personne concernée peut aussi être liée

    std::optional<Date> departure_ref;  ///< premier épisode Retirement
    std::optional<Date> departure_reform;
    std::optional<Date> effet_rg_ref;  ///< effet de la pension propre du régime général, au départ ou après
    std::optional<Date> effet_rg_reform;
    Liquidation liq_ref;
    Liquidation liq_reform;
    Servi servi_ref;
    Servi servi_reform;
    Jours emploi_ref{0};
    Jours emploi_reform{0};

    std::optional<Date> divergence;
    DivergenceKind divergence_kind = DivergenceKind::None;

    [[nodiscard]] bool linked() const noexcept { return link != Link::None; }
};

/// Champ d'une réforme du cumul d'un emploi et d'une retraite, d'après la première entrée en
/// jouissance d'une pension de base, retraite progressive comprise.
struct CumulScope {
    Date jouissance_from;    ///< première entrée en jouissance d'une pension de base
    Date regles_until;       ///< avant cette date (exclue), les deux scénarios n'ont pas les mêmes règles
    bool autres_leviers = false;  ///< seuil ou parts : à compter de regles_until aussi

    [[nodiscard]] constexpr bool change_de_regles(Date jouissance) const noexcept {
        return jouissance >= jouissance_from && jouissance < regles_until;
    }
    [[nodiscard]] constexpr bool vise(Date jouissance) const noexcept {
        return jouissance >= jouissance_from && (autres_leviers || jouissance < regles_until);
    }
    friend bool operator==(const CumulScope&, const CumulScope&) = default;
};

/// Ce que sait et envisage une personne qui choisit son départ en comparant des montants (module
/// ValeurOption, engine/departure.hpp). Les autres modules de départ n'en lisent aucun.
struct Anticipation {
    std::optional<Date> annonce;  ///< legislation.date_annonce ; absente : réformes connues depuis toujours
    std::chrono::years age_examen{55};  ///< personne ne part avant l'année de cet âge
    std::chrono::years age_limite{70};  ///< aucune date n'est envisagée au-delà
};

/// Qui peut changer de date de départ quand seuls des montants changent.
///
/// La décision du 31 décembre compare des pensions de droit propre, à des dates qui vont de l'année
/// suivante à l'âge limite. Elle ne lit ni réversion, ni ASPA, ni règle du cumul (EAD-089) : une
/// réforme qui ne touche qu'elles ne déplace aucun départ, et n'a pas ce champ.
struct DepartScope {
    /// Premier jour où un départ peut différer : le 1er janvier qui suit la première décision prise
    /// en connaissant la réforme, ou l'effet de celle-ci s'il vient avant (elle peut fermer un droit
    /// déjà choisi). Sans date d'annonce, depuis toujours, donc dès T0.
    Date depuis;
    std::chrono::years age_examen;
    std::chrono::years age_limite;
    /// Effet des leviers qui visent une génération (`born_from`) : âge, durée, Agirc-Arrco, autres. Ceux du
    /// minimum contributif et de la pension publique sont `pension_from` et `publique_from`.
    std::optional<Date> effet_generations;

    friend bool operator==(const DepartScope&, const DepartScope&) = default;
};

/// Qui la réforme vise. Tout se lit dans la référence et ne dépend pas de la réforme.
///
/// **Concerné**, à un titre au moins :
///   - né à compter de `born_from` (pension propre, âge ou montant) ;
///   - pension propre du régime général prenant effet à compter de `pension_from`, ou pas
///     encore liquidée à cette date si la personne y vit encore (minimum contributif) ;
///   - titulaire d'un droit à réversion qui n'est pas ouvert avant `reversion_from` : ouvert
///     à compter de cette date, ou jamais, si la personne y vit encore ;
///   - titulaire d'une pension propre de la fonction publique (SRE, CNRACL) prenant effet à
///     compter de `publique_from`, ou de sa fraction en retraite progressive. Si aucune date de
///     départ ne lit un montant, la référence dit exactement qui en a une ; sinon, `departs`
///     complète. Son minimum contributif, qui lit la pension publique dans son plafond, est celui
///     de la même personne : il ne lie personne d'autre ;
///   - en âge d'être examiné pour l'ASPA à un 1er janvier, à compter de `aspa_from` ;
///   - retraité qui travaille après son départ, une pension de base ayant pris effet (une ligne de
///     reductions_cumul au moins), si sa première entrée en jouissance d'une pension de base,
///     retraite progressive comprise, est dans le champ de `cumul`. Départs et emplois ne lisent
///     pas ces règles : la référence dit exactement qui en change ;
///   - départ encore à décider (`departs`, module ValeurOption seulement) : pas parti avant
///     `departs->depuis`, encore en vie le 1er janvier où il est candidat, et une date envisageable, avant
///     l'âge limite, à compter de l'effet d'un levier qui compte pour lui (pension publique :
///     seulement s'il a des services). Jusqu'à `depuis`, les deux scénarios sont identiques : la
///     référence dit exactement qui n'est pas parti, non qui changera de date.
/// « Vit encore » : le jour du décès compris, comme legislation::vivant_le.
///
/// **Lié par la réversion** : la réversion du régime général (legislation/reversion_rg.cpp)
/// lit les pensions propres, tous régimes, de trois personnes : le bénéficiaire, l'assuré
/// décédé, et le partenaire à la date du calcul, marié ou non. Elle lit aussi les réversions de la
/// fonction publique et de la RAFP du bénéficiaire, qui ne lisent, comme celle de l'Agirc-Arrco,
/// que les droits de leur défunt. Est donc liée une personne qui a un droit à réversion si
/// l'assuré est né à compter de `born_from`, ou si un partenaire est concerné par sa pension
/// propre, dans une union qui n'est pas close au premier jour du mois suivant le décès ; et tout
/// ancien époux d'un défunt né à compter de `born_from`, car la réforme peut créer un droit au
/// titre de la RAFP, et changer ainsi les ressources d'une réversion due à un autre défunt.
/// De même pour l'ancien époux d'un défunt visé par `publique_from`, dont la réversion publique
/// est la moitié : pension propre à compter de cette date, ou mort sans pension publique, avec
/// des services, et une réversion due à compter de cette date (L. 38 CPCMR).
/// L'assuré ne lie pas par `pension_from` : la réversion se calcule sur sa pension avant minimum
/// contributif.
/// Une personne qui change de règles de cumul (CumulScope::change_de_regles) lie de même, comme
/// défunt et comme partenaire : la date du cumul intégral déplace les droits de sa seconde pension,
/// qui est une ressource et ouvre une réversion ; une pension publique suspendue n'est plus une
/// ressource. Une réduction, elle, n'entre dans aucune ressource (EAD-060) : le seuil et les parts
/// ne lient personne.
/// De même encore une personne dont le départ est à décider : avec sa date changent toutes ses pensions,
/// ses salaires et son emploi après le départ. Elle lie comme défunt, à tout titre, et comme partenaire.
///
/// **Lié par l'ASPA** : l'allocation (legislation/module_aspa.hpp) lit toutes les pensions du
/// partenaire, réversions comprises. Est liée une personne qui, un 1er janvier à compter de
/// `effect_from`, est en âge d'être examinée et vit en couple avec une personne dont les
/// pensions ont pu changer : concernée, ou liée par la réversion, celle-ci ne comptant qu'à
/// partir du mois qui suit le décès de l'assuré. C'est un lien du **second degré** : A reçoit l'ASPA, B, son
/// partenaire, une réversion, et la réforme vise le défunt.
///
/// Le lien s'arrête là : aucune règle ne lit l'ASPA, ni la réversion d'une autre personne
/// pour calculer une réversion (EAD-028). Si une règle se met à le faire, il faut fermer la
/// relation de proche en proche.
struct ReformScope {
    std::optional<Date> born_from;       ///< absente : personne à ce titre, comme les quatre suivantes
    std::optional<Date> pension_from;
    std::optional<Date> reversion_from;
    std::optional<Date> aspa_from;
    std::optional<Date> publique_from;
    std::optional<CumulScope> cumul;
    std::optional<DepartScope> departs;  ///< absent : aucun départ ne dépend d'un montant
    std::optional<Date> effect_from;  ///< la loi ne change rien avant cette date ; absente : inconnue
};

/// Leviers de réforme d'un scénario, toutes sections comprises.
struct Leviers {
    legislation::ReformeRg rg{};
    legislation::ReformeAgircArrco agirc_arrco{};
    legislation::ReformeAspa aspa{};
    legislation::ReformeFp fp{};
    legislation::ReformeCumul cumul{};
};

/// Champ de ce qui sépare deux scénarios : leur ordre est indifférent. Les leviers forment des
/// familles, une par date de ReformScope (pension propre, minimum contributif, réversion,
/// Agirc-Arrco, ASPA, pension publique, cumul). Une famille réglée de la même façon des deux côtés
/// ne vise personne. Sinon, sont visés ceux que vise l'un **ou** l'autre des scénarios par rapport
/// au droit en vigueur : hors de ces deux champs, chacun applique le droit en vigueur.
/// `born_from` est la condition de génération du décalage de l'âge d'ouverture si c'est le seul
/// levier de la pension propre qui diffère, et tout le monde (1800) si un autre diffère, ou un
/// levier de l'Agirc-Arrco.
///
/// `nouvelles_regles` : ParametresCumul::nouvelles_regles_debut, date des scénarios sans
/// `reforme_cumul.date_application`.
///
/// `anticipation` : présente si les départs se choisissent en comparant des montants (ValeurOption).
[[nodiscard]] ReformScope reform_scope(
    const Leviers& reference, const Leviers& reforme,
    Date nouvelles_regles = std::chrono::sys_days{std::chrono::year{2027} / 1 / 1},
    const std::optional<Anticipation>& anticipation = std::nullopt);

struct PairingSpec {
    Year t0;
    Year last_year;
    ReformScope scope;
    /// Depuis l'année d'effet de la plus ancienne pension propre (Liquidation).
    const macro::IndicesMacro* indices = nullptr;
};

/// Écarts appariés, une entrée par personne du champ, dans l'ordre des PersonId.
/// Erreur si les deux populations n'ont pas les mêmes personnes (taille, dates de
/// naissance, sexe) : elles ne viennent pas de la même population initiale.
[[nodiscard]] std::expected<std::vector<PairedPerson>, std::string> pair_individuals(
    const Population& ref, const Population& reform, const PensionCumul& cumul_ref,
    const PensionCumul& cumul_reform, std::span<const std::optional<Decile>> deciles, const PairingSpec& spec);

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
    PensionCumul,        ///< régime général, droit propre, cumul par tête, centimes d'euros constants
    JoursEmploi,         ///< jours d'emploi par tête
    AgeDepartureMonths,  ///< âge au départ en mois, parmi les partants du scénario
    PensionLiq,          ///< pension RG à la liquidation, centimes constants, parmi ceux qui en ont une
    ReversionCumul,      ///< régime général ; comme PensionCumul, de même que les suivants
    AaPensionCumul,      ///< Agirc-Arrco, droit propre
    AaReversionCumul,
    SrePensionCumul,     ///< fonction publique de l'État, droit propre
    SreReversionCumul,
    CnraclPensionCumul,  ///< fonctions publiques territoriale et hospitalière, droit propre
    CnraclReversionCumul,
    RafpPensionCumul,    ///< rentes de la RAFP, droit propre
    RafpReversionCumul,
    AspaCumul,
    TotalCumul,          ///< somme des cumuls des cinq régimes et de l'ASPA, montants dus
    RafpCapitalCumul,    ///< à part, hors du total
    TotalPensionLiq,     ///< pensions propres de tous régimes à leur effet, parmi ceux qui en ont une
    ReductionBaseCumul,  ///< retenues du cumul d'un emploi et d'une retraite, hors du total
    ReductionComplementaireCumul,
    SuspensionCumul,
    TotalServiCumul,     ///< total moins ces retenues : son écart est le gain net
};
inline constexpr std::size_t kIndicatorCount = 21;

[[nodiscard]] std::string_view indicator_name(Indicator i) noexcept;

/// Moyennes d'une génération, ou d'un sexe dans une génération, dans une réplication. Indicateurs conditionnels
/// absents si le scénario n'a aucun partant (âge au départ), aucune pension du régime général
/// (pension_liq) ou aucune pension propre (total_pension_liq).
struct GenerationMeans {
    Year generation;
    std::optional<Sex> sex;  ///< absent : les deux sexes ensemble
    std::array<std::optional<double>, kIndicatorCount> ref{};
    std::array<std::optional<double>, kIndicatorCount> reform{};
};

/// Dans l'ordre des générations présentes : les deux sexes ensemble, puis chaque sexe présent.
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

/// paired/by_generation : une ligne par (génération, sexe ou ensemble, indicateur) ; R compte les
/// réplications où l'indicateur est défini dans les deux scénarios.
/// `replications[r]` : generation_means de la réplication r.
[[nodiscard]] TableData paired_by_generation_table(std::span<const std::vector<GenerationMeans>> replications,
                                                   const std::string& reform, const std::string& reference);

/// Âge en mois révolus à une date.
[[nodiscard]] std::int32_t age_in_months(Date birth, Date d) noexcept;
/// Écart en mois entre deux 1ers du mois (b − a).
[[nodiscard]] std::int32_t months_between(Date a, Date b) noexcept;

}  // namespace microsim::output
