// Retraite progressive, côté moteur (J4 bis, tâche 9) : les deux tirages, la date planifiée par les
// modules de départ, et ce que Transitions en fait. Les pensions sont dans
// tests/legislation/test_progressive_simulation.cpp.

#include "support/engine_support.hpp"
#include "support/essai_naif.hpp"
#include "support/population_equal.hpp"
#include "support/population_gen.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/engine/departure.hpp"
#include "microsim/engine/progressive.hpp"
#include "microsim/engine/transitions.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

/// Paramètres par défaut, sauf le départ.
EngineParams avec(const DepartureParams& departure) {
    EngineParams p;
    p.departure = departure;
    return p;
}

constexpr rng::Seed kSeed{20'209};
constexpr rng::Replication kPremiere{0};
constexpr auto kPrive = EpisodeState::EmploymentPrivate;

constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

using Episode = std::tuple<Date, std::optional<Date>, EpisodeState, Cents, Quotite>;

std::vector<std::vector<Episode>> carrieres(const Population& pop) {
    std::vector<std::vector<Episode>> out(pop.size<Persons>());
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        out[pop.get<episodes::Person>()[e].value()].emplace_back(
            pop.get<episodes::Start>()[e], pop.get<episodes::End>()[e], pop.get<episodes::State>()[e],
            pop.get<episodes::Wage>()[e], pop.get<episodes::Quotite>()[e]);
    }
    return out;
}

/// Une carrière qui a une retraite progressive depuis `d`, sans elle : le même emploi, à temps plein.
std::vector<Episode> sans_retraite_progressive(std::vector<Episode> c, Date d) {
    const auto it = std::ranges::find_if(c, [&](const Episode& e) { return std::get<0>(e) == d; });
    if (it != c.end() && it != c.begin() && std::get<Quotite>(*it) != kTempsPlein) {
        std::get<1>(*(it - 1)) = std::get<1>(*it);
        c.erase(it);
    }
    return c;
}

/// Population des balayages du départ, et des salariés dont le droit s'ouvre au fil de 2026 : à leurs
/// 60 ans, ou à leur 150e trimestre (148 fin 2019, et ceux de l'année planifiée). Un sur trois est
/// passé à la fonction publique en 2016.
Population population_des_essais() {
    Population pop = agents_avant_rejeu(kSeed, 60);
    for (unsigned k = 0; k < 96; ++k) {
        const bool par_l_age = k % 2 == 0;
        const Date naissance = ymd(par_l_age ? 1966 : 1965, 1 + k / 2 % 12, k % 5 == 0 ? 1 : 15);
        const PersonId p = add_person(pop, add_household(pop), naissance, std::nullopt, k % 4 < 2 ? Sex::Male : Sex::Female);
        const bool agent = k % 3 == 0;
        const Date recrutement = ymd(2016, 1 + k % 12, 1);
        add_episode(pop, p, ymd(par_l_age ? 1982 : 1983, 1, 1), agent ? std::optional{recrutement} : std::nullopt, kPrive,
                    Cents{2'000'000});
        if (agent) {
            add_episode(pop, p, recrutement, std::nullopt, EpisodeState::EmploymentFpSedentaire, Cents{2'000'000});
        }
    }
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, reference_legislation(), EngineParams{}, kSeed,
                            kPremiere);
    REQUIRE(r.has_value());
    return std::move(*r);
}

/// Une personne sur cinq quitte le jour `d` son emploi en cours pour un autre, identique.
Population changer_d_emploi(Population pop, Date d) {
    const std::size_t n = pop.size<Episodes>();
    for (std::uint32_t i = 0; i < n; ++i) {
        const EpisodeId e{i};
        const PersonId p = pop.get<episodes::Person>()[e];
        const EpisodeState etat = pop.get<episodes::State>()[e];
        const Cents salaire = pop.get<episodes::Wage>()[e];
        if (p.value() % 5 == 0 && !pop.get<episodes::End>()[e] && is_employment(etat)) {
            pop.get_mut<episodes::End>()[e] = d;
            add_episode(pop, p, d, std::nullopt, etat, salaire);
        }
    }
    return pop;
}

}  // namespace

