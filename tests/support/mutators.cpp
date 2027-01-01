#include "support/mutators.hpp"

#include "microsim/calendar.hpp"
#include "microsim/table/group_index.hpp"
#include "support/population_gen.hpp"

#include <rapidcheck.h>

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <utility>
#include <vector>

namespace microsim::testing {

namespace {

using std::chrono::years;

const ValidationBounds kBounds{};

// --- Tirages (dans une propriété RapidCheck seulement) ----------------------

std::int64_t draw(std::int64_t lo, std::int64_t hi) {
    return *rc::gen::inRange<std::int64_t>(lo, hi + 1);
}

bool coin() {
    return *rc::gen::arbitrary<bool>();
}

template <class T>
T choose(const std::vector<T>& candidates) {
    if (candidates.empty()) {
        // La greffe garantit au moins une cible : c'est une erreur du mutateur.
        RC_FAIL("mutateur sans cible éligible");
    }
    return *rc::gen::elementOf(candidates);
}

// --- Greffe -------------------------------------------------------------------

/// Fragment valide ajouté avant chaque mutation. Dates relatives à la date
/// d'observation A (1er janvier de l'année Y).
struct Graft {
    PersonId lone;               // personne vivante, sans aucun lien
    UnionId ongoing_union;       // couple en cours, sans autre lien
    PersonId ongoing_x, ongoing_y;
    UnionId trio_first;          // X et Y séparés…
    UnionId trio_second;         // … puis X et Z en cours
    PersonId lone_parent, lone_child;
    PersonId pensioner;      // retraitée avec une pension du régime général
    PersonId lone_retiree;       // retraité vivant, un seul épisode (retraite en cours), sans autre lien
    PersonId lone_worker;        // personne vivante, un seul épisode (emploi en cours), sans autre lien
};

Graft graft(Population& pop) {
    const Date a = pop.as_of();
    const Year y = pop.first_unsimulated_year();
    const auto ago = [a](int n) { return add_years(a, years{-n}); };
    Graft g;

    // Famille : au moins une ligne dans chaque table.
    //   mère (70 ans), père (68 ans), en union depuis 45 ans ; enfant de 40 ans ;
    //   carrière de la mère : emploi, inactivité, retraite en cours ; trois années
    //   de droits ; pension depuis 5 ans (à 65 ans).
    const HouseholdId family = add_household(pop);
    const PersonId mother = add_person(pop, family, ago(70), std::nullopt, Sex::Female);
    const PersonId father = add_person(pop, family, ago(68), std::nullopt, Sex::Male);
    const PersonId child = add_person(pop, family, ago(40));
    add_union(pop, mother, father, ago(45), std::nullopt, UnionEndReason::Ongoing);
    add_filiation(pop, mother, child);
    add_filiation(pop, father, child);
    add_episode(pop, mother, ago(50), ago(30), EpisodeState::EmploymentPrivate, Cents{3'000'000});
    add_episode(pop, mother, ago(30), ago(5), EpisodeState::Inactivity, Cents{0});
    add_episode(pop, mother, ago(5), std::nullopt, EpisodeState::Retirement, Cents{0});
    for (int k = 50; k >= 48; --k) {
        add_droits_rg(pop, mother, y - years{k}, Cents{3'000'000}, Trimestres{4});
        add_droits_agirc_arrco(pop, mother, y - years{k}, CentiPoints{9'000}, CentiPoints{100});
    }
    add_pension(pop, mother, ago(5), Cents{150'000});
    g.pensioner = mother;

    // Personne isolée, 30 ans.
    g.lone = add_person(pop, add_household(pop), ago(30));

    // Couple en cours depuis 20 ans, sans autre lien.
    const HouseholdId couple = add_household(pop);
    g.ongoing_x = add_person(pop, couple, ago(50), std::nullopt, Sex::Male);
    g.ongoing_y = add_person(pop, couple, ago(48));
    g.ongoing_union = add_union(pop, g.ongoing_x, g.ongoing_y, ago(20), std::nullopt, UnionEndReason::Ongoing);

    // Couple séparé il y a 10 ans, sans autre lien.
    const PersonId sx = add_person(pop, add_household(pop), ago(50), std::nullopt, Sex::Male);
    const PersonId sy = add_person(pop, add_household(pop), ago(48));
    add_union(pop, sx, sy, ago(20), ago(10), UnionEndReason::Separation);

    // Trio : X avec Y de -20 à -10 ans, puis avec Z depuis 8 ans.
    const HouseholdId trio = add_household(pop);
    const PersonId tx = add_person(pop, trio, ago(50), std::nullopt, Sex::Male);
    const PersonId ty = add_person(pop, add_household(pop), ago(48));
    const PersonId tz = add_person(pop, trio, ago(47));
    g.trio_first = add_union(pop, tx, ty, ago(20), ago(10), UnionEndReason::Separation);
    g.trio_second = add_union(pop, tx, tz, ago(8), std::nullopt, UnionEndReason::Ongoing);

    // Parent (70 ans) et enfant (40 ans), sans autre lien.
    const HouseholdId pc = add_household(pop);
    g.lone_parent = add_person(pop, pc, ago(70));
    g.lone_child = add_person(pop, pc, ago(40));
    add_filiation(pop, g.lone_parent, g.lone_child);

    // Travailleur décédé il y a 5 ans, en emploi jusqu'à son décès.
    const PersonId worker = add_person(pop, add_household(pop), ago(60), ago(5), Sex::Male);
    add_episode(pop, worker, ago(40), ago(5), EpisodeState::EmploymentPrivate, Cents{2'000'000});

    // Retraité isolé, 70 ans, en retraite depuis 5 ans (au 1er janvier).
    g.lone_retiree = add_person(pop, add_household(pop), ago(70), std::nullopt, Sex::Male);
    add_episode(pop, g.lone_retiree, ago(5), std::nullopt, EpisodeState::Retirement, Cents{0});

    // Salarié isolé, 40 ans, en emploi depuis 20 ans.
    g.lone_worker = add_person(pop, add_household(pop), ago(40), std::nullopt, Sex::Female);
    add_episode(pop, g.lone_worker, ago(20), std::nullopt, EpisodeState::EmploymentPrivate, Cents{2'500'000});

    // Fonctionnaire isolée, 50 ans, sédentaire puis active, trois années de services.
    const PersonId agent = add_person(pop, add_household(pop), ago(50));
    add_episode(pop, agent, ago(3), ago(2), EpisodeState::EmploymentFpSedentaire, Cents{2'800'000});
    add_episode(pop, agent, ago(2), std::nullopt, EpisodeState::EmploymentFpActive, Cents{2'900'000});
    add_droits_fp(pop, agent, y - years{3}, Cents{2'200'000}, Jours{365});
    add_droits_fp(pop, agent, y - years{2}, Cents{2'300'000}, Jours{0}, Jours{365});
    add_droits_fp(pop, agent, y - years{1}, Cents{2'300'000}, Jours{100}, Jours{265});

    // Retraitée décédée il y a 2 ans, pensionnée depuis ses 65 ans.
    const PersonId retiree = add_person(pop, add_household(pop), ago(80), ago(2));
    add_pension(pop, retiree, ago(15), Cents{120'000});

    // Veuve de 70 ans, réversion ouverte depuis 3 ans ; veuf de 40 ans, droit en attente.
    const PersonId widow = add_person(pop, add_household(pop), ago(70));
    const PersonId husband = add_person(pop, add_household(pop), ago(72), plus_days(ago(3), -20), Sex::Male);
    add_union(pop, widow, husband, ago(40), plus_days(ago(3), -20), UnionEndReason::Widowhood, ago(39));
    add_droits_reversion(pop, widow, husband, ago(3));
    add_reversion(pop, widow, husband, ago(3), Cents{54'000});
    const PersonId widower = add_person(pop, add_household(pop), ago(40), std::nullopt, Sex::Male);
    const PersonId wife = add_person(pop, add_household(pop), ago(41), ago(1));
    add_union(pop, widower, wife, ago(15), ago(1), UnionEndReason::Widowhood, ago(10));
    add_droits_reversion(pop, widower, wife);

    // ASPA de la veuve : une période close, puis une autre en cours.
    add_allocation(pop, widow, ago(4), Cents{30'000}, ago(3));
    add_allocation(pop, widow, ago(1), Cents{20'000});

    // Retraité qui a repris un emploi pendant un an : une réduction par année touchée.
    const PersonId cumulant = add_person(pop, add_household(pop), ago(70), std::nullopt, Sex::Male);
    add_episode(pop, cumulant, ago(5), ago(2), EpisodeState::Retirement, Cents{0});
    add_episode(pop, cumulant, ago(2), ago(1), EpisodeState::EmploymentPrivate, Cents{1'200'000});
    add_episode(pop, cumulant, ago(1), std::nullopt, EpisodeState::Retirement, Cents{0});
    add_reduction_cumul(pop, cumulant, y - years{2}, Cents{1'200'000}, Cents{200'000}, Cents{50'000});
    add_reduction_cumul(pop, cumulant, y - years{1}, Cents{900'000}, Cents{300'000}, Cents{0}, RegleCumul::Anciennes);
    // Droits acquis en cumul intégral pendant ce même emploi.
    add_droits_cumul(pop, cumulant, plus_days(ago(2), 90), Cents{900'000}, Trimestres{3}, Jours{270}, CentiPoints{4'000});
    add_droits_cumul(pop, cumulant, ago(1), Cents{100'000}, Trimestres{0}, Jours{20}, CentiPoints{500});

    // Journal d'alignement : deux bandes contiguës de l'année précédente.
    add_alignment_log(pop, y - years{1}, DemographicEvent::Death, Sex::Male, 60, 64, Count{12}, 0.9);
    add_alignment_log(pop, y - years{1}, DemographicEvent::Death, Sex::Male, 65, 69, Count{20}, 1.1);

    // Journal législatif : un échec de l'année précédente, sur le parent isolé.
    add_legislation_log(pop, y - years{1}, g.lone_parent, LegislationCall::Liquidation,
                        legislation::LegislationError::MissingBareme);

    // Journal de l'appariement : une ligne de l'année précédente.
    add_matching_log(pop, y - years{1}, PartnerPool::OtherSex, Sex::Female, Count{4}, Count{7});

    return g;
}

// --- Outils -------------------------------------------------------------------

template <class Tag>
std::vector<typename Tag::row_id> rows_of(const Population& pop) {
    std::vector<typename Tag::row_id> rows;
    for (const auto r : pop.table<Tag>().row_ids()) {
        rows.push_back(r);
    }
    return rows;
}

/// Personnes qui ne figurent dans aucune autre table que Persons.
std::vector<PersonId> unlinked_persons(const Population& pop, bool alive_only) {
    std::vector<unsigned char> linked(pop.size<Persons>(), 0);
    const auto mark = [&](PersonId p) { linked[p.value()] = 1; };
    for (const PersonId p : pop.get<unions::PartnerA>()) mark(p);
    for (const PersonId p : pop.get<unions::PartnerB>()) mark(p);
    for (const PersonId p : pop.get<filiations::Parent>()) mark(p);
    for (const PersonId p : pop.get<filiations::Child>()) mark(p);
    for (const PersonId p : pop.get<episodes::Person>()) mark(p);
    for (const PersonId p : pop.get<droits_rg::Person>()) mark(p);
    for (const PersonId p : pop.get<droits_agirc_arrco::Person>()) mark(p);
    for (const PersonId p : pop.get<droits_fp::Person>()) mark(p);
    for (const PersonId p : pop.get<pensions::Person>()) mark(p);
    for (const PersonId p : pop.get<pensions::Origin>()) mark(p);
    for (const PersonId p : pop.get<droits_reversion::Person>()) mark(p);
    for (const PersonId p : pop.get<droits_reversion::Origin>()) mark(p);
    for (const PersonId p : pop.get<allocations::Person>()) mark(p);
    for (const PersonId p : pop.get<reductions_cumul::Person>()) mark(p);
    for (const PersonId p : pop.get<droits_cumul::Person>()) mark(p);
    for (const PersonId p : pop.get<legislation_log::Person>()) mark(p);
    std::vector<PersonId> out;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (linked[p.value()] == 0 && (!alive_only || !pop.get<persons::DeathDate>()[p])) {
            out.push_back(p);
        }
    }
    return out;
}

/// Épisodes de chaque personne, dans l'ordre des lignes (= ordre des débuts).
auto episode_groups(const Population& pop) {
    return group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>());
}

/// Emploi à temps partiel d'avant le départ (retraite progressive), ou emploi qui le précède :
/// leurs dates, leur salaire et leur quotité se tiennent (EmploiProgressifInconsistent).
bool touche_une_progressive(const Population& pop, EpisodeId e) {
    const auto person = pop.get<episodes::Person>();
    const auto start = pop.get<episodes::Start>();
    const std::optional<Date> depart = pop.get<persons::DateDepart>()[person[e]];
    return std::ranges::any_of(pop.table<Episodes>().row_ids(), [&](EpisodeId f) {
        return person[f] == person[e] && pop.get<episodes::Quotite>()[f] != kTempsPlein &&
               (!depart || start[f] < *depart) && (f == e || pop.get<episodes::End>()[e] == start[f]);
    });
}

std::vector<UnionId> unions_with(const Population& pop, UnionEndReason reason) {
    std::vector<UnionId> out;
    for (const UnionId u : pop.table<Unions>().row_ids()) {
        if (pop.get<unions::EndReason>()[u] == reason) {
            out.push_back(u);
        }
    }
    return out;
}

/// Unions non mariées d'un motif donné : on peut en déplacer le début ou la fin
/// sans toucher UnionMarriageOutOfRange (les greffes n'ont pas de mariage).
std::vector<UnionId> unmarried_unions_with(const Population& pop, UnionEndReason reason) {
    std::vector<UnionId> out;
    for (const UnionId u : unions_with(pop, reason)) {
        if (!pop.get<unions::MarriageDate>()[u]) {
            out.push_back(u);
        }
    }
    return out;
}

/// Premier épisode de chaque personne, et dernier épisode de chaque personne décédée.
std::vector<EpisodeId> first_or_deceased_last_episodes(const Population& pop) {
    const auto groups = episode_groups(pop);
    std::vector<EpisodeId> out;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const auto g = groups[p];
        if (g.empty()) {
            continue;
        }
        out.push_back(g.front());
        if (g.size() > 1 && pop.get<persons::DeathDate>()[p]) {
            out.push_back(g.back());
        }
    }
    return out;
}

// --- Références -----------------------------------------------------------------

/// Remplace la référence d'une ligne quelconque par l'identifiant invalide ou par
/// un identifiant hors bornes. La ligne sort de tous les autres contrôles (phase A
/// de validate) ; les autres lignes ne dépendent pas d'elle : retirer un épisode ou
/// une année de droits d'une suite ordonnée et sans chevauchement la laisse
/// ordonnée et sans chevauchement. Retirer l'épisode du départ efface le départ.
template <ColumnTag C>
Mutation break_reference(Population pop) {
    using IdT = typename C::value_type;
    auto candidates = rows_of<typename C::table>(pop);
    if constexpr (std::same_as<C, episodes::Person>) {
        // Carrières continues (tâche 6) : on ne retire qu'un premier épisode, ou le
        // dernier d'une personne décédée. Retirer un épisode du milieu laisserait un
        // trou (EpisodeGap) ; retirer l'épisode en cours d'une personne vivante qui
        // en a d'autres la laisserait sans épisode en cours (AliveWithoutOpenEpisode).
        candidates = first_or_deceased_last_episodes(pop);
        // Un premier épisode Retirement suivi d'autres : ceux-ci se retrouveraient sans départ,
        // ou avec un départ hors du 1er du mois.
        std::erase_if(candidates, [&](EpisodeId e) {
            const PersonId p = pop.get<episodes::Person>()[e];
            return pop.get<persons::DateDepart>()[p] == pop.get<episodes::Start>()[e] &&
                   std::ranges::any_of(pop.table<Episodes>().row_ids(), [&](EpisodeId f) {
                       return pop.get<episodes::Person>()[f] == p &&
                              pop.get<episodes::Start>()[f] > pop.get<episodes::Start>()[e];
                   });
        });
        std::erase_if(candidates, [&](EpisodeId e) { return touche_une_progressive(pop, e); });
    }
    const auto r = choose(candidates);
    if constexpr (std::same_as<C, episodes::Person>) {
        std::optional<Date>& depart = pop.get_mut<persons::DateDepart>()[pop.get<episodes::Person>()[r]];
        if (depart == pop.get<episodes::Start>()[r]) {
            depart = std::nullopt;
        }
    }
    const std::size_t n = pop.size<table_for<IdT>>();
    const IdT bad = coin() ? IdT::invalid()
                           : IdT{static_cast<typename IdT::rep>(n + static_cast<std::size_t>(draw(0, 3)))};
    pop.get_mut<C>()[r] = bad;
    return {std::move(pop), r};
}

// --- Personnes ------------------------------------------------------------------

/// Personne vivante sans aucun lien : changer sa naissance ne touche aucun autre
/// contrôle. Naissance future, ou âge supérieur à max_age.
Mutation age_out_of_range(Population pop) {
    const PersonId p = choose(unlinked_persons(pop, true));
    const Date a = pop.as_of();
    pop.get_mut<persons::BirthDate>()[p] = coin() ? plus_days(a, draw(1, 30))
                                                  : plus_days(add_years(a, -kBounds.max_age), -draw(1, 30));
    return {std::move(pop), p};
}

/// Personne sans aucun lien : décès futur, ou antérieur à la naissance (l'âge au
/// décès est alors négatif, ce que AgeOutOfRange ne vise pas).
Mutation death_date_out_of_range(Population pop) {
    const PersonId p = choose(unlinked_persons(pop, false));
    const Date birth = pop.get<persons::BirthDate>()[p];
    pop.get_mut<persons::DeathDate>()[p] = coin() ? plus_days(pop.as_of(), draw(1, 30)) : plus_days(birth, -draw(1, 30));
    return {std::move(pop), p};
}

// --- Unions -----------------------------------------------------------------------

/// Partenaire B := partenaire A. La ligne sort des contrôles suivants et des index.
Mutation union_same_person(Population pop) {
    const UnionId u = choose(rows_of<Unions>(pop));
    pop.get_mut<unions::PartnerB>()[u] = pop.get<unions::PartnerA>()[u];
    return {std::move(pop), u};
}

/// Union séparée, non mariée : fin ramenée avant le début. Fin plus précoce :
/// aucun nouveau chevauchement, décès toujours postérieurs à la fin.
Mutation union_empty(Population pop) {
    const UnionId u = choose(unmarried_unions_with(pop, UnionEndReason::Separation));
    pop.get_mut<unions::End>()[u] = plus_days(pop.get<unions::Start>()[u], -draw(0, 10));
    return {std::move(pop), u};
}

/// Union en cours (donc la plus récente de chaque partenaire, tous deux vivants),
/// non mariée : début repoussé après la date d'observation.
Mutation union_after_as_of(Population pop) {
    const UnionId u = choose(unmarried_unions_with(pop, UnionEndReason::Ongoing));
    pop.get_mut<unions::Start>()[u] = plus_days(pop.as_of(), draw(1, 30));
    return {std::move(pop), u};
}

/// Motif incohérent avec la présence d'une date de fin.
Mutation union_end_reason_mismatch(Population pop) {
    if (coin()) {
        const UnionId u = choose(unions_with(pop, UnionEndReason::Ongoing));
        pop.get_mut<unions::EndReason>()[u] = UnionEndReason::Separation;
        return {std::move(pop), u};
    }
    const UnionId u = choose(unions_with(pop, UnionEndReason::Separation));
    pop.get_mut<unions::EndReason>()[u] = UnionEndReason::Ongoing;
    return {std::move(pop), u};
}

/// Séparation dont la fin n'est le décès d'aucun partenaire, requalifiée en veuvage.
Mutation union_widowhood_without_death(Population pop) {
    std::vector<UnionId> candidates;
    for (const UnionId u : unions_with(pop, UnionEndReason::Separation)) {
        const auto end = pop.get<unions::End>()[u];
        if (pop.get<persons::DeathDate>()[pop.get<unions::PartnerA>()[u]] != end &&
            pop.get<persons::DeathDate>()[pop.get<unions::PartnerB>()[u]] != end) {
            candidates.push_back(u);
        }
    }
    const UnionId u = choose(candidates);
    pop.get_mut<unions::EndReason>()[u] = UnionEndReason::Widowhood;
    return {std::move(pop), u};
}

/// Greffe : Y, sans autre lien, naît un jour trop tard pour être majeur au début.
Mutation union_partner_not_adult(Population pop, const Graft& g) {
    const Date start = pop.get<unions::Start>()[g.ongoing_union];
    pop.get_mut<persons::BirthDate>()[g.ongoing_y] = plus_days(add_years(start, -kBounds.min_union_age), draw(1, 30));
    return {std::move(pop), g.ongoing_union};
}

/// Union quelconque : mariage avant le début, au jour de la fin ou après, ou après
/// la date d'observation (union en cours). Aucun autre contrôle ne lit le mariage.
Mutation union_marriage_out_of_range(Population pop) {
    const UnionId u = choose(rows_of<Unions>(pop));
    const Date start = pop.get<unions::Start>()[u];
    const std::optional<Date> end = pop.get<unions::End>()[u];
    Date m = plus_days(start, -draw(1, 30));
    if (coin()) {
        m = end ? plus_days(*end, draw(0, 30)) : plus_days(pop.as_of(), draw(1, 30));
    }
    pop.get_mut<unions::MarriageDate>()[u] = m;
    return {std::move(pop), u};
}

/// Greffe : X, sans autre lien, meurt pendant l'union en cours.
Mutation union_partner_dead_during_union(Population pop, const Graft& g) {
    const Date start = pop.get<unions::Start>()[g.ongoing_union];
    const auto span = static_cast<std::int64_t>((pop.as_of() - start).count());
    pop.get_mut<persons::DeathDate>()[g.ongoing_x] = plus_days(start, draw(1, span));
    return {std::move(pop), g.ongoing_union};
}

/// Greffe : la première union de X se prolonge au-delà du début de la seconde.
/// Seul X a deux unions ; la seconde, la plus tardive, est signalée.
Mutation union_overlap(Population pop, const Graft& g) {
    const Date second_start = pop.get<unions::Start>()[g.trio_second];
    pop.get_mut<unions::End>()[g.trio_first] = plus_days(second_start, draw(1, 365));
    return {std::move(pop), g.trio_second};
}

// --- Filiations -------------------------------------------------------------------

/// Greffe : l'enfant, sans autre lien, naît trop tôt ou trop tard.
Mutation parent_age_gap(Population pop, const Graft& g) {
    const Date bp = pop.get<persons::BirthDate>()[g.lone_parent];
    pop.get_mut<persons::BirthDate>()[g.lone_child] = coin() ? plus_days(add_years(bp, kBounds.min_parent_gap), -draw(1, 30))
                                                             : plus_days(add_years(bp, kBounds.max_parent_gap), draw(1, 30));
    // Filiation de la greffe : la seule de lone_child.
    for (const FiliationId f : pop.table<Filiations>().row_ids()) {
        if (pop.get<filiations::Child>()[f] == g.lone_child) {
            return {std::move(pop), f};
        }
    }
    std::abort();
}

/// Copie d'une filiation quelconque : la copie (identifiant le plus grand) est signalée.
Mutation filiation_duplicate(Population pop) {
    const FiliationId f = choose(rows_of<Filiations>(pop));
    const FiliationId copy = add_filiation(pop, pop.get<filiations::Parent>()[f], pop.get<filiations::Child>()[f],
                                           pop.get<filiations::Upbringing>()[f]);
    return {std::move(pop), copy};
}

// --- Épisodes ---------------------------------------------------------------------

/// Dernier épisode terminé d'une personne (donc décédée) : fin ramenée au début
/// ou avant. Fin plus précoce : ni chevauchement, ni débordement du décès ou de la
/// date d'observation ; aucun épisode ne suit, donc pas de trou.
Mutation episode_empty(Population pop) {
    const auto groups = episode_groups(pop);
    std::vector<EpisodeId> candidates;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (!groups[p].empty() && pop.get<episodes::End>()[groups[p].back()]) {
            candidates.push_back(groups[p].back());
        }
    }
    const EpisodeId e = choose(candidates);
    pop.get_mut<episodes::End>()[e] = plus_days(pop.get<episodes::Start>()[e], -draw(0, 5));
    return {std::move(pop), e};
}

/// Premier épisode d'une personne : début avancé avant la naissance. Il reste le
/// premier, et sa fin reste après son début.
Mutation episode_before_birth(Population pop) {
    const auto groups = episode_groups(pop);
    std::vector<EpisodeId> candidates;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        // Hors retraite : avancer une retraite avant la naissance casserait aussi
        // RetirementBeforeMinAge et RetirementNotFirstOfMonth.
        if (!groups[p].empty() && pop.get<episodes::State>()[groups[p].front()] != EpisodeState::Retirement) {
            candidates.push_back(groups[p].front());
        }
    }
    const EpisodeId e = choose(candidates);
    const Date birth = pop.get<persons::BirthDate>()[pop.get<episodes::Person>()[e]];
    pop.get_mut<episodes::Start>()[e] = plus_days(birth, -draw(1, 30));
    return {std::move(pop), e};
}

/// Dernier épisode d'une personne décédée : rouvert (en cours). Il reste le
/// dernier ; un épisode en cours n'a pas de fin, donc pas de fin après as_of.
Mutation episode_after_death(Population pop) {
    const auto groups = episode_groups(pop);
    std::vector<EpisodeId> candidates;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (!groups[p].empty() && pop.get<persons::DeathDate>()[p]) {
            candidates.push_back(groups[p].back());
        }
    }
    const EpisodeId e = choose(candidates);
    pop.get_mut<episodes::End>()[e] = std::nullopt;
    return {std::move(pop), e};
}

/// Seul épisode d'une personne vivante, en cours, hors retraite : début repoussé
/// après la date d'observation. Il reste seul et en cours : ni trou, ni
/// chevauchement (une fin après as_of fermerait l'épisode en cours, d'où
/// AliveWithoutOpenEpisode). Retraite exclue : le 1er du mois serait perdu.
Mutation episode_after_as_of(Population pop) {
    const auto groups = episode_groups(pop);
    std::vector<EpisodeId> candidates;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const auto g = groups[p];
        if (g.size() == 1 && !pop.get<persons::DeathDate>()[p] && !pop.get<episodes::End>()[g.front()] &&
            pop.get<episodes::State>()[g.front()] != EpisodeState::Retirement) {
            candidates.push_back(g.front());
        }
    }
    const EpisodeId e = choose(candidates);
    pop.get_mut<episodes::Start>()[e] = plus_days(pop.as_of(), draw(1, 30));
    return {std::move(pop), e};
}

/// Deux épisodes consécutifs d'une personne : le premier finit un jour après le
/// début du second. Ce jour reste avant la fin du second (ou avant as_of s'il est
/// en cours), donc avant le décès et la date d'observation.
Mutation episode_overlap(Population pop) {
    const auto groups = episode_groups(pop);
    const auto start = pop.get<episodes::Start>();
    const auto end = pop.get<episodes::End>();
    std::vector<std::pair<EpisodeId, EpisodeId>> candidates;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const auto g = groups[p];
        for (std::size_t i = 1; i < g.size(); ++i) {
            const EpisodeId next = g[i];
            if ((end[next] || plus_days(start[next], 1) <= pop.as_of()) && !touche_une_progressive(pop, g[i - 1])) {
                candidates.emplace_back(g[i - 1], next);
            }
        }
    }
    const auto [prev, next] = choose(candidates);
    pop.get_mut<episodes::End>()[prev] = plus_days(start[next], 1);
    return {std::move(pop), next};
}

/// Deux épisodes consécutifs d'une personne échangent leur contenu. Chaque
/// épisode garde ses valeurs (seule sa ligne change) et le chevauchement, évalué
/// dans l'ordre des débuts, est inchangé. La seconde ligne est signalée.
Mutation episode_order(Population pop) {
    const auto groups = episode_groups(pop);
    std::vector<std::pair<EpisodeId, EpisodeId>> candidates;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const auto g = groups[p];
        for (std::size_t i = 1; i < g.size(); ++i) {
            candidates.emplace_back(g[i - 1], g[i]);
        }
    }
    const auto [i, j] = choose(candidates);
    const auto swap_col = [&]<class C>(C) {
        auto col = pop.get_mut<C>();
        std::swap(col[i], col[j]);
    };
    swap_col(episodes::Start{});
    swap_col(episodes::End{});
    swap_col(episodes::State{});
    swap_col(episodes::Wage{});
    swap_col(episodes::Quotite{});
    return {std::move(pop), j};
}

/// Épisode d'emploi : salaire négatif (en emploi, WageOutsideEmployment ne s'applique pas).
Mutation episode_wage_negative(Population pop) {
    std::vector<EpisodeId> candidates;
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        if (is_employment(pop.get<episodes::State>()[e]) && !touche_une_progressive(pop, e)) {
            candidates.push_back(e);
        }
    }
    const EpisodeId e = choose(candidates);
    pop.get_mut<episodes::Wage>()[e] = Cents{-draw(1, 1'000'000)};
    return {std::move(pop), e};
}

/// Épisode hors emploi : salaire strictement positif (donc pas négatif).
Mutation wage_outside_employment(Population pop) {
    std::vector<EpisodeId> candidates;
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        if (!is_employment(pop.get<episodes::State>()[e])) {
            candidates.push_back(e);
        }
    }
    const EpisodeId e = choose(candidates);
    pop.get_mut<episodes::Wage>()[e] = Cents{draw(1, 1'000'000)};
    return {std::move(pop), e};
}

/// Greffe : le retraité isolé (sans autre lien, un seul épisode) naît de 1 à 30
/// jours trop tard pour avoir l'âge minimal au début de sa retraite. Il reste
/// majeur, né avant l'épisode, et le début reste un 1er du mois.
Mutation retirement_before_min_age(Population pop, const Graft& g) {
    const auto groups = episode_groups(pop);
    const EpisodeId e = groups[g.lone_retiree].front();
    const Date start = pop.get<episodes::Start>()[e];
    pop.get_mut<persons::BirthDate>()[g.lone_retiree] =
        plus_days(add_years(start, -kBounds.min_liquidation_age), draw(1, 30));
    return {std::move(pop), e};
}

/// Seul épisode d'une personne, en retraite : début retardé de 1 à 27 jours, donc
/// hors du 1er du mois. Il reste après l'âge minimal, seul (pas de trou), avant sa
/// fin (ou avant la date d'observation s'il est en cours) : rien d'autre ne change.
Mutation retirement_not_first_of_month(Population pop) {
    const auto groups = episode_groups(pop);
    const auto start = pop.get<episodes::Start>();
    const auto end = pop.get<episodes::End>();
    const auto k = draw(1, 27);
    std::vector<EpisodeId> candidates;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (groups[p].size() != 1) {
            continue;
        }
        const EpisodeId e = groups[p].back();
        const Date moved = plus_days(start[e], k);
        if (pop.get<episodes::State>()[e] == EpisodeState::Retirement &&
            (end[e] ? moved < *end[e] : moved <= pop.as_of())) {
            candidates.push_back(e);
        }
    }
    const EpisodeId e = choose(candidates);
    pop.get_mut<episodes::Start>()[e] = plus_days(start[e], k);
    pop.get_mut<persons::DateDepart>()[pop.get<episodes::Person>()[e]] = pop.get<episodes::Start>()[e];
    return {std::move(pop), e};
}

/// Date de départ fausse, ou d'une personne sans épisode Retirement, ou effacée.
Mutation date_depart_mismatch(Population pop) {
    const PersonId p = choose(rows_of<Persons>(pop));
    std::optional<Date>& depart = pop.get_mut<persons::DateDepart>()[p];
    if (depart && coin()) {
        depart = std::nullopt;
    } else {
        depart = plus_days(depart.value_or(pop.as_of()), draw(1, 400) * (coin() ? 1 : -1));
    }
    return {std::move(pop), p};
}

/// Retraite en cours d'une personne vivante, fermée à une date de ]début, as_of] et suivie d'un
/// épisode en cours ni privé, ni en retraite.
Mutation episode_after_depart(Population pop) {
    const auto start = pop.get<episodes::Start>();
    std::vector<EpisodeId> candidates;
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        if (pop.get<episodes::State>()[e] == EpisodeState::Retirement && !pop.get<episodes::End>()[e] &&
            start[e] < pop.as_of()) {
            candidates.push_back(e);
        }
    }
    const EpisodeId e = choose(candidates);
    const Date d = plus_days(start[e], draw(1, (pop.as_of() - start[e]).count()));
    pop.get_mut<episodes::End>()[e] = d;
    std::vector<EpisodeState> interdits;
    for (int s = 1; s <= static_cast<int>(kEpisodeStateCount); ++s) {
        const auto etat = static_cast<EpisodeState>(s);
        if (etat != EpisodeState::Retirement && etat != EpisodeState::EmploymentPrivate) {
            interdits.push_back(etat);
        }
    }
    const EpisodeId suite = add_episode(pop, pop.get<episodes::Person>()[e], d, std::nullopt, choose(interdits), Cents{0});
    return {std::move(pop), suite};
}

/// Quotité nulle, négative ou au-delà du temps plein ; ou temps partiel hors emploi.
Mutation quotite_out_of_range(Population pop) {
    auto candidates = rows_of<Episodes>(pop);
    std::erase_if(candidates, [&](EpisodeId e) { return touche_une_progressive(pop, e); });
    const EpisodeId e = choose(candidates);
    const bool partiel = !is_employment(pop.get<episodes::State>()[e]) && coin();
    const auto k = static_cast<std::int32_t>(partiel ? draw(1, 99) : (coin() ? draw(101, 200) : draw(-100, 0)));
    pop.get_mut<episodes::Quotite>()[e] = Quotite{k};
    return {std::move(pop), e};
}

/// Deux épisodes consécutifs d'une personne, le premier terminé et long d'au moins
/// deux jours : sa fin est avancée, sans atteindre son début. Le second commence
/// alors après la fin de tous les précédents. Fin plus précoce : rien d'autre ne change.
Mutation episode_gap(Population pop) {
    const auto groups = episode_groups(pop);
    const auto start = pop.get<episodes::Start>();
    const auto end = pop.get<episodes::End>();
    std::vector<std::pair<EpisodeId, EpisodeId>> candidates;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const auto g = groups[p];
        for (std::size_t i = 1; i < g.size(); ++i) {
            const EpisodeId prev = g[i - 1];
            if (end[prev] && (*end[prev] - start[prev]).count() >= 2 && !touche_une_progressive(pop, prev)) {
                candidates.emplace_back(prev, g[i]);
            }
        }
    }
    const auto [prev, next] = choose(candidates);
    const auto length = (*end[prev] - start[prev]).count();
    pop.get_mut<episodes::End>()[prev] = plus_days(*end[prev], -draw(1, length - 1));
    return {std::move(pop), next};
}

/// Épisode en cours d'une personne vivante, commencé avant la date d'observation :
/// fermé à une date de ]début, as_of]. Aucun épisode ne le suit.
Mutation alive_without_open_episode(Population pop) {
    const auto groups = episode_groups(pop);
    const auto start = pop.get<episodes::Start>();
    std::vector<EpisodeId> candidates;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const auto g = groups[p];
        if (!g.empty() && !pop.get<persons::DeathDate>()[p] && !pop.get<episodes::End>()[g.back()] &&
            start[g.back()] < pop.as_of()) {
            candidates.push_back(g.back());
        }
    }
    const EpisodeId e = choose(candidates);
    const auto room = (pop.as_of() - start[e]).count();
    pop.get_mut<episodes::End>()[e] = plus_days(start[e], draw(1, room));
    const PersonId p = pop.get<episodes::Person>()[e];
    return {std::move(pop), p};
}

// --- Droits annuels (DroitsRg, DroitsAgircArrco, DroitsFp) -----------------------------------

/// Première et dernière année de droits de chaque personne (ordre des lignes).
template <class Tag, class PersonCol>
auto first_and_last_droits(const Population& pop) {
    using RowId = typename Tag::row_id;
    const auto groups = group_by<PersonCol>(pop.table<Tag>(), pop.size<Persons>());
    std::pair<std::vector<RowId>, std::vector<RowId>> out;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (!groups[p].empty()) {
            out.first.push_back(groups[p].front());
            out.second.push_back(groups[p].back());
        }
    }
    return out;
}

