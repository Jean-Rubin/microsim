// Retraite non absorbante (J4 bis, tâche 4) : un emploi privé après le départ, puis un retour en
// retraite, ne changent rien aux départs, aux droits ni aux pensions propres. C'est
// persons::DateDepart qui dit qu'une personne est partie, jamais son dernier épisode.
//
// Ces tests greffent de tels emplois, avant le rejeu ou pendant la simulation, et comparent à la même
// population sans greffe. Ceux que Transitions tire (J4 bis, tâche 5) : test_cumul_emploi.cpp.

#include "support/engine_support.hpp"
#include "support/essai_naif.hpp"
#include "support/person_trajectory.hpp"
#include "support/population_gen.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/departure.hpp"
#include "microsim/engine/schedule.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/carriere_effective.hpp"
#include "microsim/output/tables.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;
using legislation::AuditFinding;
using legislation::AuditKind;

constexpr rng::Seed kSeed{20'204};
constexpr PersonId kP{0};
constexpr Cents kSalaire{2'400'000};
constexpr Quotite kMiTemps{50};
constexpr auto kPrive = EpisodeState::EmploymentPrivate;
constexpr auto kRetraite = EpisodeState::Retirement;

constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

Population rejouer(Population pop) {
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, reference_legislation(), DepartureParams{}, kSeed,
                            rng::Replication{0});
    REQUIRE(r.has_value());
    return std::move(*r);
}

std::vector<AuditFinding> audit(const Population& pop) {
    return legislation::audit_legislation(pop, reference_legislation());
}

void controler(const Population& pop) {
    CHECK(describe(validate(pop)) == describe({}));
    CHECK(describe(validate_droits(pop)) == describe({}));
    CHECK(audit(pop).empty());
}

/// Simule jusqu'à `last_year` ; `controles` : invariants et audit de chaque année.
template <class S, class Modules>
void simuler(Population& pop, const Scheduler<S, Population, Modules>& scheduler, Year last_year, bool controles) {
    const auto r = simulate(pop, scheduler,
                            SimulationOptions{.seed = kSeed,
                                              .last_year = last_year,
                                              .validate = controles ? ValidateEachYear::Yes : ValidateEachYear::No,
                                              .audit = controles ? &reference_legislation() : nullptr});
    INFO((r ? std::string{"ok"} : std::to_string(static_cast<int>(r.error().year)) + " : " +
                                      describe(r.error().violations) + ", " + std::to_string(r.error().audit.size()) +
                                      " écarts d'audit"));
    REQUIRE(r.has_value());
}

/// Ce que la personne ne doit qu'à sa propre carrière : tout, sauf ses épisodes, sauf la
/// réversion et l'ASPA, dont les ressources comptent le salaire d'un retraité, sauf la réduction de
/// ses pensions, qui ne change pas leur montant dû, et sauf ce que donne un cumul intégral, tenu à
/// part : ses droits et sa nouvelle pension.
PersonRecord droits_propres(PersonRecord r) {
    r.episodes.clear();
    r.droits_reversion.clear();
    r.allocations.clear();
    r.reductions_cumul.clear();
    r.droits_cumul.clear();
    std::erase_if(r.pensions, [](const auto& x) { return std::get<1>(x) != PensionKind::DroitPropre; });
    return r;
}

/// Départs de chaque année, comme les sorties les comptent.
std::vector<std::int64_t> departs_par_an(const Population& pop, Year premiere, Year derniere) {
    std::vector<std::int64_t> out;
    for (Year y = premiere; y <= derniere; y += years{1}) {
        output::YearlyTables t{output::RunKeys{.scenario = "essai"}, false};
        t.before_year(pop);
        t.add_year(pop, y);
        const output::TableData& a = t.aggregates();
        const auto c = std::ranges::find(a.columns, "departures", &output::ColumnData::name);
        REQUIRE(c != a.columns.end());
        std::int64_t total = 0;
        for (const std::int64_t n : std::get<output::Int64Data>(c->values).v) {
            total += n;
        }
        out.push_back(total);
    }
    return out;
}