TEST_CASE("retraite progressive : disposition et quotité, tirées une fois par personne", "[fast][engine]") {
    // N = 20 000 ; écart-type d'une fréquence p : √(p (1 − p) / N), au plus 0,0035. Tolérance de quatre
    // écarts-types ; graine fixée.
    constexpr std::uint32_t kN = 20'000;
    const RetraiteProgressiveParams params{.propension = {0.3, 0.6}, .quotite = {Quotite{40}, Quotite{80}}};
    const RetraiteProgressiveParams moindre{.propension = {0.1, 0.6}, .quotite = {Quotite{50}, Quotite{50}}};
    std::array<std::size_t, 2> disposes{};
    std::array<std::size_t, 101> quotites{};
    std::size_t disposes_bas = 0;  // femmes disposées dont la quotité est sous 60 %
    std::size_t bas = 0;
    for (std::uint32_t i = 0; i < kN; ++i) {
        const PersonId p{i};
        const bool homme = dispose_a_la_retraite_progressive(params, kSeed, kPremiere, p, Sex::Male);
        const bool femme = dispose_a_la_retraite_progressive(params, kSeed, kPremiere, p, Sex::Female);
        const Quotite q = quotite_progressive(params, kSeed, kPremiere, p);
        REQUIRE((q >= Quotite{40} && q <= Quotite{80}));
        disposes[0] += homme ? 1U : 0U;
        disposes[1] += femme ? 1U : 0U;
        ++quotites[static_cast<std::size_t>(q.value())];
        bas += q < Quotite{60} ? 1U : 0U;
        disposes_bas += femme && q < Quotite{60} ? 1U : 0U;
        // Un attribut : le même tirage quels que soient l'autre sexe et la propension.
        if (homme) {
            REQUIRE(femme);
        }
        if (dispose_a_la_retraite_progressive(moindre, kSeed, kPremiere, p, Sex::Male)) {
            REQUIRE(homme);
        }
        REQUIRE(quotite_progressive(moindre, kSeed, kPremiere, p) == Quotite{50});
        REQUIRE_FALSE(dispose_a_la_retraite_progressive({.propension = {1.0, 0.0}, .quotite = params.quotite}, kSeed,
                                                        kPremiere, p, Sex::Female));
    }
    const auto proche = [&](std::size_t n, std::size_t sur, double attendu) {
        const double f = static_cast<double>(n) / static_cast<double>(sur);
        INFO("fréquence " << f << ", attendue " << attendu);
        CHECK(std::abs(f - attendu) < 4.0 * std::sqrt(attendu * (1.0 - attendu) / static_cast<double>(sur)));
    };
    proche(disposes[0], kN, 0.3);
    proche(disposes[1], kN, 0.6);
    for (std::size_t q = 40; q <= 80; ++q) {
        proche(quotites[q], kN, 1.0 / 41.0);
    }
    proche(disposes_bas, bas, 0.6);  // les deux tirages sont indépendants
    // Autre graine, autre réplication : autres personnes.
    std::size_t memes_graine = 0;
    std::size_t memes_replication = 0;
    for (std::uint32_t i = 0; i < kN; ++i) {
        const PersonId p{i};
        const auto d = [&](rng::Seed s, rng::Replication r) {
            return dispose_a_la_retraite_progressive({.propension = {0.5, 0.5}, .quotite = params.quotite}, s, r, p,
                                                     Sex::Male);
        };
        memes_graine += d(kSeed, kPremiere) == d(rng::Seed{1}, kPremiere) ? 1U : 0U;
        memes_replication += d(kSeed, kPremiere) == d(kSeed, rng::Replication{1}) ? 1U : 0U;
    }
    proche(memes_graine, kN, 0.5);
    proche(memes_replication, kN, 0.5);
}