/// Dernière année repoussée à l'année d'observation ou au-delà, ou première année
/// avancée avant la naissance : l'ordre strictement croissant est préservé.
template <class Tag, class PersonCol, class YearCol>
Mutation droits_year_out_of_range(Population pop) {
    const auto [first, last] = first_and_last_droits<Tag, PersonCol>(pop);
    if (coin()) {
        const auto d = choose(last);
        pop.get_mut<YearCol>()[d] = pop.first_unsimulated_year() + years{static_cast<int>(draw(0, 3))};
        return {std::move(pop), d};
    }
    const auto d = choose(first);
    const Date birth = pop.get<persons::BirthDate>()[pop.get<PersonCol>()[d]];
    pop.get_mut<YearCol>()[d] = year_of(birth) - years{static_cast<int>(draw(1, 3))};
    return {std::move(pop), d};
}

/// Copie de la dernière année d'une personne : même année deux fois.
Mutation droits_rg_year_order(Population pop) {
    const DroitsRgId d = choose(first_and_last_droits<DroitsRg, droits_rg::Person>(pop).second);
    const DroitsRgId copy =
        add_droits_rg(pop, pop.get<droits_rg::Person>()[d], pop.get<droits_rg::Year>()[d],
                      pop.get<droits_rg::SalairePorteAuCompte>()[d], pop.get<droits_rg::TrimestresCotises>()[d],
                      pop.get<droits_rg::TrimestresAssimiles>()[d], pop.get<droits_rg::TrimestresAvpf>()[d]);
    return {std::move(pop), copy};
}