/// Coupe la retraite en cours, ou close par le décès : un emploi privé [de, a), puis de nouveau la
/// retraite s'il reste du temps. Sans `a`, l'emploi dure autant que la retraite.
void reprendre_un_emploi(Population& pop, EpisodeId retraite, Date de, std::optional<Date> a) {
    const PersonId p = pop.get<episodes::Person>()[retraite];
    const std::optional<Date> fin = pop.get<episodes::End>()[retraite];
    REQUIRE(de > pop.get<episodes::Start>()[retraite]);
    pop.get_mut<episodes::End>()[retraite] = de;
    add_episode(pop, p, de, a ? a : fin, kPrive, kSalaire, kMiTemps);
    if (a) {
        add_episode(pop, p, *a, fin, kRetraite, Cents{0});
    }
}

/// Emplois de retraités avant T0, pour les vivants ou pour les morts : l'année du départ, avec ou
/// sans retour en retraite, ou à mi-parcours. Rend leur nombre.
std::size_t greffer(Population& pop, bool morts) {
    std::vector<EpisodeId> retraites;
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        if (pop.get<episodes::State>()[e] == kRetraite &&
            pop.get<persons::DeathDate>()[pop.get<episodes::Person>()[e]].has_value() == morts) {
            retraites.push_back(e);
        }
    }
    std::size_t k = 0;
    for (const EpisodeId e : retraites) {
        const Date depart = pop.get<episodes::Start>()[e];
        const auto duree = (pop.get<episodes::End>()[e].value_or(pop.as_of()) - depart).count();
        if (duree < 60) {
            continue;
        }
        switch (k++ % 3) {
            case 0: reprendre_un_emploi(pop, e, depart + days{10}, std::nullopt); break;
            case 1: reprendre_un_emploi(pop, e, depart + days{10}, depart + days{20 + duree / 2}); break;
            default: reprendre_un_emploi(pop, e, depart + days{duree / 2}, std::nullopt); break;
        }
    }
    return k;
}

/// Emplois de retraités pendant la simulation, à la fin de l'année : trois retraités sur quatre
/// reprennent dix jours après leur départ, et l'un des trois cesse un mois plus tard ; il
/// recommence deux ans après.
struct Reprises {
    using access = Access<Reads<persons::DateDepart, persons::DeathDate, episodes::Person, episodes::Start,
                                episodes::State>,
                          Writes<episodes::End>, Appends<Episodes>>;

    void run(View<access> v, const YearContext& ctx) const noexcept {
        const Date fin = first_day_of(ctx.year + years{1});
        std::vector<EpisodeId> dernier(v.read<persons::DateDepart>().size(), EpisodeId::invalid());
        for (const EpisodeId e : v.rows<Episodes>()) {
            dernier[v.read<episodes::Person>()[e].value()] = e;
        }
        for (const PersonId p : v.rows<Persons>()) {
            const std::optional<Date> depart = v.read<persons::DateDepart>()[p];
            const EpisodeId e = dernier[p.value()];
            if (!depart || p.value() % 4 == 0 || v.read<episodes::State>()[e] != kRetraite) {
                continue;
            }
            const std::optional<Date> deces = v.read<persons::DeathDate>()[p];
            const Date limite = deces ? std::min(*deces, fin) : fin;
            const bool cesse = p.value() % 4 == 1;
            if (year_of(*depart) == ctx.year) {
                ajouter(v, p, e, *depart + days{10}, cesse ? std::optional{*depart + days{40}} : std::nullopt, limite, deces);
            } else if (cesse && year_of(*depart) + years{2} == ctx.year) {
                ajouter(v, p, e, first_day_of(ctx.year) + days{14}, std::nullopt, limite, deces);
            }
        }
    }

private:
    static void ajouter(View<access> v, PersonId p, EpisodeId retraite, Date de, std::optional<Date> a, Date limite,
                        std::optional<Date> deces) {
        if (de >= limite) {
            return;
        }
        if (a && *a >= limite) {
            a = std::nullopt;
        }
        v.write<episodes::End>()[retraite] = de;
        v.append<Episodes>(Field<episodes::Person>{p}, Field<episodes::Start>{de}, Field<episodes::End>{a ? a : deces},
                           Field<episodes::State>{kPrive}, Field<episodes::Wage>{kSalaire},
                           Field<episodes::Quotite>{kMiTemps});
        if (a) {
            v.append<Episodes>(Field<episodes::Person>{p}, Field<episodes::Start>{*a}, Field<episodes::End>{deces},
                               Field<episodes::State>{kRetraite}, Field<episodes::Wage>{Cents{0}},
                               Field<episodes::Quotite>{kTempsPlein});
        }
    }
};