TEST_CASE("retraite progressive : le même emploi continue, à la quotité", "[fast][long][engine][omp]") {
    // Salariés identiques, dont la carrière est exposée à toutes les transitions et à un décès
    // fréquent. Avec et sans retraite progressive planifiée au 1er mai 2027 : mêmes décès, mêmes
    // transitions, mêmes salaires. Le risque change avec l'ancienneté de l'emploi, qui atteint le
    // seuil fin 2028 : elle doit se compter depuis le début de l'emploi, pas du temps partiel.
    constexpr std::size_t kN = 3'000;
    const Date d = ymd(2027, 5, 1);
    const EpisodeState emploi = GENERATE(kPrive, EpisodeState::EmploymentFpActive);
    EngineParams params;
    params.mortality.gompertz_a = {0.0004, 0.0004};
    // On quitte rarement l'emploi public : risques relevés, pour que des emplois finissent le jour même.
    params.labour.age_multiplier.fill(emploi == kPrive ? 2.0 : 20.0);
    params.labour.duration_threshold[career_index(emploi)] = days{2'000};
    params.labour.after_threshold[career_index(emploi)].fill(4.0);
    params.departure.progressive.quotite = {Quotite{40}, Quotite{80}};
    sans_emploi_de_retraite(params);
    REQUIRE(check_params(params).has_value());
    Population avec{2027y};
    for (std::size_t i = 0; i < kN; ++i) {
        const PersonId p = add_person(avec, add_household(avec), ymd(1965, 2, 10));
        add_episode(avec, p, ymd(1990, 1, 1), ymd(2023, 6, 1), EpisodeState::Inactivity, Cents{0});
        add_episode(avec, p, ymd(2023, 6, 1), std::nullopt, emploi, Cents{2'400'033});
        avec.get_mut<persons::PlannedProgressive>()[p] = d;
    }
    Population sans = avec;
    for (auto& x : sans.get_mut<persons::PlannedProgressive>()) {
        x = std::nullopt;
    }
    const Transitions module{params};
    std::array<std::size_t, 5> cas{};  // avant, le jour même, après, décès d'abord, toute l'année
    std::size_t encore = 0;            // en cours au début de 2029, puis finies la même année
    for (Population* pop : {&avec, &sans}) {
        module.run(View<Transitions::access>{*pop}, YearContext{2027y, kSeed});
        for (auto& x : pop->get_mut<persons::PlannedProgressive>()) {
            x = std::nullopt;
        }
        pop->advance_year();
        CHECK(describe(validate(*pop)) == describe({}));
        for (const Year t : {2028y, 2029y}) {
            module.run(View<Transitions::access>{*pop}, YearContext{t, kSeed});
            pop->advance_year();
        }
        CHECK(describe(validate(*pop)) == describe({}));
    }
    const auto a = carrieres(avec);
    const auto s = carrieres(sans);
    for (std::uint32_t i = 0; i < kN; ++i) {
        INFO("personne " << i);
        const PersonId p{i};
        REQUIRE(avec.get<persons::DeathDate>()[p] == sans.get<persons::DeathDate>()[p]);
        REQUIRE(sans_retraite_progressive(a[i], d) == s[i]);
        const auto& [debut, fin, etat, salaire, quotite] = s[i][1];
        const std::optional<Date> deces = sans.get<persons::DeathDate>()[p];
        const bool ouverte = !fin || *fin > d;
        cas[deces && *deces <= d && fin == deces ? 3 : !fin ? 4 : *fin < d ? 0 : *fin == d ? 1 : 2] += 1;
        REQUIRE(a[i].size() == s[i].size() + (ouverte ? 1 : 0));
        if (ouverte) {
            const Quotite q = quotite_progressive(params.departure.progressive, kSeed, kPremiere, p);
            // Doubles parenthèses : Catch2 ne décompose pas un tuple avec Clang et la libstdc++ 14.
            REQUIRE((a[i][1] == Episode{debut, d, emploi, Cents{2'400'033}, kTempsPlein}));
            REQUIRE((a[i][2] == Episode{d, fin, emploi, salaire_a_la_quotite(Cents{2'400'033}, q), q}));
            encore += fin && year_of(*fin) == 2029y && fin != deces ? 1U : 0U;
        }
    }
    INFO("avant " << cas[0] << ", le jour même " << cas[1] << ", après " << cas[2] << ", décès " << cas[3]
                  << ", en cours " << cas[4] << ", finies en 2029 " << encore);
    CHECK(std::ranges::min(cas) > 0);
    CHECK(encore > 0);
}

TEST_CASE("retraite progressive : le départ y met fin, et l'emploi de retraité part du temps complet",
          "[fast][engine][omp]") {
    constexpr std::size_t kN = 400;
    const Date debut = ymd(2027, 3, 1);
    const Date depart = ymd(2028, 9, 1);
    EngineParams params = quiet_params();
    params.cumul_emploi.reprise_annual_rates.fill(3.0);
    params.cumul_emploi.p_temps_partiel = 0.5;
    Population pop{2027y};
    for (std::size_t i = 0; i < kN; ++i) {
        const PersonId p = add_person(pop, add_household(pop), ymd(1965, 2, 10));
        add_episode(pop, p, ymd(1990, 1, 1), std::nullopt, kPrive, Cents{2'400'033});
        pop.get_mut<persons::PlannedProgressive>()[p] = debut;
    }
    const Transitions module{params};
    module.run(View<Transitions::access>{pop}, YearContext{2027y, kSeed});
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        pop.get_mut<persons::PlannedProgressive>()[p] = std::nullopt;
        pop.get_mut<persons::PlannedRetirement>()[p] = depart;
    }
    pop.advance_year();
    module.run(View<Transitions::access>{pop}, YearContext{2028y, kSeed});
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        pop.get_mut<persons::PlannedRetirement>()[p] = std::nullopt;
    }
    pop.advance_year();
    CHECK(describe(validate(pop)) == describe({}));
    std::size_t reprises = 0;
    const auto c = carrieres(pop);
    for (std::uint32_t i = 0; i < kN; ++i) {
        const Quotite q = quotite_progressive(params.departure.progressive, kSeed, kPremiere, PersonId{i});
        REQUIRE(c[i].size() >= 3);
        CHECK((c[i][1] == Episode{debut, depart, kPrive, salaire_a_la_quotite(Cents{2'400'033}, q), q}));
        CHECK(pop.get<persons::DateDepart>()[PersonId{i}] == depart);
        for (std::size_t k = 3; k < c[i].size(); ++k) {
            if (const auto& [d, fin, etat, salaire, quotite] = c[i][k]; etat == kPrive) {
                CHECK(salaire == salaire_a_la_quotite(Cents{2'400'033}, quotite));
                ++reprises;
            }
        }
    }
    CHECK(reprises > kN / 2);
}

