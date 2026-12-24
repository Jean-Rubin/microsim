// Invariants de cohérence entre épisodes et droits (validate_droits).
//
// Ils sont testés ici, sur des carrières construites à la main, et non par le
// harnais des mutateurs : la greffe et le générateur RapidCheck produisent des
// droits et des pensions sans lien avec les épisodes.

#include "support/population_gen.hpp"

#include "microsim/population/validate.hpp"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <optional>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

constexpr Date ymd(int y, unsigned m, unsigned d) {
    return sys_days{year{y} / month{m} / std::chrono::day{d}};
}

/// Retraitée : née le 1/3/1955, emploi du 1/1/1975 au 1/3/2017, puis retraite.
/// Droits de 1975 à 2017 (année partielle du départ comprise), 43 années de 100 points ;
/// pensions des deux régimes au 1/3/2017.
/// Salarié : né le 10/6/1980, études du 10/6/1998 au 1/1/2000 (une fin au 1er
/// janvier ne crée pas d'année 2000), puis emploi en cours depuis le 1/6/2015
/// après une inactivité. Droits de 1998 à 2019 ; aucune ligne pour 2020, année
/// non encore simulée. Points Agirc-Arrco : les années de leur emploi privé.
struct Fixture {
    Population pop{Year{2020}};
    PersonId retiree, worker;
    EpisodeId retirement;
    PensionId pension, pension_aa;
    std::vector<DroitsRgId> worker_rows;
    std::vector<DroitsAgircArrcoId> points_rows;