using AvecReprises =
    Schedule<InitialColumns, Step<Stage::Transitions, Transitions>, Step<Stage::Unions, MarcheMatrimonial>,
             Step<Stage::Matching, PartnerMatching>, Step<Stage::DatedEvents, Births>,
             Step<Stage::Households, HouseholdDynamics>, Step<Stage::AnnualSummary, Reprises>,
             Step<Stage::Legislation, legislation::LegislationRg>,
             Step<Stage::Allocations, legislation::AllocationsAspa>, Step<Stage::Retirement, DepartureSlot>>;

Scheduler<AvecReprises> registre_avec_reprises(const EngineParams& params) {
    const legislation::ContexteRg& ctx = reference_legislation();
    return Scheduler<AvecReprises>{Transitions{params},
                                   MarcheMatrimonial{params},
                                   PartnerMatching{params, ValidationBounds{}},
                                   Births{params, ValidationBounds{}},
                                   HouseholdDynamics{params, ValidationBounds{}},
                                   Reprises{},
                                   legislation::LegislationRg{ctx},
                                   legislation::AllocationsAspa{ctx},
                                   make_departure(params.departure, ctx)};
}

/// Population avec agents dont les départs passés sont des épisodes, sans emploi de retraité, avant le
/// rejeu.
Population partis_avant_rejeu(std::uint32_t households) {
    EngineParams params;
    sans_emploi_de_retraite(params);
    return sans_droits(population_avec_agents(kSeed, households, params)).into_population_for_replay();
}

/// Ce que les greffes couvrent, parmi les personnes qui travaillent après leur départ.
struct Couverture {
    std::size_t cumulants = 0;
    std::size_t meme_annee = 0;     ///< emploi commencé l'année du départ
    std::size_t retours = 0;        ///< de nouveau en retraite, au moins un temps
    std::size_t publiques = 0;      ///< pension publique au départ
    std::size_t effets_tardifs = 0; ///< pension du régime général postérieure à la reprise
    std::size_t rafp_tardives = 0;  ///< de même pour la RAFP
    std::size_t morts_en_emploi = 0;
};

Couverture couverture(const Population& pop) {
    Couverture c;
    for (const PersonRecord& r : person_records(pop)) {
        const std::optional<Date> depart = std::get<11>(r.person);
        const auto emploi = std::ranges::find_if(
            r.episodes, [&](const auto& e) { return depart && std::get<0>(e) > *depart && std::get<2>(e) == kPrive; });
        if (emploi == r.episodes.end()) {
            continue;
        }
        const Date reprise = std::get<0>(*emploi);
        ++c.cumulants;
        c.meme_annee += year_of(reprise) == year_of(*depart) ? 1U : 0U;
        c.retours += std::any_of(emploi, r.episodes.end(), [](const auto& e) { return std::get<2>(e) == kRetraite; }) ? 1U : 0U;
        c.morts_en_emploi += std::get<3>(r.person) && std::get<2>(r.episodes.back()) == kPrive ? 1U : 0U;
        for (const auto& x : r.pensions) {
            if (std::get<1>(x) == PensionKind::DroitPropre) {
                c.publiques += is_public_base(std::get<0>(x)) ? 1U : 0U;
                c.effets_tardifs += std::get<0>(x) == Regime::Rg && std::get<3>(x) > reprise ? 1U : 0U;
                c.rafp_tardives += std::get<0>(x) == Regime::Rafp && std::get<3>(x) > reprise ? 1U : 0U;
            }
        }
    }
    return c;
}

