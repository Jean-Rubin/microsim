// Départ des inaptes au travail et des ex-invalides (J5, tâche 13 ter ; EAD-092) : hors du choix des modules de
// départ. Ses règles : Planification::planifier_inaptes (src/engine/departure.cpp).

#include "support/engine_support.hpp"

#include "microsim/engine/departure.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/population/population.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/synthetic.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

constexpr rng::Seed kSeed{20201};

constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

const legislation::ContexteRg& loi() {
    static const NativeTestLegislation l;
    return l.context();
}

/// Beaucoup plus d'inaptes et d'invalides qu'en réalité : assez de départs dans une petite population.
EngineParams beaucoup_d_inaptes() {
    EngineParams p;
    p.labour.inaptitude.inaptes.part = {0.3, 0.3};
    p.labour.inaptitude.ex_invalides.part = {0.2, 0.2};
    p.labour.inaptitude.diplome = {1.0, 1.0, 1.0};
    REQUIRE(check_params(p).has_value());
    return p;
}

/// Population générée et rejouée avec `params`, puis simulée jusqu'à la fin de 2030, audit de chaque année compris.
Population jusqu_en_2030(const EngineParams& params, std::uint32_t menages, const legislation::ContexteRg& ctx = loi()) {
    SyntheticParams sp;
    sp.households = menages;
    auto generee = generate_synthetic_population(kSeed, sp, params);
    REQUIRE(generee.has_value());
    auto rejouee = rejouer_droits(std::move(*generee), loi(), params, kSeed, rng::Replication{0});
    REQUIRE(rejouee.has_value());
    Population pop = std::move(*rejouee);
    const auto r = simulate(pop, make_annual_scheduler(params, ctx),
                            SimulationOptions{.seed = kSeed, .last_year = 2030y, .audit = &ctx});
    REQUIRE(r.has_value());
    return pop;
}

/// Qui n'a jamais eu d'emploi public : aucune pension publique n'entre dans son départ.
std::vector<unsigned char> jamais_agents(const Population& pop) {
    std::vector<unsigned char> v(pop.size<Persons>(), 1);
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        const EpisodeState s = pop.get<episodes::State>()[e];
        if (is_employment(s) && s != EpisodeState::EmploymentPrivate) {
            v[pop.get<episodes::Person>()[e].value()] = 0;
        }
    }
    return v;
}

/// Premier 1er du mois où p a 62 ans : âge légal des nés de 1955 à août 1961, âge des inaptes ensuite (L. 351-1-5).
Date a_62_ans(Date naissance) {
    const Date anniversaire = add_years(naissance, years{62});
    const Date mois = first_of_month_plus(anniversaire, months{0});
    return mois == anniversaire ? mois : first_of_month_plus(anniversaire, months{1});
}

/// Situation de p le jour d : dernier épisode commencé au plus tard ce jour-là.
std::optional<EpisodeId> situation(const Population& pop, std::span<const EpisodeId> eps, Date d) {
    std::optional<EpisodeId> s;
    for (const EpisodeId e : eps) {
        if (pop.get<episodes::Start>()[e] <= d) {
            s = e;
        }
    }
    return s;
}

}  // namespace

