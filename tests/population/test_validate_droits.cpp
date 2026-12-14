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
/// Droits de 1975 à 2017 (année partielle du départ comprise), pension au 1/3/2017.
/// Salarié : né le 10/6/1980, études du 10/6/1998 au 1/1/2000 (une fin au 1er
/// janvier ne crée pas d'année 2000), puis emploi en cours depuis le 1/6/2015
/// après une inactivité. Droits de 1998 à 2019 ; aucune ligne pour 2020, année
/// non encore simulée.
struct Fixture {
    Population pop{Year{2020}};
    PersonId retiree, worker;
    EpisodeId retirement;
    PensionId pension;
    std::vector<DroitsRgId> worker_rows;

    explicit Fixture(bool with_pension = true, Date pension_start = ymd(2017, 3, 1)) {
        retiree = add_person(pop, add_household(pop), ymd(1955, 3, 1));
        add_episode(pop, retiree, ymd(1975, 1, 1), ymd(2017, 3, 1), EpisodeState::EmploymentPrivate,
                    Cents{3'000'000});
        retirement = add_episode(pop, retiree, ymd(2017, 3, 1), std::nullopt, EpisodeState::Retirement, Cents{0});
        for (int y = 1975; y <= 2017; ++y) {
            add_droits_rg(pop, retiree, Year{y}, Cents{3'000'000}, Trimestres{4});
        }
        if (with_pension) {
            pension = add_pension(pop, retiree, pension_start, Cents{150'000});
        }

        worker = add_person(pop, add_household(pop), ymd(1980, 6, 10), std::nullopt, Sex::Male);
        add_episode(pop, worker, ymd(1998, 6, 10), ymd(2000, 1, 1), EpisodeState::Studies, Cents{0});
        add_episode(pop, worker, ymd(2000, 1, 1), ymd(2015, 6, 1), EpisodeState::Inactivity, Cents{0});
        add_episode(pop, worker, ymd(2015, 6, 1), std::nullopt, EpisodeState::EmploymentPrivate, Cents{2'500'000});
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
        CHECK(validate_droits(f.pop) == std::vector<Violation>{{InvariantId::PensionWithoutRetirement, extra}});
    }
}