/// Aide-soignant né à `naissance` : privé du 1/10/1978 au 1/1/1990, puis public, et
/// départ le 1/8/2015, avec une pension publique de catégorie active. Il n'a jamais la durée
/// requise : le taux plein du régime général vient avec l'âge, 67 ans depuis la génération 1955. `suite` : ses épisodes d'après le
/// départ, le dernier en cours.
Population aide_soignant(Date naissance, const std::vector<std::pair<Date, EpisodeState>>& suite = {}) {
    Population pop{2020y};
    const PersonId p = add_person(pop, add_household(pop), naissance);
    const Date depart = ymd(2015, 8, 1);
    add_episode(pop, p, ymd(1978, 10, 1), ymd(1990, 1, 1), kPrive, Cents{2'000'000});
    add_episode(pop, p, ymd(1990, 1, 1), depart, EpisodeState::EmploymentFpActive, Cents{2'000'000});
    add_episode(pop, p, depart, suite.empty() ? std::nullopt : std::optional{suite.front().first}, kRetraite, Cents{0});
    for (std::size_t k = 0; k < suite.size(); ++k) {
        add_episode(pop, p, suite[k].first, k + 1 < suite.size() ? std::optional{suite[k + 1].first} : std::nullopt,
                    suite[k].second, is_employment(suite[k].second) ? kSalaire : Cents{0});
    }
    return pop;
}

std::optional<Date> effet_rg(const Population& pop) {
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Regime>()[r] == Regime::Rg) {
            return pop.get<pensions::Start>()[r];
        }
    }
    return std::nullopt;
}

}  // namespace

TEST_CASE("après le départ : emplois de retraités avant T0, sans effet sur les droits propres",
          "[fast][long][engine][apres_depart][omp]") {
    const Population avant = partis_avant_rejeu(100);
    Population greffee = avant;
    REQUIRE(greffer(greffee, false) > 30);
    Population sans = rejouer(avant);
    Population avec = rejouer(std::move(greffee));
    const auto comparer = [&] {
        const auto a = person_records(sans);
        const auto b = person_records(avec);
        REQUIRE(a.size() == b.size());
        for (std::size_t i = 0; i < a.size(); ++i) {
            INFO("personne " << i);
            CHECK(droits_propres(a[i]) == droits_propres(b[i]));
        }
    };
    controler(avec);
    comparer();
    // Personne n'est de nouveau candidat au départ.
    const EssaiNaif naif{avec};
    for (const PersonId p : avec.table<Persons>().row_ids()) {
        if (avec.get<persons::DateDepart>()[p]) {
            CHECK_FALSE(naif.candidat(p, 2020y, DepartureParams{}.age_examen));
        }
    }

    // Puis six ans de simulation : la situation d'un retraité ne change plus, sauf par son décès.
    EngineParams params;
    sans_emploi_de_retraite(params);  // les greffes seules
    const AnnualScheduler registre = make_annual_scheduler(params, reference_legislation());
    simuler(sans, registre, 2025y, false);
    simuler(avec, registre, 2025y, true);
    comparer();
    CHECK(departs_par_an(sans, 2015y, 2025y) == departs_par_an(avec, 2015y, 2025y));

    const Couverture c = couverture(avec);
    CHECK(c.cumulants > 30);
    CHECK(c.meme_annee > 5);
    CHECK(c.retours > 5);
    CHECK(c.publiques > 5);
    CHECK(c.effets_tardifs > 0);
    CHECK(c.morts_en_emploi > 0);
}

TEST_CASE("après le départ : l'emploi de retraité d'un défunt ne change aucune réversion",
          "[fast][long][engine][apres_depart][omp]") {
    const Population avant = partis_avant_rejeu(300);
    Population greffee = avant;
    REQUIRE(greffer(greffee, true) > 10);
    const Population sans = rejouer(avant);
    const Population avec = rejouer(std::move(greffee));
    controler(avec);
    // Tout est identique, épisodes et réductions à part : aucun vivant n'a d'emploi de retraité, et
    // le cumul intégral n'ouvre aucun droit avant 2023.
    auto a = person_records(sans);
    auto b = person_records(avec);
    REQUIRE(a.size() == b.size());
    std::size_t reversions = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        INFO("personne " << i);
        a[i].episodes.clear();
        b[i].episodes.clear();
        CHECK(a[i].reductions_cumul.empty());
        b[i].reductions_cumul.clear();
        CHECK(a[i] == b[i]);
        reversions += a[i].droits_reversion.size();
    }
    CHECK(reversions > 0);
}