TEST_CASE("Inaptes : départ au terme du délai tiré, le même sous les trois modules",
          "[fast][long][engine][inaptitude][omp]") {
    EngineParams params = beaucoup_d_inaptes();
    std::vector<Population> pops;
    for (const DepartureModule m : {DepartureModule::TauxPlein, DepartureModule::HasardCale, DepartureModule::ValeurOption}) {
        params.departure.module = m;
        pops.push_back(jusqu_en_2030(params, 1100));
    }
    const Population& pop = pops.front();
    const auto prive = jamais_agents(pop);
    std::size_t inaptes = 0;
    std::size_t au_premier_mois = 0;
    std::size_t autres_differents = 0;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const std::optional<Date> depart = pop.get<persons::DateDepart>()[p];
        const Date naissance = pop.get<persons::BirthDate>()[p];
        for (const Population& autre : pops) {
            const bool meme = autre.get<persons::DateDepart>()[p] == depart;
            if (pop.get<persons::Inaptitude>()[p] != Inaptitude::Inapte) {
                autres_differents += meme ? 0U : 1U;
            } else if (prive[p.value()] != 0) {
                INFO("personne " << p.value());
                CHECK(meme);
            }
        }
        if (pop.get<persons::Inaptitude>()[p] == Inaptitude::Inapte && prive[p.value()] != 0 && depart &&
            naissance >= ymd(1955, 1, 1)) {
            ++inaptes;
            au_premier_mois += *depart == a_62_ans(naissance) ? 1U : 0U;
            INFO("personne " << p.value() << ", née le " << naissance << ", départ " << *depart);
            CHECK(*depart >= a_62_ans(naissance));
            CHECK(*depart <= first_of_month_plus(a_62_ans(naissance), months{61}));
        }
    }
    INFO(inaptes << " inaptes partis, dont " << au_premier_mois << " au premier mois");
    REQUIRE(inaptes > 80);
    // 68,9 % attendus, un peu plus tant que les derniers de chaque génération n'ont pas fini d'attendre ; quatre
    // écarts types de part et d'autre (0,05 pour 80 tirages).
    const double part = static_cast<double>(au_premier_mois) / static_cast<double>(inaptes);
    CHECK(part > 0.48);
    CHECK(part < 0.92);
    CHECK(autres_differents > 100);
}

TEST_CASE("Inaptes : délais imposés", "[fast][long][engine][inaptitude][omp]") {
    struct Cas {
        std::array<double, 5> parts;
        int au_moins;
        int au_plus;  // un mois de plus : situation commencée le jour même
    };
    for (const Cas& c : {Cas{{1.0, 0.0, 0.0, 0.0, 0.0}, 0, 1}, Cas{{0.0, 1.0, 0.0, 0.0, 0.0}, 12, 24},
                         Cas{{0.0, 0.0, 0.0, 0.0, 0.0}, 60, 61}}) {
        EngineParams params = beaucoup_d_inaptes();
        params.departure.delai_inaptes = c.parts;
        const Population pop = jusqu_en_2030(params, 300);
        const auto prive = jamais_agents(pop);
        std::size_t n = 0;
        for (const PersonId p : pop.table<Persons>().row_ids()) {
            const Date naissance = pop.get<persons::BirthDate>()[p];
            const std::optional<Date> depart = pop.get<persons::DateDepart>()[p];
            if (pop.get<persons::Inaptitude>()[p] != Inaptitude::Inapte || prive[p.value()] == 0 || !depart ||
                naissance < ymd(1955, 1, 1)) {
                continue;
            }
            ++n;
            INFO("personne " << p.value() << ", née le " << naissance << ", départ " << *depart);
            CHECK(*depart >= first_of_month_plus(a_62_ans(naissance), months{c.au_moins}));
            CHECK(*depart <= first_of_month_plus(a_62_ans(naissance), months{c.au_plus}));
        }
        CHECK(n > 10);
    }
}