    explicit Fixture(bool with_pension = true, Date pension_start = ymd(2017, 3, 1),
                     bool with_points = true) {
        retiree = add_person(pop, add_household(pop), ymd(1955, 3, 1));
        add_episode(pop, retiree, ymd(1975, 1, 1), ymd(2017, 3, 1), EpisodeState::EmploymentPrivate,
                    Cents{3'000'000});
        retirement = add_episode(pop, retiree, ymd(2017, 3, 1), std::nullopt, EpisodeState::Retirement, Cents{0});
        for (int y = 1975; y <= 2017; ++y) {
            add_droits_rg(pop, retiree, Year{y}, Cents{3'000'000}, Trimestres{4});
            add_droits_agirc_arrco(pop, retiree, Year{y}, CentiPoints{10'000});
        }
        if (with_pension) {
            pension = add_pension(pop, retiree, pension_start, Cents{150'000});
            pension_aa = add_pension_agirc_arrco(pop, retiree, pension_start, CentiPoints{43 * 10'000}, Cents{50'000});
        }

        worker = add_person(pop, add_household(pop), ymd(1980, 6, 10), std::nullopt, Sex::Male);
        add_episode(pop, worker, ymd(1998, 6, 10), ymd(2000, 1, 1), EpisodeState::Studies, Cents{0});
        add_episode(pop, worker, ymd(2000, 1, 1), ymd(2015, 6, 1), EpisodeState::Inactivity, Cents{0});
        add_episode(pop, worker, ymd(2015, 6, 1), std::nullopt, EpisodeState::EmploymentPrivate, Cents{2'500'000});
        if (with_points) {
            worker_points(2015, 2019);
        }
    }

    void worker_points(int from, int to) {
        for (int y = from; y <= to; ++y) {
            points_rows.push_back(add_droits_agirc_arrco(pop, worker, Year{y}, CentiPoints{8'000}));
        }
    }

    void worker_droits(int from, int to, int skip = 0) {
        for (int y = from; y <= to; ++y) {
            if (y != skip) {
                worker_rows.push_back(add_droits_rg(pop, worker, Year{y}, Cents{0}, Trimestres{0}));
            }
        }
    }
};

}  // namespace

TEST_CASE("validate_droits : carrières conformes", "[fast][population]") {
    Fixture f;
    f.worker_droits(1998, 2019);
    CHECK(validate(f.pop).empty());
    CHECK(validate_droits(f.pop).empty());
}

TEST_CASE("validate_droits : année manquante ou hors de l'historique", "[fast][population]") {
    SECTION("année du milieu manquante") {
        Fixture f;
        f.worker_droits(1998, 2019, 2007);
        CHECK(validate_droits(f.pop) == std::vector<Violation>{{InvariantId::DroitsRgMissingYear, f.worker}});
    }
    SECTION("dernière année passée manquante") {
        Fixture f;
        f.worker_droits(1998, 2018);
        CHECK(validate_droits(f.pop) == std::vector<Violation>{{InvariantId::DroitsRgMissingYear, f.worker}});
    }
    SECTION("ligne de l'année en cours, non simulée") {
        Fixture f;
        f.worker_droits(1998, 2020);
        CHECK(validate_droits(f.pop) ==
              std::vector<Violation>{{InvariantId::DroitsRgOutsideHistory, f.worker_rows.back()}});
    }
    SECTION("ligne avant le premier épisode") {
        Fixture f;
        f.worker_droits(1997, 2019);
        CHECK(validate_droits(f.pop) ==
              std::vector<Violation>{{InvariantId::DroitsRgOutsideHistory, f.worker_rows.front()}});
    }
    SECTION("ligne après le départ en retraite") {
        Fixture f;
        f.worker_droits(1998, 2019);
        const DroitsRgId extra = add_droits_rg(f.pop, f.retiree, Year{2018}, Cents{0}, Trimestres{0});
        CHECK(validate_droits(f.pop) == std::vector<Violation>{{InvariantId::DroitsRgOutsideHistory, extra}});
    }
}

TEST_CASE("validate_droits : années qui donnent des points Agirc-Arrco", "[fast][population]") {
    SECTION("année manquante") {
        Fixture f{true, ymd(2017, 3, 1), false};
        f.worker_droits(1998, 2019);
        f.worker_points(2015, 2018);
        CHECK(validate_droits(f.pop) == std::vector<Violation>{{InvariantId::DroitsAgircArrcoMissingYear, f.worker}});
    }
    SECTION("ligne d'une année d'inactivité") {
        Fixture f{true, ymd(2017, 3, 1), false};
        f.worker_droits(1998, 2019);
        f.worker_points(2014, 2019);
        CHECK(validate_droits(f.pop) ==
              std::vector<Violation>{{InvariantId::DroitsAgircArrcoOutsideHistory, f.points_rows.front()}});
    }
    SECTION("emploi public, et chômage selon le dernier emploi") {
        Population pop{Year{2020}};
        const PersonId p = add_person(pop, add_household(pop), ymd(1980, 6, 10));
        const auto episode = [&](int from, int to, EpisodeState s) {
            add_episode(pop, p, ymd(from, 1, 1), to < 2020 ? std::optional<Date>{ymd(to, 1, 1)} : std::nullopt, s,
                        Cents{is_employment(s) ? 2'000'000 : 0});
        };
        episode(2010, 2011, EpisodeState::UnemploymentCompensated);    // aucun emploi avant
        episode(2011, 2012, EpisodeState::EmploymentPrivate);          // points
        episode(2012, 2013, EpisodeState::UnemploymentUncompensated);  // non indemnisé
        episode(2013, 2014, EpisodeState::UnemploymentCompensated);    // points : dernier emploi privé
        episode(2014, 2015, EpisodeState::EmploymentFpActive);         // public
        episode(2015, 2020, EpisodeState::UnemploymentCompensated);    // après le public
        for (int y = 2010; y <= 2019; ++y) {
            add_droits_rg(pop, p, Year{y}, Cents{0}, Trimestres{0});
        }
        add_droits_agirc_arrco(pop, p, Year{2011}, CentiPoints{7'000});
        CHECK(validate_droits(pop) == std::vector<Violation>{{InvariantId::DroitsAgircArrcoMissingYear, p}});
        add_droits_agirc_arrco(pop, p, Year{2013}, CentiPoints{7'000});
        CHECK(validate_droits(pop).empty());
        const DroitsAgircArrcoId extra = add_droits_agirc_arrco(pop, p, Year{2015}, CentiPoints{0});
        CHECK(validate_droits(pop) == std::vector<Violation>{{InvariantId::DroitsAgircArrcoOutsideHistory, extra}});
    }
}

TEST_CASE("validate_droits : une pension RG de droit propre par épisode de retraite", "[fast][population]") {
    SECTION("pas de pension") {
        Fixture f{false};
        f.worker_droits(1998, 2019);
        CHECK(validate_droits(f.pop) ==
              std::vector<Violation>{{InvariantId::RetirementWithoutPension, f.retirement}});
    }
    SECTION("pension à une autre date que le début de la retraite") {
        Fixture f{true, ymd(2017, 4, 1)};
        f.worker_droits(1998, 2019);
        CHECK(validate_droits(f.pop) ==
              std::vector<Violation>{{InvariantId::RetirementWithoutPension, f.retirement},
                                     {InvariantId::PensionWithoutRetirement, f.pension}});
    }
    SECTION("pension sans épisode de retraite") {
        Fixture f;
        f.worker_droits(1998, 2019);
        const PensionId extra = add_pension(f.pop, f.worker, ymd(2019, 1, 1), Cents{0});
        // Le salarié a des points : sa pension du régime général en appelle une autre.
        CHECK(validate_droits(f.pop) == std::vector<Violation>{{InvariantId::PensionWithoutRetirement, extra},
                                                               {InvariantId::PensionAgircArrcoMissing, extra}});
    }
}

TEST_CASE("validate_droits : une pension Agirc-Arrco par pension RG d'une personne qui a des points",
          "[fast][population]") {
    Fixture f;
    f.worker_droits(1998, 2019);
    SECTION("à une autre date") {
        f.pop.get_mut<pensions::Start>()[f.pension_aa] = ymd(2017, 4, 1);
        CHECK(validate_droits(f.pop) ==
              std::vector<Violation>{{InvariantId::PensionAgircArrcoMissing, f.pension},
                                     {InvariantId::PensionAgircArrcoWithoutDroits, f.pension_aa}});
    }
    SECTION("un centième de point de plus que les droits") {
        f.pop.get_mut<pensions::Points>()[f.pension_aa] += CentiPoints{1};
        CHECK(validate_droits(f.pop) ==
              std::vector<Violation>{{InvariantId::PensionAgircArrcoWithoutDroits, f.pension_aa}});
    }
    SECTION("sans pension du régime général") {
        const PensionId extra =
            add_pension_agirc_arrco(f.pop, f.worker, ymd(2019, 1, 1), CentiPoints{5 * 8'000}, Cents{0});
        CHECK(validate_droits(f.pop) == std::vector<Violation>{{InvariantId::PensionAgircArrcoWithoutDroits, extra}});
    }
}