namespace {

/// Emplois greffés pendant la simulation, jusqu'à `last_year` : mêmes départs, mêmes droits
/// propres que sans eux. Invariants et audit de chaque année.
Couverture comparer_les_reprises(DepartureModule module, std::uint32_t households, Year last_year) {
    EngineParams params;
    params.departure.module = module;
    sans_emploi_de_retraite(params);  // les greffes seules
    Population sans = population_avec_agents(kSeed, households, params);
    Population avec = sans;
    simuler(sans, make_annual_scheduler(params, reference_legislation()), last_year, false);
    simuler(avec, registre_avec_reprises(params), last_year, true);
    const auto a = person_records(sans);
    const auto b = person_records(avec);
    REQUIRE(a.size() == b.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        INFO("personne " << i);
        CHECK(droits_propres(a[i]) == droits_propres(b[i]));
    }
    CHECK(departs_par_an(sans, 2020y, last_year) == departs_par_an(avec, 2020y, last_year));
    controler(avec);
    return couverture(avec);
}

}  // namespace

TEST_CASE("après le départ : emplois de retraités pendant la simulation, sans effet sur les droits propres",
          "[fast][long][engine][apres_depart][omp]") {
    const Couverture c = comparer_les_reprises(DepartureModule::TauxPlein, 60, 2025y);
    CHECK(c.cumulants > 50);
    CHECK(c.meme_annee > 50);
    CHECK(c.retours > 3);
    CHECK(c.publiques > 10);
    CHECK(c.effets_tardifs > 0);
    CHECK(c.rafp_tardives > 0);
}

TEST_CASE("après le départ : emplois de retraités pendant vingt ans de simulation",
          "[slow][engine][apres_depart][omp]") {
    const auto module = GENERATE(DepartureModule::TauxPlein, DepartureModule::HasardCale);
    const Couverture c = comparer_les_reprises(module, 150, 2039y);
    CAPTURE(module, c.cumulants, c.publiques, c.effets_tardifs, c.rafp_tardives);
    CHECK(c.cumulants > 100);
    CHECK(c.meme_annee > 100);
    CHECK(c.retours > 5);
    CHECK(c.publiques > 20);
    // Avec TauxPlein, un fonctionnaire part rarement avant l'effet de sa pension du régime général : 5 cas.
    CHECK(c.effets_tardifs > (module == DepartureModule::TauxPlein ? 2U : 5U));
    CHECK(c.rafp_tardives > 5);
    CHECK(c.morts_en_emploi > 5);
}

TEST_CASE("après le départ : effet au régime général attendu par un retraité qui travaille",
          "[fast][engine][apres_depart][effet_rg]") {
    // Génération 1952 : taux plein automatique à 65 ans et 9 mois, le 15/3/2018. Effet le 1/4/2018,
    // quoi que la personne fasse depuis son départ.
    const auto suite = GENERATE(std::vector<std::pair<Date, EpisodeState>>{},
                                // Un emploi, toujours en cours.
                                std::vector<std::pair<Date, EpisodeState>>{{ymd(2015, 8, 20), kPrive}},
                                // De nouveau en retraite, avant l'effet, ou longtemps après.
                                std::vector<std::pair<Date, EpisodeState>>{{ymd(2015, 8, 20), kPrive},
                                                                           {ymd(2016, 3, 9), kRetraite}},
                                std::vector<std::pair<Date, EpisodeState>>{{ymd(2016, 2, 3), kPrive},
                                                                           {ymd(2019, 3, 9), kRetraite}});
    const Population pop = rejouer(aide_soignant(ymd(1952, 6, 15), suite));
    controler(pop);
    CHECK(effet_rg(pop) == ymd(2018, 4, 1));
    CHECK(pop.size<Pensions>() == 4);  // publique, RAFP, régime général, Agirc-Arrco
    CHECK(pop.get<persons::DateDepart>()[kP] == ymd(2015, 8, 1));

    // Année du départ : 212 jours de services, aucun salaire porté au compte, aucun point.
    const auto r = person_records(pop)[0];
    CHECK(std::get<0>(r.droits.back()) == 2015y);
    CHECK(std::get<1>(r.droits.back()) == Cents{0});
    CHECK(std::get<2>(r.droits.back()) == Trimestres{0});
    CHECK(std::get<0>(r.points.back()) == 1989y);
    CHECK(std::get<0>(r.services_fp.back()) == 2015y);
    CHECK(std::get<3>(r.services_fp.back()) == Jours{212});
}