TEST_CASE("Ex-invalides : départ d'office sans emploi, ASPA avant 65 ans", "[fast][long][engine][inaptitude][omp]") {
    // HasardCale : sous TauxPlein, un invalide qui travaille part lui aussi au premier mois, au taux plein.
    EngineParams params = beaucoup_d_inaptes();
    params.departure.module = DepartureModule::HasardCale;
    const Population pop = jusqu_en_2030(params, 1500);
    const auto prive = jamais_agents(pop);
    const auto eps = group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>());
    const auto sans_emploi = [&](PersonId p, Date d) {
        const std::optional<EpisodeId> s = situation(pop, eps[p], d);
        return s && !is_employment(pop.get<episodes::State>()[*s]);
    };
    std::size_t d_office = 0;
    std::size_t apres_un_emploi = 0;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const Date naissance = pop.get<persons::BirthDate>()[p];
        if (pop.get<persons::Inaptitude>()[p] != Inaptitude::ExInvalide || prive[p.value()] == 0 ||
            naissance < ymd(1955, 1, 1)) {
            continue;
        }
        const std::optional<Date> depart = pop.get<persons::DateDepart>()[p];
        const Date age = a_62_ans(naissance);
        INFO("personne " << p.value() << ", née le " << naissance);
        if (!depart) {
            // Sans emploi au 1er janvier qui suit ses 62 ans, personne ne reste sans pension cette année-là.
            const Date janvier = first_day_of(year_of(age) + years{1});
            const std::optional<Date> mort = pop.get<persons::DeathDate>()[p];
            if (first_day_of(year_of(janvier) + years{1}) <= ymd(2031, 1, 1) && sans_emploi(p, janvier)) {
                CHECK((mort && *mort <= first_of_month_plus(janvier, months{1})));
            }
            continue;
        }
        const Date janvier = first_day_of(year_of(*depart));
        // Parti le 1er janvier : sa situation est celle de la veille, non la retraite qui commence.
        if (*depart < ymd(2018, 1, 1) || !sans_emploi(p, std::min(janvier, *depart - days{1}))) {
            continue;  // en emploi : le module a choisi
        }
        if (*depart <= first_of_month_plus(age, months{1})) {
            CHECK(*depart >= age);
            ++d_office;
        } else {
            // Il travaillait au 1er janvier d'avant, ou son emploi a fini ce 1er janvier.
            CHECK(!sans_emploi(p, first_day_of(year_of(*depart) - years{1})));
            CHECK(*depart <= first_of_month_plus(janvier, months{1}));
            ++apres_un_emploi;
        }
    }
    INFO(d_office << " départs d'office, " << apres_un_emploi << " après un emploi");
    CHECK(d_office > 50);
    CHECK(apres_un_emploi > 0);

    std::size_t avant_65_ans = 0;
    for (const AllocationId a : pop.table<Allocations>().row_ids()) {
        const PersonId p = pop.get<allocations::Person>()[a];
        if (pop.get<allocations::Start>()[a] < add_years(pop.get<persons::BirthDate>()[p], years{65}) &&
            !pop.get<persons::DepartAnticipe>()[p]) {
            INFO("personne " << p.value());
            CHECK(pop.get<persons::Inaptitude>()[p] != Inaptitude::Aucune);
            ++avant_65_ans;
        }
    }
    CHECK(avant_65_ans > 5);
}

TEST_CASE("Inaptes : un relèvement de l'âge légal ne les déplace pas", "[fast][long][engine][inaptitude][omp]") {
    legislation::ReformeRg aod;
    aod.decalage_age_ouverture_droits = months{12};
    aod.decalage_aod_nes_a_partir_du = ymd(1962, 1, 1);
    aod.decalage_aod_effet_a_partir_du = ymd(2024, 1, 1);
    const NativeTestLegislation reforme{aod};
    // Un seul module suffit : le départ des inaptes est le même sous les trois (premier test).
    EngineParams params = beaucoup_d_inaptes();
    params.departure.module = DepartureModule::HasardCale;
    const Population a = jusqu_en_2030(params, 1000);
    const Population b = jusqu_en_2030(params, 1000, reforme.context());
    const auto prive = jamais_agents(a);
    std::size_t inaptes = 0;
    std::size_t deplaces = 0;
    for (const PersonId p : a.table<Persons>().row_ids()) {
        const auto da = a.get<persons::DateDepart>()[p];
        const bool meme = da == b.get<persons::DateDepart>()[p];
        if (a.get<persons::Inaptitude>()[p] == Inaptitude::Inapte && prive[p.value()] != 0) {
            INFO("personne " << p.value());
            CHECK(meme);
            inaptes += da && *da >= ymd(2024, 1, 1) ? 1U : 0U;
        } else if (a.get<persons::Inaptitude>()[p] == Inaptitude::Aucune) {
            deplaces += meme ? 0U : 1U;
        }
    }
    // Effectifs attendus : une trentaine de chaque. Le test ne vaut que si la réforme déplace les autres.
    CHECK(inaptes > 20);
    CHECK(deplaces > 15);
}
