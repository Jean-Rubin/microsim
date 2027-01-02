#pragma once

// Générateur RapidCheck de populations VALIDES, pour les tests de validate().
//
// Principe : RapidCheck génère un « plan » fait d'entiers bruts (PopulationPlan),
// et build() en tire une population de façon déterministe. build() ramène chaque
// valeur dans un domaine valide (modulo, bornes) et écarte les liens impossibles
// (partenaire mineur ou décédé, écart d'âge hors bornes, chevauchement…). Toute
// population construite est donc valide, et le *shrinking* de RapidCheck, qui
// agit sur le plan, ne produit que des populations valides.
//
// Sans rapport avec le générateur de population synthétique de la tâche 5 (Philox,
// lois de tirage) : celui-ci ne sert qu'aux tests.

#include "microsim/population/enums.hpp"
#include "microsim/population/population.hpp"
#include "microsim/population/validate.hpp"
#include "microsim/types.hpp"

#include <rapidcheck.h>

#include <cstdint>
#include <optional>
#include <ostream>
#include <string>
#include <vector>

namespace microsim::testing {

struct PersonPlan {
    std::uint32_t sex = 0;
    std::uint32_t diploma = 0;
    std::uint32_t age_days = 0;
    std::uint32_t household = 0;
    std::uint32_t dies = 0;  // décédé si dies % 4 == 0
    std::uint32_t death_pick = 0;
};

struct UnionPlan {
    std::uint32_t a = 0;
    std::uint32_t b = 0;
    std::uint32_t start_pick = 0;
    std::uint32_t end_pick = 0;
    std::uint32_t kind = 0;  // 0 : en cours, 1 : séparation, 2 : veuvage (si possible)
    std::uint32_t marriage_pick = 0;  // marié si pair ; date dans [début, fin)
};

struct FiliationPlan {
    std::uint32_t parent = 0;
    std::uint32_t child = 0;
    std::uint32_t raised = 0;
};

struct EpisodePlan {
    std::uint32_t state = 0;
    std::uint32_t length = 0;
    std::uint32_t quotite = 0;  // écart au temps plein, pour un emploi
    std::uint32_t wage = 0;
};

struct DroitsPlan {
    std::uint32_t skip = 0;
    std::uint32_t salaire = 0;
    std::uint32_t trimestres = 0;
};

/// Carrière de la personne de même rang : épisodes, droits, pension.
struct CareerPlan {
    std::uint32_t first_offset = 0;
    std::vector<EpisodePlan> episodes;
    std::uint32_t droits_first = 0;
    std::vector<DroitsPlan> droits;
    std::uint32_t has_pension = 0;
    std::uint32_t pension_pick = 0;
    std::uint32_t pension_amount = 0;
};

struct PopulationPlan {
    std::uint32_t year = 0;
    std::uint32_t households = 0;
    std::vector<PersonPlan> persons;
    std::vector<UnionPlan> unions;
    std::vector<FiliationPlan> filiations;
    std::vector<CareerPlan> careers;
};

/// Générateur de plans (environ 40 personnes au plus, pour rester [fast]).
[[nodiscard]] rc::Gen<PopulationPlan> gen_plan();

/// Population valide pour les bornes données, construite à partir d'un plan.
[[nodiscard]] Population build(const PopulationPlan& plan, const ValidationBounds& bounds = {});

/// Générateur de populations valides : build(gen_plan()).
[[nodiscard]] rc::Gen<Population> gen_valid_population();

// --- Ajouts de lignes, partagés par build() et les mutateurs ----------------

[[nodiscard]] Date plus_days(Date d, std::int64_t n);

HouseholdId add_household(Population& pop);
PersonId add_person(Population& pop, HouseholdId hh, Date birth, std::optional<Date> death = std::nullopt,
                    Sex sex = Sex::Female);
UnionId add_union(Population& pop, PersonId a, PersonId b, Date start, std::optional<Date> end,
                  UnionEndReason reason, std::optional<Date> marriage = std::nullopt);
FiliationId add_filiation(Population& pop, PersonId parent, PersonId child,
                          Upbringing upbringing = Upbringing::Raised);
/// Un épisode Retirement fixe aussi la date de départ, si la personne n'en a pas encore.
EpisodeId add_episode(Population& pop, PersonId p, Date start, std::optional<Date> end, EpisodeState state,
                      Cents wage, Quotite quotite = kTempsPlein);
DroitsRgId add_droits_rg(Population& pop, PersonId p, Year year, Cents salaire, Trimestres cotises,
                         Trimestres assimiles = Trimestres{0}, Trimestres avpf = Trimestres{0});
PensionId add_pension(Population& pop, PersonId p, Date start, Cents monthly_amount);
/// Pension Agirc-Arrco de droit propre, au taux plein et sans majoration.
PensionId add_pension_agirc_arrco(Population& pop, PersonId p, Date start, CentiPoints points, Cents monthly_amount);
/// Pension de réversion, sans ligne DroitsReversion.
PensionId add_reversion(Population& pop, PersonId p, PersonId defunt, Date start, Cents monthly_amount);
/// Réversion Agirc-Arrco, sans majoration ; éteinte à `end`, si la date est donnée.
PensionId add_reversion_agirc_arrco(Population& pop, PersonId p, PersonId defunt, Date start, CentiPoints points,
                                    Cents monthly_amount, std::optional<Date> end = std::nullopt);
/// Pension d'un régime public (Sre, Cnracl ou Rafp) : droit propre si `origin` est la
/// personne elle-même, réversion sinon. Pour la RAFP : une rente de 1 000 points.
PensionId add_pension_publique(Population& pop, PersonId p, Regime regime, PersonId origin, Date start,
                               Cents monthly_amount);
/// Droit à réversion : révisable s'il a une date d'effet, en attente sinon.
DroitsAgircArrcoId add_droits_agirc_arrco(Population& pop, PersonId p, Year year, CentiPoints tranche_1,
                                          CentiPoints tranche_2 = CentiPoints{0});
/// Année de services publics. Inscrit aussi le versant de la personne, si elle n'en a pas :
/// l'un ne va pas sans l'autre (VersantMismatch).
DroitsFpId add_droits_fp(Population& pop, PersonId p, Year year, Cents traitement, Jours sedentaires,
                         Jours actifs = Jours{0}, Trimestres trimestres = Trimestres{4},
                         VersantFp versant = VersantFp::Etat, CentiPoints points_rafp = CentiPoints{0});
/// Droit ouvert à la date `effet`, sinon en attente. Hors du régime général : 1 000 € par mois,
/// sans rien à réviser. Nouvelle pension du défunt (ReversionNouvelle) : sans durée d'assurance.
DroitsReversionId add_droits_reversion(Population& pop, PersonId p, PersonId defunt,
                                       std::optional<Date> effet = std::nullopt, Regime regime = Regime::Rg,
                                       PensionKind nature = PensionKind::Reversion);
/// Cumul d'un emploi et d'une retraite, sans suspension.
ReductionCumulId add_reduction_cumul(Population& pop, PersonId p, Year year, Cents revenu, Cents reduction_base,
                                     Cents reduction_complementaire = Cents{0},
                                     RegleCumul regle = RegleCumul::Nouvelles);
/// Droits d'une année en cumul intégral, à partir de `debut`, qui en donne l'année.
DroitsCumulId add_droits_cumul(Population& pop, PersonId p, Date debut, Cents salaire, Trimestres trimestres,
                               Jours jours, CentiPoints points);
/// Nouvelle pension du régime général, ou de l'Agirc-Arrco (avec des points).
PensionId add_nouvelle_pension(Population& pop, PersonId p, Date start, Cents monthly_amount,
                               CentiPoints points = CentiPoints{0});
/// Retraite progressive en cours : fraction, montant entier et plancher (régime général). Avec 100
/// points à l'Agirc-Arrco.
PensionId add_pension_progressive(Population& pop, PersonId p, Regime regime, Date start, Cents fraction, Cents entier,
                                  Cents plancher = Cents{0});
/// ASPA : en cours, ou close (montant nul) si `end` est donnée.
AllocationId add_allocation(Population& pop, PersonId p, Date start, Cents monthly_amount,
                            std::optional<Date> end = std::nullopt);
/// Ligne de journal d'alignement : cellule alignée exactement (réalisé = cible), θ donné.
AlignmentLogId add_alignment_log(Population& pop, Year year, DemographicEvent event, Sex sex, int age_min,
                                 int age_max, Count target, double theta = 1.0);

/// Ligne de journal législatif (échec d'un appel au backend pour une personne).
LegislationLogId add_legislation_log(Population& pop, Year year, PersonId p, LegislationCall call,
                                     legislation::LegislationError error);

/// Ligne de journal d'appariement cohérente : `matched` appariés, `remaining` restants.
MatchingLogId add_matching_log(Population& pop, Year year, PartnerPool pool, Sex sex, Count matched, Count remaining);

/// Liste lisible des violations, pour les messages d'échec.
[[nodiscard]] std::string describe(const std::vector<Violation>& violations);

}  // namespace microsim::testing

namespace microsim {
/// Affichage d'une violation (RapidCheck, Catch2) ; trouvé par ADL.
std::ostream& operator<<(std::ostream& os, const Violation& v);
}  // namespace microsim