TEST_CASE("après le départ : l'audit suit un retraité qui travaille", "[fast][engine][apres_depart][audit]") {
    const auto suite = GENERATE(std::vector<std::pair<Date, EpisodeState>>{{ymd(2018, 2, 3), kPrive}},
                                std::vector<std::pair<Date, EpisodeState>>{{ymd(2018, 2, 3), kPrive},
                                                                           {ymd(2020, 3, 9), kRetraite}});
    const auto simuler_2020 = [&](Date naissance, std::optional<Date> effet) {
        // Le second retour en retraite, en 2020, n'est connu qu'au cours de l'année.
        Population pop = rejouer(aide_soignant(naissance, {suite.front()}));
        pop.get_mut<persons::PlannedEffetRg>()[kP] = effet;
        const EngineParams params = quiet_params();
        const AnnualScheduler registre = make_annual_scheduler(params, reference_legislation());
        REQUIRE(simulate(pop, registre, SimulationOptions{.seed = kSeed, .last_year = 2020y}).has_value());
        if (suite.size() > 1) {
            pop.get_mut<episodes::End>()[EpisodeId{static_cast<std::uint32_t>(pop.size<Episodes>() - 1)}] = suite[1].first;
            add_episode(pop, kP, suite[1].first, std::nullopt, kRetraite, Cents{0});
        }
        return audit(pop);
    };
    // Écourté après coup, l'emploi de 2020 ne donne plus le revenu de la ligne de cumul de l'année.
    std::vector<AuditFinding> revenu;
    if (suite.size() > 1) {
        revenu.push_back({AuditKind::ReductionCumulMismatch, kP, 2020y});
    }
    std::vector<AuditFinding> attendu{{AuditKind::EffetRgMismatch, kP, 2020y}};
    attendu.insert(attendu.end(), revenu.begin(), revenu.end());
    // Génération 1952, 65 ans et 9 mois le 15/3/2018 : l'effet du 1/4/2018 a eu lieu au rejeu.
    CHECK(simuler_2020(ymd(1952, 6, 15), std::nullopt) == revenu);
    // Génération 1953, 66 ans et 2 mois le 15/2/2020, mais effet au 1er mars 2020 oublié : au 1er
    // janvier, rien n'était dû.
    CHECK(simuler_2020(ymd(1953, 12, 15), std::nullopt) == revenu);
    // 62 ans en 2020, 151 trimestres sur 167 : un effet différé, avec décote.
    CHECK(simuler_2020(ymd(1958, 6, 15), ymd(2020, 8, 1)) == attendu);
}

TEST_CASE("après le départ : l'audit signale l'effet oublié d'un retraité qui travaille",
          "[fast][engine][apres_depart][audit]") {
    // Génération 1953 : taux plein automatique à 66 ans et 2 mois, le 15/12/2019. Effet le 1/1/2020, effacé.
    Population pop{2020y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1953, 10, 15));
    add_episode(pop, p, ymd(1978, 10, 1), ymd(1990, 1, 1), kPrive, Cents{2'000'000});
    add_episode(pop, p, ymd(1990, 1, 1), ymd(2015, 8, 1), EpisodeState::EmploymentFpActive, Cents{2'000'000});
    add_episode(pop, p, ymd(2015, 8, 1), ymd(2018, 2, 3), kRetraite, Cents{0});
    add_episode(pop, p, ymd(2018, 2, 3), std::nullopt, kPrive, kSalaire);
    pop = rejouer(std::move(pop));
    REQUIRE(pop.get<persons::PlannedEffetRg>()[p] == ymd(2020, 1, 1));
    pop.get_mut<persons::PlannedEffetRg>()[p] = std::nullopt;
    const EngineParams params = quiet_params();
    const AnnualScheduler registre = make_annual_scheduler(params, reference_legislation());
    REQUIRE(simulate(pop, registre, SimulationOptions{.seed = kSeed, .last_year = 2020y}).has_value());
    CHECK(audit(pop) == std::vector<AuditFinding>{{AuditKind::EffetRgMismatch, p, 2020y}});
}