TEST_CASE("retraite progressive : la date planifiée égale un balayage complet des 12 mois", "[fast][long][engine][omp]") {
    // Mêmes carrières que les balayages du départ, publiques et privées, avec une propension d'une sur
    // deux ; les années planifiées sont celles où des candidats ont 60 ans et 150 trimestres. Un sur
    // cinq change d'emploi le 1er janvier de l'année planifiée (transition du 31 décembre) : sa retraite
    // progressive ne peut commencer que le mois suivant.
    const Population figee = population_des_essais();
    const legislation::ContexteRg& ctx = reference_legislation();
    DepartureParams dp;
    dp.module = GENERATE(DepartureModule::TauxPlein, DepartureModule::HasardCale);
    dp.progressive = {.propension = {0.4, 0.7}, .quotite = {Quotite{30}, Quotite{90}}};
    // Hasard : peu de départs, pour qu'il reste des actifs au-delà de l'âge légal.
    dp.hasard.risque_taux_plein = 0.02;
    std::size_t planifiees = 0;
    std::size_t publiques = 0;
    std::size_t apres_janvier = 0;
    MoisCivils mois;
    std::size_t quotites_refusees = 0;
    std::size_t devancees = 0;  // un départ prévu la même année
    std::size_t reportees = 0;  // de janvier à février : l'emploi commence le 1er janvier
    for (const Year annee : {2025y, 2026y, 2027y, 2029y}) {
        const Population initial = changer_d_emploi(figee, first_day_of(annee));
        const EssaiNaif naif{initial};
        Population pop = initial;
        make_departure(avec(dp), ctx).run(pop, YearContext{annee - years{1}, kSeed});
        REQUIRE(pop.size<LegislationLog>() == 0);
        for (const PersonId p : initial.table<Persons>().row_ids()) {
            INFO("année " << static_cast<int>(annee) << ", personne " << p.value());
            std::optional<Date> attendue;
            bool des_janvier = false;
            const Quotite q = quotite_progressive(dp.progressive, kSeed, kPremiere, p);
            if (annee >= 2026y && naif.candidat(p, annee, dp.age_examen) && naif.a_temps_plein(p) &&
                dispose_a_la_retraite_progressive(dp.progressive, kSeed, kPremiere, p, initial.get<persons::Sex>()[p])) {
                for (int m = 0; m < 12 && !attendue; ++m) {
                    const Date d = first_of_month_plus(first_day_of(annee), months{m});
                    if (naif.situation_commencee(p, d) && naif.retraite_progressive(ctx, p, annee, m, q)) {
                        attendue = d;
                    } else if (m == 11 && (q < Quotite{40} || q > Quotite{80}) &&
                               naif.retraite_progressive(ctx, p, annee, m, Quotite{60})) {
                        ++quotites_refusees;
                    }
                }
                des_janvier = naif.retraite_progressive(ctx, p, annee, 0, q);
                if (attendue && pop.get<persons::PlannedRetirement>()[p]) {
                    ++devancees;
                    attendue = std::nullopt;
                }
            }
            CHECK(pop.get<persons::PlannedProgressive>()[p] == attendue);
            if (attendue) {
                reportees += des_janvier && *attendue == first_of_month_plus(first_day_of(annee), months{1}) ? 1U : 0U;
                ++planifiees;
                publiques += naif.droit_public(p, annee, *attendue) ? 1U : 0U;
                apres_janvier += *attendue > first_day_of(annee) ? 1U : 0U;
                mois.ajouter(year_month_day{*attendue}.month());
            }
        }
        // Rien d'autre ne change.
        Population sans = initial;
        DepartureParams nulle = dp;
        nulle.progressive.propension = {0.0, 0.0};
        make_departure(avec(nulle), ctx).run(sans, YearContext{annee - years{1}, kSeed});
        for (auto& x : pop.get_mut<persons::PlannedProgressive>()) {
            x = std::nullopt;
        }
        CHECK(first_difference(pop, sans).empty());
    }
    INFO(planifiees << " planifiées, " << publiques << " publiques, " << apres_janvier << " après janvier, "
                    << quotites_refusees << " quotités refusées, " << devancees << " devancées par un départ, " << reportees << " reportées à février");
    CHECK(planifiees > 0);
    CHECK(publiques > 0);
    CHECK(planifiees > publiques);
    CHECK(apres_janvier > 10);
    CHECK(std::popcount(mois.bits()) > 6);
    CHECK(quotites_refusees > 0);
    CHECK(devancees > 0);
    CHECK(reportees > 0);
}