Mutation droits_agirc_arrco_year_order(Population pop) {
    namespace aa = droits_agirc_arrco;
    const DroitsAgircArrcoId d = choose(first_and_last_droits<DroitsAgircArrco, aa::Person>(pop).second);
    const DroitsAgircArrcoId copy =
        add_droits_agirc_arrco(pop, pop.get<aa::Person>()[d], pop.get<aa::Year>()[d], pop.get<aa::PointsTranche1>()[d],
                               pop.get<aa::PointsTranche2>()[d]);
    return {std::move(pop), copy};
}

Mutation points_negative(Population pop) {
    const DroitsAgircArrcoId d = choose(rows_of<DroitsAgircArrco>(pop));
    const CentiPoints negatif{-draw(1, 100'000)};
    if (coin()) {
        pop.get_mut<droits_agirc_arrco::PointsTranche1>()[d] = negatif;
    } else {
        pop.get_mut<droits_agirc_arrco::PointsTranche2>()[d] = negatif;
    }
    return {std::move(pop), d};
}

Mutation droits_fp_year_order(Population pop) {
    const DroitsFpId d = choose(first_and_last_droits<DroitsFp, droits_fp::Person>(pop).second);
    const DroitsFpId copy = add_droits_fp(pop, pop.get<droits_fp::Person>()[d], pop.get<droits_fp::Year>()[d],
                                          pop.get<droits_fp::Traitement>()[d],
                                          pop.get<droits_fp::JoursSedentaires>()[d],
                                          pop.get<droits_fp::JoursActifs>()[d], pop.get<droits_fp::Trimestres>()[d]);
    return {std::move(pop), copy};
}

/// Une borne de la ligne franchie : montant, jours de chaque catégorie, total des jours ou
/// trimestres.
Mutation droits_fp_inconsistent(Population pop) {
    const DroitsFpId d = choose(rows_of<DroitsFp>(pop));
    auto traitement = pop.get_mut<droits_fp::Traitement>();
    auto sedentaires = pop.get_mut<droits_fp::JoursSedentaires>();
    auto actifs = pop.get_mut<droits_fp::JoursActifs>();
    auto trimestres = pop.get_mut<droits_fp::Trimestres>();
    switch (draw(0, 11)) {
        case 7: pop.get_mut<droits_fp::JoursLiquidables>()[d] = CentiJours{-draw(0, 100)}; break;
        case 8: pop.get_mut<droits_fp::JoursLiquidables>()[d] += CentiJours{draw(1, 100)}; break;
        case 9:  // à temps plein, un traitement au-dessus du perçu
            pop.get_mut<droits_fp::TraitementTempsPlein>()[d] += Cents{draw(1, 100'000)};
            break;
        case 10: pop.get_mut<droits_fp::TraitementTempsPlein>()[d] = traitement[d] - Cents{draw(1, 100)}; break;
        case 0: traitement[d] = Cents{-draw(1, 100'000)}; break;
        case 1:  // total inchangé : un seul nombre négatif
            actifs[d] = sedentaires[d] + actifs[d] + Jours{1};
            sedentaires[d] = Jours{-1};
            break;
        case 2:
            sedentaires[d] = sedentaires[d] + actifs[d] + Jours{1};
            actifs[d] = Jours{-1};
            break;
        case 3:
            sedentaires[d] = Jours{0};
            actifs[d] = Jours{0};
            break;
        case 4: {  // un jour de plus que l'année n'en a
            const int annee = pop.get<droits_fp::Year>()[d].is_leap() ? 366 : 365;
            sedentaires[d] = Jours{annee + 1} - actifs[d];
            break;
        }
        case 5: trimestres[d] = Trimestres{-1}; break;
        case 6:  // points négatifs, ou acquis avant 2005
            pop.get_mut<droits_fp::PointsRafp>()[d] =
                CentiPoints{pop.get<droits_fp::Year>()[d] < Year{2005} && coin() ? 1 : -draw(1, 100'000)};
            break;
        default: trimestres[d] = Trimestres{5}; break;
    }
    return {std::move(pop), d};
}

/// Versant sans service, ou services sans versant.
Mutation versant_mismatch(Population pop) {
    auto versant = pop.get_mut<persons::Versant>();
    std::vector<PersonId> avec;
    std::vector<PersonId> sans;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        (versant[p] ? avec : sans).push_back(p);
    }
    if (coin()) {
        const PersonId p = choose(avec);
        versant[p] = std::nullopt;
        return {std::move(pop), p};
    }
    const PersonId p = choose(sans);
    versant[p] = coin() ? VersantFp::Etat : VersantFp::TerritorialHospitalier;
    return {std::move(pop), p};
}

/// Début d'activité d'une personne qui n'a pas encore 21 ans révolus dans l'année, ou qui n'a
/// aucun trimestre à la fin de l'année de l'âge désigné.
Mutation debut_activite_inconsistent(Population pop) {
    std::vector<std::optional<Year>> premiere(pop.size<Persons>());
    const auto noter = [&](PersonId p, Year y) {
        std::optional<Year>& a = premiere[p.value()];
        a = a ? std::min(*a, y) : y;
    };
    for (const DroitsRgId d : pop.table<DroitsRg>().row_ids()) {
        noter(pop.get<droits_rg::Person>()[d], pop.get<droits_rg::Year>()[d]);
    }
    for (const DroitsFpId d : pop.table<DroitsFp>().row_ids()) {
        noter(pop.get<droits_fp::Person>()[d], pop.get<droits_fp::Year>()[d]);
    }
    std::vector<std::pair<PersonId, DebutAvant>> impossibles;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const Year ne = year_of(pop.get<persons::BirthDate>()[p]);
        for (const DebutAvant d : {DebutAvant::Ans16, DebutAvant::Ans17, DebutAvant::Ans18, DebutAvant::Ans20, DebutAvant::Ans21}) {
            const std::optional<Year>& a = premiere[p.value()];
            if (ne + std::chrono::years{21} >= pop.first_unsimulated_year() || !a ||
                *a > ne + std::chrono::years{static_cast<int>(d)}) {
                impossibles.emplace_back(p, d);
            }
        }
    }
    const auto [p, d] = choose(impossibles);
    pop.get_mut<persons::DebutActivite>()[p] = d;
    return {std::move(pop), p};
}

/// Départ pour carrière longue d'une personne qui n'a pas de début d'activité, ou qui n'est ni
/// partie, ni sur le point de partir.
Mutation depart_anticipe_inconsistent(Population pop) {
    std::vector<PersonId> impossibles;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (!pop.get<persons::DebutActivite>()[p] ||
            (!pop.get<persons::DateDepart>()[p] && !pop.get<persons::PlannedRetirement>()[p])) {
            impossibles.push_back(p);
        }
    }
    const PersonId p = choose(impossibles);
    pop.get_mut<persons::DepartAnticipe>()[p] = DepartAnticipe::CarriereLongue;
    return {std::move(pop), p};
}

Mutation trimestres_out_of_range(Population pop) {
    const DroitsRgId d = choose(rows_of<DroitsRg>(pop));
    const auto k = static_cast<std::int32_t>(draw(1, 4));
    // De parent au foyer avant que l'assurance existe.
    if (const auto annee = pop.get<droits_rg::Year>()[d]; annee < Year{1972} && coin()) {
        pop.get_mut<droits_rg::TrimestresCotises>()[d] = Trimestres{0};
        pop.get_mut<droits_rg::TrimestresAssimiles>()[d] = Trimestres{0};
        pop.get_mut<droits_rg::TrimestresAvpf>()[d] = Trimestres{1};
        return {std::move(pop), d};
    }
    // Somme > 4 (en portant l'un des trois à 4 + k) ou l'un des trois négatif.
    auto cotises = pop.get_mut<droits_rg::TrimestresCotises>();
    auto assimiles = pop.get_mut<droits_rg::TrimestresAssimiles>();
    auto avpf = pop.get_mut<droits_rg::TrimestresAvpf>();
    auto& cible = coin() ? cotises[d] : coin() ? assimiles[d] : avpf[d];
    cible = coin() ? Trimestres{4 + k} : Trimestres{-k};
    return {std::move(pop), d};
}

Mutation salaire_porte_au_compte_negative(Population pop) {
    const DroitsRgId d = choose(rows_of<DroitsRg>(pop));
    pop.get_mut<droits_rg::SalairePorteAuCompte>()[d] = Cents{-draw(1, 1'000'000)};
    return {std::move(pop), d};
}

// --- Pensions ---------------------------------------------------------------------

std::vector<PensionId> pensions_of_kind(const Population& pop, PensionKind kind) {
    std::vector<PensionId> out;
    for (const PensionId pn : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Kind>()[pn] == kind) {
            out.push_back(pn);
        }
    }
    return out;
}

/// Nouvelle date d'effet. La fin du coefficient temporaire suit : une seule incohérence à la fois.
void deplacer_effet(Population& pop, PensionId pn, Date effet) {
    Date& debut = pop.get_mut<pensions::Start>()[pn];
    pop.get_mut<pensions::FinCoefficientTemporaire>()[pn] += effet - debut;
    debut = effet;
}

/// Date d'effet d'un droit propre avancée juste avant l'âge minimal : plus tôt, donc
/// toujours avant le décès et la date d'observation. (Une réversion avancée avant la
/// majorité précéderait aussi le décès de l'assuré : test direct dans test_validate.cpp.)
Mutation pension_before_min_age(Population pop) {
    const PensionId pn = choose(pensions_of_kind(pop, PensionKind::DroitPropre));
    const Date birth = pop.get<persons::BirthDate>()[pop.get<pensions::Person>()[pn]];
    deplacer_effet(pop, pn, plus_days(add_years(birth, kBounds.min_liquidation_age), -draw(1, 30)));
    return {std::move(pop), pn};
}

/// Pension d'une personne vivante : date d'effet future.
Mutation pension_after_as_of(Population pop) {
    std::vector<PensionId> candidates;
    for (const PensionId pn : pop.table<Pensions>().row_ids()) {
        if (!pop.get<persons::DeathDate>()[pop.get<pensions::Person>()[pn]]) {
            candidates.push_back(pn);
        }
    }
    const PensionId pn = choose(candidates);
    deplacer_effet(pop, pn, plus_days(pop.as_of(), draw(1, 30)));
    return {std::move(pop), pn};
}

/// Pension d'une personne décédée avant la date d'observation : date d'effet
/// entre le décès (exclu) et la date d'observation (incluse).
Mutation pension_after_death(Population pop) {
    std::vector<PensionId> candidates;
    for (const PensionId pn : pop.table<Pensions>().row_ids()) {
        const auto death = pop.get<persons::DeathDate>()[pop.get<pensions::Person>()[pn]];
        if (death && *death < pop.as_of()) {
            candidates.push_back(pn);
        }
    }
    const PensionId pn = choose(candidates);
    const Date death = *pop.get<persons::DeathDate>()[pop.get<pensions::Person>()[pn]];
    const auto span = static_cast<std::int64_t>((pop.as_of() - death).count());
    deplacer_effet(pop, pn, plus_days(death, draw(1, span)));
    return {std::move(pop), pn};
}

Mutation pension_amount_negative(Population pop) {
    const PensionId pn = choose(rows_of<Pensions>(pop));
    pop.get_mut<pensions::MonthlyAmount>()[pn] = Cents{-draw(1, 100'000)};
    return {std::move(pop), pn};
}

Mutation pension_amount_at_start_negative(Population pop) {
    const PensionId pn = choose(rows_of<Pensions>(pop));
    pop.get_mut<pensions::AmountAtStart>()[pn] = Cents{-draw(1, 100'000)};
    return {std::move(pop), pn};
}

/// Pension de base ou surcote négative, une fois sur deux chacune.
Mutation pension_component_negative(Population pop) {
    const PensionId pn = choose(rows_of<Pensions>(pop));
    const Cents x{-draw(1, 100'000)};
    if (draw(0, 1) == 0) {
        pop.get_mut<pensions::BaseAmount>()[pn] = x;
    } else {
        pop.get_mut<pensions::SurcoteAmount>()[pn] = x;
    }
    return {std::move(pop), pn};
}

Mutation pension_base_taux_plein_below_base(Population pop) {
    const PensionId pn = choose(rows_of<Pensions>(pop));
    pop.get_mut<pensions::BaseAmountTauxPlein>()[pn] = pop.get<pensions::BaseAmount>()[pn] - Cents{draw(1, 100'000)};
    return {std::move(pop), pn};
}

/// Complément du minimum contributif négatif, supérieur à la pension, ou sur une réversion.
Mutation pension_minimum_inconsistent(Population pop) {
    if (coin()) {
        const PensionId pn = choose(rows_of<Pensions>(pop));
        pop.get_mut<pensions::MinimumAmount>()[pn] = Cents{-draw(1, 100'000)};
        return {std::move(pop), pn};
    }
    const PensionId pn = choose(rows_of<Pensions>(pop));
    pop.get_mut<pensions::MinimumAmount>()[pn] = pop.get<pensions::MonthlyAmount>()[pn] + Cents{draw(1, 100'000)};
    return {std::move(pop), pn};
}

/// Capital sur une pension du régime général, avec ou sans montant mensuel.
Mutation pension_capital_inconsistent(Population pop) {
    const PensionId pn = choose(rows_of<Pensions>(pop));
    pop.get_mut<pensions::Capital>()[pn] = Cents{coin() ? draw(1, 100'000) : -draw(1, 100'000)};
    return {std::move(pop), pn};
}

/// Trimestres manquants négatifs, ou sur une réversion.
Mutation pension_trimestres_manquants_inconsistent(Population pop) {
    const bool propre = coin();
    const PensionId pn = choose(pensions_of_kind(pop, propre ? PensionKind::DroitPropre : PensionKind::Reversion));
    pop.get_mut<pensions::TrimestresManquants>()[pn] = Trimestres{static_cast<int>(propre ? -draw(1, 40) : draw(1, 40))};
    return {std::move(pop), pn};
}

/// Montant entier ou plancher sur une pension définitive ; ou retraite progressive faussée d'une
/// seule façon.
Mutation pension_progressive_inconsistent(Population pop) {
    const PensionId pn = choose(pensions_of_kind(pop, PensionKind::DroitPropre));
    if (coin()) {
        if (coin()) {
            pop.get_mut<pensions::MontantEntier>()[pn] = Cents{draw(1, 100'000)};
        } else {
            pop.get_mut<pensions::Plancher>()[pn] = Cents{draw(1, 100'000)};
        }
        return {std::move(pop), pn};
    }
    const Regime regime = coin() ? Regime::Rg : Regime::Sre;
    const PensionId r = add_pension_progressive(pop, pop.get<pensions::Person>()[pn], regime,
                                                pop.get<pensions::Start>()[pn], Cents{40'000}, Cents{100'000},
                                                Cents{regime == Regime::Rg ? 90'000 : 0});
    switch (draw(0, 4)) {
        case 0: pop.get_mut<pensions::MontantEntier>()[r] = Cents{draw(0, 39'999)}; break;
        case 1: pop.get_mut<pensions::MonthlyAmount>()[r] += Cents{draw(1, 1'000)}; break;
        case 2: pop.get_mut<pensions::BaseAmountTauxPlein>()[r] += Cents{draw(1, 1'000)}; break;
        case 3: pop.get_mut<pensions::SurcoteAmount>()[r] = Cents{draw(1, 1'000)}; break;
        default:
            pop.get_mut<pensions::Plancher>()[r] = Cents{regime == Regime::Rg ? -draw(1, 1'000) : draw(1, 1'000)};
            break;
    }
    return {std::move(pop), r};
}

/// Date de fin sur une pension du régime général, encore servie ou non.
Mutation pension_end_inconsistent(Population pop) {
    const PensionId pn = choose(rows_of<Pensions>(pop));
    pop.get_mut<pensions::End>()[pn] = plus_days(pop.get<pensions::Start>()[pn], draw(-30, 30));
    return {std::move(pop), pn};
}

/// Points, coefficient, majoration ou coefficient temporaire sur une pension du régime général.
Mutation pension_points_inconsistent(Population pop) {
    const PensionId pn = choose(rows_of<Pensions>(pop));
    switch (draw(0, 4)) {
        case 0: pop.get_mut<pensions::Points>()[pn] += CentiPoints{draw(1, 100'000)}; break;
        case 1: pop.get_mut<pensions::Coefficient>()[pn] += Taux{100'000}; break;
        case 2: pop.get_mut<pensions::CoefficientTemporaire>()[pn] = Taux{coin() ? 90'000 : 110'000}; break;
        case 3:
            pop.get_mut<pensions::FinCoefficientTemporaire>()[pn] =
                plus_days(pop.get<pensions::Start>()[pn], draw(1, 1'000));
            break;
        default: pop.get_mut<pensions::PointsMajoration>()[pn] = CentiPoints{-draw(1, 100'000)}; break;
    }
    return {std::move(pop), pn};
}

/// Copie d'une pension : même (personne, régime, type, origine) ; la copie est signalée.
Mutation pension_duplicate(Population pop) {
    const PensionId pn = choose(pensions_of_kind(pop, coin() ? PensionKind::DroitPropre : PensionKind::Reversion));
    const PersonId p = pop.get<pensions::Person>()[pn];
    const PersonId origin = pop.get<pensions::Origin>()[pn];
    const Date start = pop.get<pensions::Start>()[pn];
    const Cents amount = pop.get<pensions::MonthlyAmount>()[pn];
    const PensionId copy = origin == p ? add_pension(pop, p, start, amount) : add_reversion(pop, p, origin, start, amount);
    return {std::move(pop), copy};
}

/// Droit propre attribué à une autre personne, ou réversion d'un assuré vivant ou de soi-même.
Mutation pension_origin_mismatch(Population pop, const Graft& g) {
    const bool reversion = coin();
    const PensionId pn = choose(pensions_of_kind(pop, reversion ? PensionKind::Reversion : PensionKind::DroitPropre));
    pop.get_mut<pensions::Origin>()[pn] = reversion && coin() ? pop.get<pensions::Person>()[pn] : g.lone;
    return {std::move(pop), pn};
}

// --- Droits à réversion -------------------------------------------------------------

Mutation droits_reversion_duplicate(Population pop) {
    const DroitsReversionId r = choose(rows_of<DroitsReversion>(pop));
    const DroitsReversionId copy =
        add_droits_reversion(pop, pop.get<droits_reversion::Person>()[r], pop.get<droits_reversion::Origin>()[r],
                             pop.get<droits_reversion::DateEffet>()[r]);
    return {std::move(pop), copy};
}

Mutation droits_reversion_origin_alive(Population pop, const Graft& g) {
    const DroitsReversionId r = choose(rows_of<DroitsReversion>(pop));
    pop.get_mut<droits_reversion::Origin>()[r] = coin() ? g.lone : pop.get<droits_reversion::Person>()[r];
    return {std::move(pop), r};
}

/// Une seule incohérence, tirée parmi celles que l'invariant énumère.
Mutation droits_reversion_inconsistent(Population pop) {
    const DroitsReversionId r = choose(rows_of<DroitsReversion>(pop));
    const bool open = pop.get<droits_reversion::DateEffet>()[r].has_value();
    switch (draw(0, 11)) {
        case 0:
            pop.get_mut<droits_reversion::Etat>()[r] =
                open ? EtatDroitReversion::EnAttente : EtatDroitReversion::Revisable;
            break;
        case 1: pop.get_mut<droits_reversion::Etat>()[r] = EtatDroitReversion::Eteinte; break;  // sans date définitive
        case 2: pop.get_mut<droits_reversion::MontantReduit>()[r] = Cents{draw(1, 100'000)}; break;
        case 3: pop.get_mut<droits_reversion::BaseAmountTauxPlein>()[r] = Cents{draw(0, 99'999)}; break;
        case 4: pop.get_mut<droits_reversion::ServiAnnee>()[r] = Cents{-draw(1, 100'000)}; break;
        // Propres aux régimes publics, ou sans ligne du tout (Agirc-Arrco).
        case 5: pop.get_mut<droits_reversion::Etat>()[r] = EtatDroitReversion::Suspendue; break;
        case 6: pop.get_mut<droits_reversion::MajorationAmount>()[r] = Cents{draw(1, 100'000)}; break;
        case 7: pop.get_mut<droits_reversion::Regime>()[r] = Regime::AgircArrco; break;
        case 8: pop.get_mut<droits_reversion::Regime>()[r] = Regime::Cnracl; break;  // avec une durée du défunt
        case 9: pop.get_mut<droits_reversion::Kind>()[r] = PensionKind::DroitPropre; break;
        case 10: pop.get_mut<droits_reversion::Kind>()[r] = PensionKind::ReversionNouvelle; break;  // de même
        default: pop.get_mut<droits_reversion::DureeAssurance>()[r] = Trimestres{-1}; break;
    }
    return {std::move(pop), r};
}

// --- Allocations (ASPA) ------------------------------------------------------------

/// Une seule incohérence, tirée parmi celles que l'invariant énumère ; jamais de
/// chevauchement : aucune période n'est allongée du côté d'une autre.
Mutation allocation_inconsistent(Population pop) {
    std::vector<AllocationId> closes;
    std::vector<AllocationId> ouvertes;
    for (const AllocationId r : pop.table<Allocations>().row_ids()) {
        (pop.get<allocations::End>()[r] ? closes : ouvertes).push_back(r);
    }
    const AllocationId ouverte = choose(ouvertes);
    const AllocationId close = choose(closes);
    switch (draw(0, 6)) {
        case 0: pop.get_mut<allocations::MonthlyAmount>()[ouverte] = Cents{-draw(0, 100)}; return {std::move(pop), ouverte};
        case 1: pop.get_mut<allocations::MonthlyAmount>()[close] = Cents{draw(1, 100)}; return {std::move(pop), close};
        case 2:  // hors d'un 1er janvier
            pop.get_mut<allocations::Start>()[ouverte] = plus_days(pop.get<allocations::Start>()[ouverte], -1);
            return {std::move(pop), ouverte};
        case 3:  // après la date d'observation
            pop.get_mut<allocations::Start>()[ouverte] = add_years(pop.as_of(), years{1});
            return {std::move(pop), ouverte};
        case 4:  // période vide
            pop.get_mut<allocations::End>()[close] = pop.get<allocations::Start>()[close];
            return {std::move(pop), close};
        case 5:  // fin hors d'un 1er janvier
            pop.get_mut<allocations::End>()[close] = plus_days(*pop.get<allocations::End>()[close], -1);
            return {std::move(pop), close};
        default: {  // avant l'âge minimal
            const PersonId jeune = add_person(pop, add_household(pop), add_years(pop.as_of(), -years{50}));
            const AllocationId r = add_allocation(pop, jeune, pop.as_of(), Cents{10'000});
            return {std::move(pop), r};
        }
    }
}

/// Copie d'une période, donc chevauchement ; la copie est signalée.
Mutation allocation_overlap(Population pop) {
    const AllocationId r = choose(rows_of<Allocations>(pop));
    const std::optional<Date> end = pop.get<allocations::End>()[r];
    const AllocationId copy =
        add_allocation(pop, pop.get<allocations::Person>()[r], pop.get<allocations::Start>()[r], Cents{10'000}, end);
    return {std::move(pop), copy};
}

// --- Cumul d'un emploi et d'une retraite -------------------------------------------

/// Année avant le départ, ou non encore simulée.
Mutation reduction_cumul_year_out_of_range(Population pop) {
    const ReductionCumulId r = choose(rows_of<ReductionsCumul>(pop));
    pop.get_mut<reductions_cumul::Year>()[r] =
        coin() ? pop.first_unsimulated_year() + years{draw(0, 3)} : pop.first_unsimulated_year() - years{draw(10, 20)};
    return {std::move(pop), r};
}

Mutation reduction_cumul_duplicate(Population pop) {
    const ReductionCumulId r = choose(rows_of<ReductionsCumul>(pop));
    const ReductionCumulId copie = add_reduction_cumul(pop, pop.get<reductions_cumul::Person>()[r],
                                                       pop.get<reductions_cumul::Year>()[r], Cents{100'000}, Cents{0});
    return {std::move(pop), copie};
}

/// Une seule incohérence par cas. La ligne 0 de la greffe suit les nouvelles règles, l'autre les
/// anciennes.
Mutation reduction_cumul_inconsistent(Population pop) {
    std::vector<ReductionCumulId> anciennes;
    std::vector<ReductionCumulId> nouvelles;
    for (const ReductionCumulId r : pop.table<ReductionsCumul>().row_ids()) {
        (pop.get<reductions_cumul::Regle>()[r] == RegleCumul::Anciennes ? anciennes : nouvelles).push_back(r);
    }
    const ReductionCumulId a = choose(anciennes);
    const ReductionCumulId b = choose(nouvelles);
    MoisCivils juin;
    juin.ajouter(std::chrono::June);
    switch (draw(0, 7)) {
        case 0: pop.get_mut<reductions_cumul::ReductionBase>()[a] = Cents{-draw(1, 100'000)}; return {std::move(pop), a};
        case 1: pop.get_mut<reductions_cumul::ReductionComplementaire>()[b] = Cents{-draw(1, 100)}; return {std::move(pop), b};
        case 2: pop.get_mut<reductions_cumul::Revenu>()[a] = Cents{coin() ? 0 : -draw(1, 100)}; return {std::move(pop), a};
        case 3: pop.get_mut<reductions_cumul::SuspensionBase>()[a] = Cents{draw(1, 100)}; return {std::move(pop), a};
        case 4: pop.get_mut<reductions_cumul::MoisSuspendus>()[a] = juin; return {std::move(pop), a};
        case 5: pop.get_mut<reductions_cumul::SuspensionBase>()[b] = Cents{draw(1, 100)}; return {std::move(pop), b};
        case 6:
            pop.get_mut<reductions_cumul::MoisSuspendus>()[b] = juin;
            pop.get_mut<reductions_cumul::SuspensionBase>()[b] = Cents{-draw(1, 100)};
            return {std::move(pop), b};
        default:
            pop.get_mut<reductions_cumul::ReductionBase>()[b] = pop.get<reductions_cumul::Revenu>()[b] + Cents{draw(1, 100)};
            return {std::move(pop), b};
    }
}

// --- Droits en cumul intégral et nouvelle pension -----------------------------------

/// Année non encore simulée ; le premier jour suit.
Mutation droits_cumul_year_out_of_range(Population pop) {
    const DroitsCumulId r = choose(rows_of<DroitsCumul>(pop));
    const Year y = pop.first_unsimulated_year() + years{draw(0, 3)};
    pop.get_mut<droits_cumul::Year>()[r] = y;
    pop.get_mut<droits_cumul::Debut>()[r] = first_day_of(y);
    return {std::move(pop), r};
}

Mutation droits_cumul_duplicate(Population pop) {
    const DroitsCumulId r = choose(rows_of<DroitsCumul>(pop));
    const DroitsCumulId copie = add_droits_cumul(pop, pop.get<droits_cumul::Person>()[r], pop.get<droits_cumul::Debut>()[r],
                                                 Cents{100'000}, Trimestres{1}, Jours{90}, CentiPoints{100});
    return {std::move(pop), copie};
}

/// Une seule incohérence, tirée parmi celles que l'invariant énumère.
Mutation droits_cumul_inconsistent(Population pop) {
    const DroitsCumulId r = choose(rows_of<DroitsCumul>(pop));
    switch (draw(0, 5)) {
        case 0: pop.get_mut<droits_cumul::Debut>()[r] = first_day_of(pop.get<droits_cumul::Year>()[r] + years{1}); break;
        case 1: pop.get_mut<droits_cumul::Debut>()[r] = plus_days(first_day_of(pop.get<droits_cumul::Year>()[r]), -1); break;
        case 2: pop.get_mut<droits_cumul::SalairePorteAuCompte>()[r] = Cents{-draw(1, 100'000)}; break;
        case 3: pop.get_mut<droits_cumul::TrimestresCotises>()[r] = Trimestres{static_cast<int>(coin() ? -draw(1, 4) : draw(5, 8))}; break;
        case 4: pop.get_mut<droits_cumul::Jours>()[r] = Jours{static_cast<int>(coin() ? -draw(1, 30) : draw(361, 366))}; break;
        default: pop.get_mut<droits_cumul::Points>()[r] = CentiPoints{-draw(1, 100'000)}; break;
    }
    return {std::move(pop), r};
}

/// Nouvelle pension d'un bénéficiaire de droits, faussée d'une seule façon.
Mutation nouvelle_pension_inconsistent(Population pop) {
    const DroitsCumulId d = rows_of<DroitsCumul>(pop).back();
    const PersonId p = pop.get<droits_cumul::Person>()[d];
    const bool complementaire = coin();
    const PensionId r = add_nouvelle_pension(pop, p, pop.as_of(), Cents{5'000}, CentiPoints{complementaire ? 4'500 : 0});
    switch (draw(0, 2)) {
        case 0: pop.get_mut<pensions::MonthlyAmount>()[r] += Cents{draw(1, 1'000)}; break;
        case 1:
            if (complementaire) {
                pop.get_mut<pensions::Coefficient>()[r] = Taux{90'000};
            } else {
                pop.get_mut<pensions::SurcoteAmount>()[r] = Cents{draw(1, 1'000)};
            }
            break;
        default:
            if (complementaire) {
                pop.get_mut<pensions::PointsMajoration>()[r] = CentiPoints{draw(1, 1'000)};
            } else {
                pop.get_mut<pensions::Regime>()[r] = Regime::Cnracl;
            }
            break;
    }
    return {std::move(pop), r};
}

// --- Journal d'alignement -------------------------------------------------------

/// Copie d'une ligne : même bande, donc chevauchement ; la copie est signalée.
/// Elle est par ailleurs cohérente (copie d'une ligne valide).
Mutation alignment_log_overlap(Population pop) {
    const AlignmentLogId r = choose(rows_of<AlignmentLog>(pop));
    const auto& t = pop.table<AlignmentLog>();
    const AlignmentLogId copy = pop.table<AlignmentLog>().append(
        Field<alignment_log::Year>{t.get<alignment_log::Year>()[r]},
        Field<alignment_log::Event>{t.get<alignment_log::Event>()[r]},
        Field<alignment_log::Sex>{t.get<alignment_log::Sex>()[r]},
        Field<alignment_log::AgeMin>{t.get<alignment_log::AgeMin>()[r]},
        Field<alignment_log::AgeMax>{t.get<alignment_log::AgeMax>()[r]},
        Field<alignment_log::Exposed>{t.get<alignment_log::Exposed>()[r]},
        Field<alignment_log::Target>{t.get<alignment_log::Target>()[r]},
        Field<alignment_log::Realized>{t.get<alignment_log::Realized>()[r]},
        Field<alignment_log::Theta>{t.get<alignment_log::Theta>()[r]},
        Field<alignment_log::Status>{t.get<alignment_log::Status>()[r]});
    return {std::move(pop), copy};
}

/// Une seule incohérence, sans toucher aux âges (donc pas de chevauchement) :
/// θ non positif, réalisé ≠ cible pour un statut Aligned, ou année non encore simulée.
Mutation alignment_log_inconsistent(Population pop) {
    const AlignmentLogId r = choose(rows_of<AlignmentLog>(pop));
    switch (draw(0, 2)) {
        case 0:
            pop.get_mut<alignment_log::Theta>()[r] = coin() ? 0.0 : -static_cast<double>(draw(1, 10));
            break;
        case 1:
            pop.get_mut<alignment_log::Realized>()[r] = pop.get<alignment_log::Target>()[r] + Count{draw(1, 5)};
            break;
        default:
            break;
    }
    if (pop.get<alignment_log::Theta>()[r] > 0.0 &&
        pop.get<alignment_log::Realized>()[r] == pop.get<alignment_log::Target>()[r]) {
        // Troisième cas : année non encore simulée. WriteOnce interdit l'écriture
        // aux modules, pas aux tests.
        pop.get_mut<alignment_log::Year>()[r] = pop.first_unsimulated_year() + years{draw(0, 3)};
    }
    return {std::move(pop), r};
}

// --- Départ planifié ------------------------------------------------------------

/// Départ planifié invalide, sur une personne sans épisode ni droits (aucun autre
/// contrôle ne lit la colonne) :
///   - la personne isolée de 30 ans, sous l'âge minimal, à une date quelconque de l'année ;
///   - le parent isolé de 70 ans, à une date hors du 1er du mois ou hors de l'année ;
///   - le retraité isolé, déjà en retraite, au 1er d'un mois de l'année.
Mutation planned_retirement_invalid(Population pop, const Graft& g) {
    const Date a = pop.as_of();
    const auto first_of_month = [a](int k) { return first_of_month_plus(a, std::chrono::months{k}); };
    PersonId p;
    Date d;
    switch (draw(0, 2)) {
        case 0:
            p = g.lone;
            d = plus_days(a, draw(-30, 400));
            break;
        case 1:
            p = g.lone_parent;
            d = coin() ? plus_days(first_of_month(static_cast<int>(draw(0, 11))), draw(1, 27))
                       : first_of_month(coin() ? -static_cast<int>(draw(1, 12)) : static_cast<int>(draw(12, 24)));
            break;
        default:
            p = g.lone_retiree;
            d = first_of_month(static_cast<int>(draw(0, 11)));
            break;
    }
    pop.get_mut<persons::PlannedRetirement>()[p] = d;
    return {std::move(pop), p};
}

/// Effet au régime général planifié à tort, chaque cas par une seule condition :
///   - sans départ : parent isolé de 70 ans, à une date possible ;
///   - avant le départ planifié de ce même parent ;
///   - hors du 1er du mois ou hors de l'année : retraité isolé, sans pension ;
///   - pension déjà servie ;
///   - retraité décédé, sans pension.
Mutation planned_effet_rg_invalid(Population pop, const Graft& g) {
    const Date a = pop.as_of();
    const auto first_of_month = [a](int k) { return first_of_month_plus(a, std::chrono::months{k}); };
    const auto month = [&](int lo, int hi) { return first_of_month(static_cast<int>(draw(lo, hi))); };
    PersonId p;
    Date d;
    switch (draw(0, 4)) {
        case 0:
            p = g.lone_parent;
            d = month(0, 11);
            break;
        case 1:
            p = g.lone_parent;
            d = month(0, 5);
            pop.get_mut<persons::PlannedRetirement>()[p] = month(6, 11);
            break;
        case 2:
            p = g.lone_retiree;
            d = coin() ? plus_days(month(0, 11), draw(1, 27)) : (coin() ? month(-12, -1) : month(12, 24));
            break;
        case 3:
            p = g.pensioner;
            d = month(0, 11);
            break;
        default:
            p = add_person(pop, add_household(pop), add_years(a, years{-70}), add_years(a, years{-1}));
            add_episode(pop, p, add_years(a, years{-5}), add_years(a, years{-1}), EpisodeState::Retirement, Cents{0});
            d = month(0, 11);
            break;
    }
    pop.get_mut<persons::PlannedEffetRg>()[p] = d;
    return {std::move(pop), p};
}

/// Personne de 65 ans, à temps plein dans le même emploi depuis 30 ans.
PersonId salarie_de_65_ans(Population& pop, Date fin_exclue = Date::max()) {
    const Date a = pop.as_of();
    const PersonId p = add_person(pop, add_household(pop), add_years(a, years{-65}));
    const std::optional<Date> fin = fin_exclue == Date::max() ? std::nullopt : std::optional{fin_exclue};
    add_episode(pop, p, add_years(a, years{-30}), fin, EpisodeState::EmploymentPrivate, Cents{3'000'000});
    return p;
}

/// Retraite progressive planifiée à tort, chaque cas par une seule condition (avant 2026, elles
/// s'ajoutent à l'année).
Mutation planned_progressive_invalid(Population pop, const Graft& g) {
    const Date a = pop.as_of();
    const auto month = [&](int lo, int hi) { return first_of_month_plus(a, std::chrono::months{static_cast<int>(draw(lo, hi))}); };
    PersonId p;
    Date d = month(0, 11);
    switch (draw(0, 5)) {
        case 0:  // hors du 1er, ou de l'année
            p = salarie_de_65_ans(pop);
            d = coin() ? plus_days(d, draw(1, 27)) : (coin() ? month(-12, -1) : month(12, 24));
            break;
        case 1:  // part la même année
            p = salarie_de_65_ans(pop);
            pop.get_mut<persons::PlannedRetirement>()[p] = month(0, 11);
            break;
        case 2:  // déjà partie
            p = g.lone_retiree;
            break;
        case 3: {  // sans emploi
            const Date fin = plus_days(a, -draw(1, 300));
            p = salarie_de_65_ans(pop, fin);
            add_episode(pop, p, fin, std::nullopt, EpisodeState::UnemploymentCompensated, Cents{0});
            break;
        }
        case 4: {  // sortie d'une première retraite progressive, puis réembauchée
            const Date debut = first_of_month_plus(a, std::chrono::months{-20});
            if (year_of(debut) < kPremiereAnneeProgressive) {
                p = g.lone_retiree;
                break;
            }
            p = salarie_de_65_ans(pop, debut);
            const Date reprise = first_of_month_plus(debut, std::chrono::months{1});
            add_episode(pop, p, debut, reprise, EpisodeState::EmploymentPrivate, Cents{1'500'000}, Quotite{50});
            add_episode(pop, p, reprise, std::nullopt, EpisodeState::EmploymentPrivate, Cents{2'000'000});
            break;
        }
        default:  // décédée
            p = add_person(pop, add_household(pop), add_years(a, years{-65}), add_years(a, years{-1}));
            add_episode(pop, p, add_years(a, years{-30}), add_years(a, years{-1}), EpisodeState::EmploymentPrivate,
                        Cents{3'000'000});
            break;
    }
    pop.get_mut<persons::PlannedProgressive>()[p] = d;
    return {std::move(pop), p};
}

/// Temps partiel d'avant le départ : quelconque, ou retraite progressive dont une seule condition est
/// fausse (avant 2026, l'année l'est aussi).
Mutation emploi_progressif_inconsistent(Population pop) {
    const Date a = pop.as_of();
    if (coin()) {
        // Personnes sans retraite progressive : la seconde serait signalée aussi.
        std::vector<char> deja(pop.size<Persons>(), 0);
        for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
            if (pop.get<episodes::Quotite>()[e] != kTempsPlein) {
                deja[pop.get<episodes::Person>()[e].value()] = 1;
            }
        }
        std::vector<EpisodeId> candidates;
        for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
            const std::optional<Date> depart = pop.get<persons::DateDepart>()[pop.get<episodes::Person>()[e]];
            if (deja[pop.get<episodes::Person>()[e].value()] == 0 &&
                is_employment(pop.get<episodes::State>()[e]) && (!depart || pop.get<episodes::Start>()[e] < *depart) &&
                pop.get<episodes::Wage>()[e] > Cents{0}) {
                candidates.push_back(e);
            }
        }
        const EpisodeId e = choose(candidates);
        pop.get_mut<episodes::Quotite>()[e] = Quotite{static_cast<std::int32_t>(draw(1, 99))};
        return {std::move(pop), e};
    }
    Date debut = first_of_month_plus(a, std::chrono::months{-static_cast<int>(draw(3, 12))});
    Cents salaire{1'800'000};
    EpisodeState etat = EpisodeState::EmploymentPrivate;
    const auto cas = draw(0, 3);
    if (cas == 0) {
        debut = plus_days(debut, draw(1, 20));
    } else if (cas == 1) {
        salaire = Cents{3'000'000};
    } else if (cas == 2) {
        etat = EpisodeState::EmploymentFpSedentaire;
    }
    if (cas < 3 || year_of(debut) < kPremiereAnneeProgressive) {
        const PersonId p = salarie_de_65_ans(pop, debut);
        const EpisodeId e = add_episode(pop, p, debut, std::nullopt, etat, salaire, Quotite{60});
        return {std::move(pop), e};
    }
    // Une seconde fois, après un retour au temps plein.
    const Date premiere = first_of_month_plus(a, std::chrono::months{-12});
    const PersonId q = salarie_de_65_ans(pop, year_of(premiere) < kPremiereAnneeProgressive ? debut : premiere);
    if (year_of(premiere) >= kPremiereAnneeProgressive) {
        const Date retour = first_of_month_plus(premiere, std::chrono::months{4});
        debut = first_of_month_plus(premiere, std::chrono::months{8});
        add_episode(pop, q, premiere, retour, etat, salaire, Quotite{60});
        add_episode(pop, q, retour, debut, etat, Cents{3'000'000});
    }
    const EpisodeId e = add_episode(pop, q, debut, std::nullopt, etat, salaire, Quotite{60});
    return {std::move(pop), e};
}

// --- Recherche d'un partenaire ----------------------------------------------------

/// Recherche invalide, sur une personne ajoutée ou sans autre lien que ses unions :
///   - après la date d'observation, ou avant la majorité (personne isolée de 30 ans) ;
///   - pendant l'union en cours du couple isolé, à une date quelconque ;
///   - avant la fin d'une union (séparation il y a 10 ans) ;
///   - personne décédée.
Mutation search_since_invalid(Population pop, const Graft& g) {
    const Date a = pop.as_of();
    const auto ago = [a](int n) { return add_years(a, years{-n}); };
    PersonId p = g.lone;
    Date d;
    switch (draw(0, 4)) {
        case 0: d = plus_days(a, draw(1, 400)); break;
        case 1: d = plus_days(ago(12), -draw(1, 400)); break;
        case 2:
            p = coin() ? g.ongoing_x : g.ongoing_y;
            d = plus_days(a, -draw(0, 9000));
            break;
        case 3: {
            p = add_person(pop, add_household(pop), ago(50), std::nullopt, Sex::Male);
            const PersonId q = add_person(pop, add_household(pop), ago(48));
            add_union(pop, p, q, ago(20), ago(10), UnionEndReason::Separation);
            d = plus_days(ago(10), -draw(1, 4000));
            break;
        }
        default:
            p = add_person(pop, add_household(pop), ago(60), ago(5));
            d = plus_days(ago(5), draw(-1000, 1000));
            break;
    }
    pop.get_mut<persons::SearchSince>()[p] = d;
    return {std::move(pop), p};
}

// --- Ménages ----------------------------------------------------------------------

/// Couple en cours sans autre lien : l'un des deux change de ménage.
Mutation union_split_household(Population pop, const Graft& g) {
    pop.get_mut<persons::Household>()[coin() ? g.ongoing_x : g.ongoing_y] = add_household(pop);
    return {std::move(pop), g.ongoing_union};
}

/// Enfant de 11 à 17 ans dans un autre ménage que son seul parent vivant ; une
/// fois sur deux, il reste dans celui de son autre parent, décédé.
Mutation minor_away_from_parents(Population pop, const Graft& g) {
    const Date a = pop.as_of();
    const auto ago = [a](std::int64_t n) { return add_years(a, years{-static_cast<int>(n)}); };
    const HouseholdId elsewhere = add_household(pop);
    const PersonId c = add_person(pop, elsewhere, ago(draw(11, 17)));
    if (coin()) {
        const PersonId dead = add_person(pop, elsewhere, ago(50), ago(1));
        add_filiation(pop, dead, c);
    }
    add_filiation(pop, g.lone_parent, c);
    return {std::move(pop), c};
}

/// Arrivée après la date d'observation, avant la naissance, après le décès, ou après le premier épisode.
Mutation arrivee_inconsistent(Population pop) {
    const Date a = pop.as_of();
    const Date birth = add_years(a, years{-30});
    const int cas = static_cast<int>(draw(0, 3));
    const Date mort = add_years(a, years{-2});
    const PersonId p = add_person(pop, add_household(pop), birth, cas == 2 ? std::optional<Date>{mort} : std::nullopt);
    Date d = plus_days(a, draw(1, 30));
    if (cas == 1) {
        d = plus_days(birth, -draw(1, 30));
    } else if (cas == 2) {
        d = plus_days(mort, draw(1, 30));
    } else if (cas == 3) {
        const Date debut = add_years(a, years{-10});
        add_episode(pop, p, debut, std::nullopt, EpisodeState::Inactivity, Cents{0});
        d = plus_days(debut, draw(1, 30));
    }
    pop.get_mut<persons::Arrivee>()[p] = d;
    return {std::move(pop), p};
}

// --- Journal de l'appariement -----------------------------------------------------

/// Ligne datée d'une année non encore simulée, effectif négatif, ou bilan faux.
Mutation matching_log_inconsistent(Population pop) {
    const MatchingLogId r = choose(rows_of<MatchingLog>(pop));
    switch (draw(0, 2)) {
        case 0: pop.get_mut<matching_log::Year>()[r] = pop.first_unsimulated_year() + years{draw(0, 3)}; break;
        case 1: {
            const Count n{draw(1, 5)};  // bilan juste, mais un effectif négatif
            pop.get_mut<matching_log::Deceased>()[r] = Count{0} - n;
            pop.get_mut<matching_log::Remaining>()[r] = pop.get<matching_log::Remaining>()[r] + n;
            break;
        }
        default: pop.get_mut<matching_log::Matched>()[r] = pop.get<matching_log::Matched>()[r] + Count{draw(1, 5)};
    }
    return {std::move(pop), r};
}

// --- Journal législatif ---------------------------------------------------------

/// Ligne datée d'une année non encore simulée.
Mutation legislation_log_inconsistent(Population pop) {
    const LegislationLogId r = choose(rows_of<LegislationLog>(pop));
    pop.get_mut<legislation_log::Year>()[r] = pop.first_unsimulated_year() + years{draw(0, 3)};
    return {std::move(pop), r};
}

}  // namespace

Mutation mutate(InvariantId id, Population pop) {
    const Graft g = graft(pop);
    // switch sans default : -Wswitch (-Werror) signale un invariant sans mutateur.
    switch (id) {
        case InvariantId::PersonHouseholdRef: return break_reference<persons::Household>(std::move(pop));
        case InvariantId::UnionPartnerARef: return break_reference<unions::PartnerA>(std::move(pop));
        case InvariantId::UnionPartnerBRef: return break_reference<unions::PartnerB>(std::move(pop));
        case InvariantId::FiliationParentRef: return break_reference<filiations::Parent>(std::move(pop));
        case InvariantId::FiliationChildRef: return break_reference<filiations::Child>(std::move(pop));
        case InvariantId::EpisodePersonRef: return break_reference<episodes::Person>(std::move(pop));
        case InvariantId::DroitsRgPersonRef: return break_reference<droits_rg::Person>(std::move(pop));
        case InvariantId::PensionPersonRef: return break_reference<pensions::Person>(std::move(pop));
        case InvariantId::LegislationLogPersonRef: return break_reference<legislation_log::Person>(std::move(pop));
        case InvariantId::PensionOriginRef: return break_reference<pensions::Origin>(std::move(pop));
        case InvariantId::DroitsReversionPersonRef:
            return break_reference<droits_reversion::Person>(std::move(pop));
        case InvariantId::DroitsReversionOriginRef:
            return break_reference<droits_reversion::Origin>(std::move(pop));
        case InvariantId::PlannedRetirementInvalid: return planned_retirement_invalid(std::move(pop), g);
        case InvariantId::PlannedProgressiveInvalid: return planned_progressive_invalid(std::move(pop), g);
        case InvariantId::EffetSalaireOutOfRange: {
            const PersonId p = add_person(pop, add_household(pop), add_years(pop.as_of(), std::chrono::years{-30}));
            pop.get_mut<persons::EffetSalaire>()[p] = kEffetSalaireMax + MilliLog{1};
            return {std::move(pop), p};
        }
        case InvariantId::ArriveeInconsistent: return arrivee_inconsistent(std::move(pop));
        case InvariantId::RangAvpfOutOfRange: {
            const PersonId p = add_person(pop, add_household(pop), add_years(pop.as_of(), std::chrono::years{-30}));
            pop.get_mut<persons::RangAvpf>()[p] = coin() ? kRangAvpfMax + Taux{1} : Taux{-1};
            return {std::move(pop), p};
        }
        case InvariantId::InaptitudeInconsistent: {
            const PersonId p = add_person(pop, add_household(pop), add_years(pop.as_of(), std::chrono::years{-30}));
            const Date debut = first_day_of(year_of(pop.as_of()) + std::chrono::years{10});
            const bool sans_debut = coin();
            pop.get_mut<persons::Inaptitude>()[p] = Inaptitude::Inapte;
            pop.get_mut<persons::DebutInaptitude>()[p] =
                sans_debut ? std::nullopt : std::optional{debut + std::chrono::days{1}};
            return {std::move(pop), p};
        }
        case InvariantId::EmploiProgressifInconsistent: return emploi_progressif_inconsistent(std::move(pop));
        case InvariantId::PlannedEffetRgInvalid: return planned_effet_rg_invalid(std::move(pop), g);
        case InvariantId::SearchSinceInvalid: return search_since_invalid(std::move(pop), g);
        case InvariantId::UnionSplitHousehold: return union_split_household(std::move(pop), g);
        case InvariantId::MinorAwayFromParents: return minor_away_from_parents(std::move(pop), g);
        case InvariantId::MatchingLogInconsistent: return matching_log_inconsistent(std::move(pop));
        case InvariantId::LegislationLogInconsistent: return legislation_log_inconsistent(std::move(pop));
        case InvariantId::AgeOutOfRange: return age_out_of_range(std::move(pop));
        case InvariantId::DeathDateOutOfRange: return death_date_out_of_range(std::move(pop));
        case InvariantId::UnionSamePerson: return union_same_person(std::move(pop));
        case InvariantId::UnionEmpty: return union_empty(std::move(pop));
        case InvariantId::UnionAfterAsOf: return union_after_as_of(std::move(pop));
        case InvariantId::UnionEndReasonMismatch: return union_end_reason_mismatch(std::move(pop));
        case InvariantId::UnionWidowhoodWithoutDeath: return union_widowhood_without_death(std::move(pop));
        case InvariantId::UnionPartnerNotAdult: return union_partner_not_adult(std::move(pop), g);
        case InvariantId::UnionPartnerDeadDuringUnion: return union_partner_dead_during_union(std::move(pop), g);
        case InvariantId::UnionOverlap: return union_overlap(std::move(pop), g);
        case InvariantId::UnionMarriageOutOfRange: return union_marriage_out_of_range(std::move(pop));
        case InvariantId::ParentAgeGap: return parent_age_gap(std::move(pop), g);
        case InvariantId::FiliationDuplicate: return filiation_duplicate(std::move(pop));
        case InvariantId::EpisodeEmpty: return episode_empty(std::move(pop));
        case InvariantId::EpisodeBeforeBirth: return episode_before_birth(std::move(pop));
        case InvariantId::EpisodeAfterDeath: return episode_after_death(std::move(pop));
        case InvariantId::EpisodeAfterAsOf: return episode_after_as_of(std::move(pop));
        case InvariantId::EpisodeOverlap: return episode_overlap(std::move(pop));
        case InvariantId::EpisodeOrder: return episode_order(std::move(pop));
        case InvariantId::EpisodeWageNegative: return episode_wage_negative(std::move(pop));
        case InvariantId::WageOutsideEmployment: return wage_outside_employment(std::move(pop));
        case InvariantId::RetirementBeforeMinAge: return retirement_before_min_age(std::move(pop), g);
        case InvariantId::RetirementNotFirstOfMonth: return retirement_not_first_of_month(std::move(pop));
        case InvariantId::DroitsRgYearOutOfRange:
            return droits_year_out_of_range<DroitsRg, droits_rg::Person, droits_rg::Year>(std::move(pop));
        case InvariantId::DroitsRgYearOrder: return droits_rg_year_order(std::move(pop));
        case InvariantId::TrimestresOutOfRange: return trimestres_out_of_range(std::move(pop));
        case InvariantId::SalairePorteAuCompteNegative: return salaire_porte_au_compte_negative(std::move(pop));
        case InvariantId::PensionBeforeMinAge: return pension_before_min_age(std::move(pop));
        case InvariantId::PensionAfterAsOf: return pension_after_as_of(std::move(pop));
        case InvariantId::PensionAfterDeath: return pension_after_death(std::move(pop));
        case InvariantId::PensionAmountNegative: return pension_amount_negative(std::move(pop));
        case InvariantId::PensionAmountAtStartNegative: return pension_amount_at_start_negative(std::move(pop));
        case InvariantId::PensionComponentNegative: return pension_component_negative(std::move(pop));
        case InvariantId::PensionBaseTauxPleinBelowBase: return pension_base_taux_plein_below_base(std::move(pop));
        case InvariantId::PensionMinimumInconsistent: return pension_minimum_inconsistent(std::move(pop));
        case InvariantId::PensionCapitalInconsistent: return pension_capital_inconsistent(std::move(pop));
        case InvariantId::PensionEndInconsistent: return pension_end_inconsistent(std::move(pop));
        case InvariantId::PensionPointsInconsistent: return pension_points_inconsistent(std::move(pop));
        case InvariantId::PensionDuplicate: return pension_duplicate(std::move(pop));
        case InvariantId::PensionOriginMismatch: return pension_origin_mismatch(std::move(pop), g);
        case InvariantId::DroitsReversionDuplicate: return droits_reversion_duplicate(std::move(pop));
        case InvariantId::DroitsReversionOriginAlive: return droits_reversion_origin_alive(std::move(pop), g);
        case InvariantId::DroitsReversionInconsistent: return droits_reversion_inconsistent(std::move(pop));
        case InvariantId::DroitsAgircArrcoPersonRef:
            return break_reference<droits_agirc_arrco::Person>(std::move(pop));
        case InvariantId::DroitsAgircArrcoYearOutOfRange:
            return droits_year_out_of_range<DroitsAgircArrco, droits_agirc_arrco::Person, droits_agirc_arrco::Year>(
                std::move(pop));
        case InvariantId::DroitsAgircArrcoYearOrder: return droits_agirc_arrco_year_order(std::move(pop));
        case InvariantId::PointsNegative: return points_negative(std::move(pop));
        case InvariantId::DroitsFpPersonRef: return break_reference<droits_fp::Person>(std::move(pop));
        case InvariantId::DroitsFpYearOutOfRange:
            return droits_year_out_of_range<DroitsFp, droits_fp::Person, droits_fp::Year>(std::move(pop));
        case InvariantId::DroitsFpYearOrder: return droits_fp_year_order(std::move(pop));
        case InvariantId::DroitsFpInconsistent: return droits_fp_inconsistent(std::move(pop));
        case InvariantId::VersantMismatch: return versant_mismatch(std::move(pop));
        case InvariantId::DebutActiviteInconsistent: return debut_activite_inconsistent(std::move(pop));
        case InvariantId::DepartAnticipeInconsistent: return depart_anticipe_inconsistent(std::move(pop));
        case InvariantId::DateDepartMismatch: return date_depart_mismatch(std::move(pop));
        case InvariantId::EpisodeAfterDepart: return episode_after_depart(std::move(pop));
        case InvariantId::QuotiteOutOfRange: return quotite_out_of_range(std::move(pop));
        case InvariantId::PensionTrimestresManquantsInconsistent:
            return pension_trimestres_manquants_inconsistent(std::move(pop));
        case InvariantId::PensionProgressiveInconsistent: return pension_progressive_inconsistent(std::move(pop));
        case InvariantId::ReductionCumulPersonRef:
            return break_reference<reductions_cumul::Person>(std::move(pop));
        case InvariantId::ReductionCumulYearOutOfRange: return reduction_cumul_year_out_of_range(std::move(pop));
        case InvariantId::ReductionCumulDuplicate: return reduction_cumul_duplicate(std::move(pop));
        case InvariantId::ReductionCumulInconsistent: return reduction_cumul_inconsistent(std::move(pop));
        case InvariantId::DroitsCumulPersonRef: return break_reference<droits_cumul::Person>(std::move(pop));
        case InvariantId::DroitsCumulYearOutOfRange: return droits_cumul_year_out_of_range(std::move(pop));
        case InvariantId::DroitsCumulDuplicate: return droits_cumul_duplicate(std::move(pop));
        case InvariantId::DroitsCumulInconsistent: return droits_cumul_inconsistent(std::move(pop));
        case InvariantId::NouvellePensionInconsistent: return nouvelle_pension_inconsistent(std::move(pop));
        case InvariantId::AllocationPersonRef: return break_reference<allocations::Person>(std::move(pop));
        case InvariantId::AllocationInconsistent: return allocation_inconsistent(std::move(pop));
        case InvariantId::AllocationOverlap: return allocation_overlap(std::move(pop));
        case InvariantId::EpisodeGap: return episode_gap(std::move(pop));
        case InvariantId::AliveWithoutOpenEpisode: return alive_without_open_episode(std::move(pop));
        case InvariantId::AlignmentLogOverlap: return alignment_log_overlap(std::move(pop));
        case InvariantId::AlignmentLogInconsistent: return alignment_log_inconsistent(std::move(pop));
        // Invariants d'avant rejeu : contrôlés par validate(PopulationBeforeReplay)
        // seulement, testés dans tests/population/test_synthetic.cpp.
        case InvariantId::DroitsRgBeforeReplay:
        case InvariantId::PensionBeforeReplay:
        case InvariantId::DroitsReversionBeforeReplay:
        case InvariantId::DroitsAgircArrcoBeforeReplay:
        case InvariantId::AllocationBeforeReplay:
        case InvariantId::DroitsFpBeforeReplay:
        case InvariantId::ReductionCumulBeforeReplay:
        case InvariantId::DroitsCumulBeforeReplay:
            RC_FAIL("invariant d'avant rejeu : pas de mutateur sur Population");
        // Cohérence épisodes ↔ droits : contrôlée par validate_droits, testée
        // directement dans tests/population/test_validate_droits.cpp (la greffe et
        // le générateur produisent des droits sans lien avec les épisodes).
        case InvariantId::DroitsRgMissingYear:
        case InvariantId::DroitsRgOutsideHistory:
        case InvariantId::RetirementWithoutPension:
        case InvariantId::PensionWithoutRetirement:
        case InvariantId::ReversionWithoutDroit:
        case InvariantId::DroitsReversionWithoutPension:
        case InvariantId::DroitsReversionWithoutMarriage:
        case InvariantId::DroitsRgWithoutPrivateActivity:
        case InvariantId::DroitsAgircArrcoMissingYear:
        case InvariantId::DroitsAgircArrcoOutsideHistory:
        case InvariantId::DroitsFpMissingYear:
        case InvariantId::DroitsFpOutsideHistory:
        case InvariantId::PensionPubliqueMismatch:
        case InvariantId::PensionRafpMismatch:
        case InvariantId::ReversionPubliqueMismatch:
        case InvariantId::ReversionPubliqueNonSuspendue:
        case InvariantId::ReductionCumulMissing:
        case InvariantId::ReductionCumulOutsideHistory:
        case InvariantId::DroitsCumulOutsideHistory:
        case InvariantId::NouvellePensionWithoutDroits:
        case InvariantId::PensionProgressiveMismatch:
        case InvariantId::EmploiProgressifSansPension:
        case InvariantId::PensionAgircArrcoMissing:
        case InvariantId::PensionAgircArrcoWithoutDroits:
        case InvariantId::ReversionAgircArrcoWithoutMarriage:
            RC_FAIL("invariant de cohérence des droits : pas de mutateur");
    }
    std::abort();
}

}  // namespace microsim::testing