TEST_CASE("après le départ : ni chômage ni services publics ne donnent de droit",
          "[fast][engine][apres_depart]") {
    // Suites interdites (EpisodeAfterDepart), que seul un appel direct peut présenter : le module
    // et l'audit s'arrêtent au départ, quel que soit l'état qui le suit.
    const EpisodeState apres = GENERATE(EpisodeState::UnemploymentCompensated, EpisodeState::EmploymentFpSedentaire);
    // Dans le même état avant et après le départ, ou resté salarié jusque-là : l'année du départ,
    // seuls les jours d'avant comptent.
    const bool deja = GENERATE(false, true);
    // Salarié parti le 1/7/2019 ; la même personne, en retraite ensuite, sert de référence.
    const auto carriere = [&](EpisodeState suite) {
        Population pop{2020y};
        const PersonId p = add_person(pop, add_household(pop), ymd(1953, 6, 15));
        add_episode(pop, p, ymd(1974, 1, 1), ymd(1976, 1, 1), EpisodeState::EmploymentFpSedentaire, Cents{2'000'000});
        add_episode(pop, p, ymd(1976, 1, 1), ymd(2019, 3, 1), kPrive, Cents{2'000'000});
        const EpisodeState avant = deja ? apres : kPrive;
        add_episode(pop, p, ymd(2019, 3, 1), ymd(2019, 7, 1), avant, is_employment(avant) ? kSalaire : Cents{0});
        add_episode(pop, p, ymd(2019, 7, 1), ymd(2019, 7, 20), kRetraite, Cents{0});
        add_episode(pop, p, ymd(2019, 7, 20), std::nullopt, suite, is_employment(suite) ? kSalaire : Cents{0});
        return rejouer(std::move(pop));
    };
    const Population pop = carriere(apres);
    CHECK(droits_propres(person_records(pop)[0]) == droits_propres(person_records(carriere(kRetraite))[0]));
    CHECK(audit(pop).empty());
    CHECK(validate_droits(pop).empty());
    CHECK(validate(pop) == std::vector<Violation>{{InvariantId::EpisodeAfterDepart, EpisodeId{4}}});

    // Services avant une date : ceux d'avant le départ.
    const auto lignes_de = group_by<droits_fp::Person>(pop.table<DroitsFp>(), pop.size<Persons>());
    const auto episodes_de = group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>());
    const legislation::ServicesPublics services{
        .fp = {pop.get<droits_fp::Year>(), pop.get<droits_fp::Traitement>(), pop.get<droits_fp::JoursSedentaires>(),
               pop.get<droits_fp::JoursActifs>(), pop.get<droits_fp::Trimestres>(),
               pop.get<droits_fp::TraitementTempsPlein>(), pop.get<droits_fp::JoursLiquidables>()},
        .lignes_de = lignes_de,
        .ep = {pop.get<episodes::Start>(), pop.get<episodes::End>(), pop.get<episodes::State>(),
               pop.get<episodes::Wage>(), pop.get<episodes::Quotite>()},
        .episodes_de = episodes_de,
        .versant = pop.get<persons::Versant>(),
        .depart = pop.get<persons::DateDepart>()};
    CHECK(services.jours_avant(kP, ymd(1975, 7, 1)) == Jours{365 + 181});
    // Du 1/3 au 30/6/2019 : 122 jours.
    const Jours total{deja && is_employment(apres) ? 730 + 122 : 730};
    CHECK(services.jours_avant(kP, ymd(2019, 12, 31)) == total);
    CHECK(services.jours_avant(kP, ymd(2020, 7, 1)) == total);
    CHECK(services.effet_public(kP, ymd(2022, 1, 1)) == ymd(2019, 7, 1));
    CHECK(services.effet_public(kP, ymd(2019, 1, 1)) == ymd(2019, 1, 1));
}