TEST_CASE("retraite progressive : les propriétés P et O du départ tiennent à temps partiel", "[fast][long][engine][omp]") {
    // Les candidats en emploi depuis avant juillet 2019 y sont passés à mi-temps ce jour-là, et leur
    // salaire est assez faible pour qu'il leur fasse perdre des trimestres. Le module garde le même
    // départ qu'un balayage de tous les mois ; l'horloge du hasard y vérifie O.
    Population initial = population_avec_agents(kSeed, 90);
    std::vector<unsigned char> progressif(initial.size<Persons>(), 0);
    for (const EpisodeId e : initial.table<Episodes>().row_ids()) {
        const PersonId p = initial.get<episodes::Person>()[e];
        if (!initial.get<episodes::End>()[e] && is_employment(initial.get<episodes::State>()[e]) &&
            !initial.get<persons::DateDepart>()[p] && initial.get<episodes::Start>()[e] < ymd(2019, 7, 1) &&
            initial.get<persons::BirthDate>()[p] < ymd(1968, 1, 1)) {
            const EpisodeState etat = initial.get<episodes::State>()[e];
            initial.get_mut<episodes::End>()[e] = ymd(2019, 7, 1);
            initial.get_mut<episodes::Wage>()[e] = Cents{1'000'000};
            add_episode(initial, p, ymd(2019, 7, 1), std::nullopt, etat, Cents{500'000}, Quotite{50});
            progressif[p.value()] = 1;
        }
    }
    const EssaiNaif naif{initial};
    const legislation::ContexteRg& ctx = reference_legislation();
    std::size_t departs = 0;
    std::size_t publics = 0;
    std::size_t sans_plein = 0;  // droit ouvert en décembre, sans taux plein
    DepartureParams certain;     // hasard : départ certain au premier mois où le droit est ouvert (O)
    certain.module = DepartureModule::HasardCale;
    certain.hasard.risque_decote.fill(1e9);
    certain.hasard.risque_taux_plein = 1e9;
    certain.hasard.risque_surcote = 1e9;
    for (const Year annee : {2023y, 2026y, 2027y}) {
        Population taux_plein = initial;
        TauxPlein{DepartureParams{}, ctx}.run(View<TauxPlein::access>{taux_plein}, YearContext{annee - years{1}, kSeed});
        Population hasard = initial;
        HasardCale{certain, ctx}.run(View<HasardCale::access>{hasard}, YearContext{annee - years{1}, kSeed});
        for (const PersonId p : initial.table<Persons>().row_ids()) {
            if (progressif[p.value()] == 0 || !naif.candidat(p, annee, certain.age_examen)) {
                continue;
            }
            INFO("année " << static_cast<int>(annee) << ", personne " << p.value());
            if (naif.gouverne(p, annee)) {  // inapte ou invalide : aucun module ne choisit (EAD-092)
                const std::optional<Date> d =
                    naif.depart_gouverne(ctx, p, annee, certain.delai_inaptes, kSeed, rng::Replication{0});
                CHECK(taux_plein.get<persons::PlannedRetirement>()[p] == d);
                CHECK(hasard.get<persons::PlannedRetirement>()[p] == d);
                continue;
            }
            std::optional<Date> au_taux_plein;
            std::optional<Date> ouvert;
            for (int m = 0; m < 12; ++m) {
                const IssueNaive i = naif.essayer(ctx, p, annee, m);
                const Date d = first_of_month_plus(first_day_of(annee), months{m});
                if (i.ouvert && !ouvert) {
                    ouvert = d;
                }
                if (i.ouvert && i.decote == Trimestres{0} && !au_taux_plein) {
                    au_taux_plein = d;
                    publics += i.publique ? 1U : 0U;
                }
                sans_plein += m == 11 && i.ouvert && i.decote > Trimestres{0} ? 1U : 0U;
            }
            departs += au_taux_plein ? 1U : 0U;
            CHECK(taux_plein.get<persons::PlannedRetirement>()[p] == au_taux_plein);
            CHECK(hasard.get<persons::PlannedRetirement>()[p] == ouvert);
        }
    }
    INFO(departs << " départs au taux plein, dont " << publics << " publics ; " << sans_plein << " droits sans taux plein");
    CHECK(departs > publics);
    CHECK(publics > 0);
    CHECK(sans_plein > 0);
}
