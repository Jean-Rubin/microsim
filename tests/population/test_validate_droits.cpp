// Invariants de cohérence entre épisodes et droits (validate_droits).
//
// Ils sont testés ici, sur des carrières construites à la main, et non par le
// harnais des mutateurs : la greffe et le générateur RapidCheck produisent des
// droits et des pensions sans lien avec les épisodes.

#include "support/population_gen.hpp"

#include "microsim/population/validate.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <chrono>
#include <cstddef>
#include <optional>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

/// validate_droits, et la table annoncée par entity_of pour chaque violation : celle de la ligne signalée.
std::vector<Violation> violations_des_droits(const Population& pop) {
    std::vector<Violation> out = validate_droits(pop);
    for (const Violation& x : out) {
        INFO(invariant_name(x.invariant));
        CHECK(static_cast<std::size_t>(entity_of(x.invariant)) == x.entity.index());
    }
    return out;
}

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
/// Avec `agent`, la retraitée passe à la fonction publique le 1/1/2013 : cinq années de
/// services, ni droits au régime général ni points ensuite.
struct Fixture {
    Population pop{Year{2020}};
    PersonId retiree, worker;
    EpisodeId retirement;
    PensionId pension, pension_aa;
    std::vector<DroitsRgId> worker_rows;
    std::vector<DroitsAgircArrcoId> points_rows;

    explicit Fixture(bool with_pension = true, Date pension_start = ymd(2017, 3, 1),
                     bool with_points = true, bool agent = false) {
        retiree = add_person(pop, add_household(pop), ymd(1955, 3, 1));
        const Date fin = agent ? ymd(2013, 1, 1) : ymd(2017, 3, 1);
        add_episode(pop, retiree, ymd(1975, 1, 1), fin, EpisodeState::EmploymentPrivate, Cents{3'000'000});
        if (agent) {
            add_episode(pop, retiree, fin, ymd(2017, 3, 1), EpisodeState::EmploymentFpSedentaire, Cents{3'000'000});
        }
        retirement = add_episode(pop, retiree, ymd(2017, 3, 1), std::nullopt, EpisodeState::Retirement, Cents{0});
        for (int y = 1975; y <= 2017; ++y) {
            if (agent && y >= 2013) {
                add_droits_rg(pop, retiree, Year{y}, Cents{0}, Trimestres{0});
                // 1 000 points de RAFP en cinq ans : ceux de add_pension_publique.
                add_droits_fp(pop, retiree, Year{y}, Cents{2'250'000}, Jours{y == 2017 ? 59 : 365}, Jours{0},
                              Trimestres{4}, VersantFp::Etat, CentiPoints{20'000});
                continue;
            }
            add_droits_rg(pop, retiree, Year{y}, Cents{3'000'000}, Trimestres{4});
            add_droits_agirc_arrco(pop, retiree, Year{y}, CentiPoints{10'000});
        }
        if (with_pension) {
            pension = add_pension(pop, retiree, pension_start, Cents{150'000});
            pension_aa = add_pension_agirc_arrco(pop, retiree, pension_start, CentiPoints{(agent ? 38 : 43) * 10'000},
                                                Cents{50'000});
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
    CHECK(violations_des_droits(f.pop).empty());
}

TEST_CASE("validate_droits : un emploi de retraité ne demande ni droits ni pension, mais une ligne de cumul", "[fast][population]") {
    // Départ le 1/3/2017, emploi du 10/3/2017 au 12/6/2018, puis de nouveau la retraite.
    const bool with_pension = GENERATE(true, false);
    Fixture f{with_pension};
    f.worker_droits(1998, 2019);
    f.pop.get_mut<episodes::End>()[f.retirement] = ymd(2017, 3, 10);
    add_episode(f.pop, f.retiree, ymd(2017, 3, 10), ymd(2018, 6, 12), EpisodeState::EmploymentPrivate, Cents{1'000'000},
                Quotite{50});
    add_episode(f.pop, f.retiree, ymd(2018, 6, 12), std::nullopt, EpisodeState::Retirement, Cents{0});
    // Une ligne par année touchée, à condition qu'une pension de base soit prise.
    if (with_pension) {
        const std::vector<Violation> manque{{InvariantId::ReductionCumulMissing, f.retiree}};
        CHECK(violations_des_droits(f.pop) == manque);
        add_reduction_cumul(f.pop, f.retiree, 2017y, Cents{800'000}, Cents{0});
        CHECK(violations_des_droits(f.pop) == manque);
        add_reduction_cumul(f.pop, f.retiree, 2018y, Cents{450'000}, Cents{0});
    }
    CHECK(validate(f.pop).empty());
    // Sans pension : une seule violation, celle du départ.
    CHECK(violations_des_droits(f.pop) == (with_pension ? std::vector<Violation>{}
                                                  : std::vector<Violation>{{InvariantId::RetirementWithoutPension, f.retirement}}));
    if (with_pension) {
        // Rien après la fin de l'emploi, ni avant.
        Population de_trop = f.pop;
        const ReductionCumulId apres = add_reduction_cumul(de_trop, f.retiree, 2019y, Cents{0}, Cents{0});
        const ReductionCumulId d_un_actif = add_reduction_cumul(de_trop, f.worker, 2018y, Cents{0}, Cents{0});
        CHECK(violations_des_droits(de_trop) == std::vector<Violation>{{InvariantId::ReductionCumulOutsideHistory, apres},
                                                                 {InvariantId::ReductionCumulOutsideHistory, d_un_actif}});
        // Des droits de 2018, ou des points, n'auraient pas de source ; ni un salaire porté au
        // compte de 2017 s'il n'était que celui de l'emploi de retraité.
        const DroitsRgId extra = add_droits_rg(f.pop, f.retiree, 2018y, Cents{1'000'000}, Trimestres{4});
        const DroitsAgircArrcoId points = add_droits_agirc_arrco(f.pop, f.retiree, 2018y, CentiPoints{0});
        CHECK(violations_des_droits(f.pop) == std::vector<Violation>{{InvariantId::DroitsRgOutsideHistory, extra},
                                                               {InvariantId::DroitsRgWithoutPrivateActivity, extra},
                                                               {InvariantId::DroitsAgircArrcoOutsideHistory, points}});
    }
}

TEST_CASE("validate_droits : année manquante ou hors de l'historique", "[fast][population]") {
    SECTION("année du milieu manquante") {
        Fixture f;
        f.worker_droits(1998, 2019, 2007);
        CHECK(violations_des_droits(f.pop) == std::vector<Violation>{{InvariantId::DroitsRgMissingYear, f.worker}});
    }
    SECTION("dernière année passée manquante") {
        Fixture f;
        f.worker_droits(1998, 2018);
        CHECK(violations_des_droits(f.pop) == std::vector<Violation>{{InvariantId::DroitsRgMissingYear, f.worker}});
    }
    SECTION("ligne de l'année en cours, non simulée") {
        Fixture f;
        f.worker_droits(1998, 2020);
        CHECK(violations_des_droits(f.pop) ==
              std::vector<Violation>{{InvariantId::DroitsRgOutsideHistory, f.worker_rows.back()}});
    }
    SECTION("ligne avant le premier épisode") {
        Fixture f;
        f.worker_droits(1997, 2019);
        CHECK(violations_des_droits(f.pop) ==
              std::vector<Violation>{{InvariantId::DroitsRgOutsideHistory, f.worker_rows.front()}});
    }
    SECTION("ligne après le départ en retraite") {
        Fixture f;
        f.worker_droits(1998, 2019);
        const DroitsRgId extra = add_droits_rg(f.pop, f.retiree, Year{2018}, Cents{0}, Trimestres{0});
        CHECK(violations_des_droits(f.pop) == std::vector<Violation>{{InvariantId::DroitsRgOutsideHistory, extra}});
    }
}

TEST_CASE("validate_droits : au régime général, l'emploi privé et le chômage indemnisé seulement",
          "[fast][population]") {
    Fixture f{true, ymd(2017, 3, 1), true, true};
    f.worker_droits(1998, 2019);
    add_pension_publique(f.pop, f.retiree, Regime::Sre, f.retiree, ymd(2017, 3, 1), Cents{120'000});
    REQUIRE(violations_des_droits(f.pop).empty());
    SECTION("trimestre d'une année d'inactivité") {
        f.pop.get_mut<droits_rg::TrimestresAssimiles>()[f.worker_rows.at(5)] = Trimestres{1};
        CHECK(violations_des_droits(f.pop) ==
              std::vector<Violation>{{InvariantId::DroitsRgWithoutPrivateActivity, f.worker_rows.at(5)}});
    }
    SECTION("salaire d'une année de services publics") {
        const DroitsRgId r{40};  // la retraitée, en 2015
        REQUIRE(f.pop.get<droits_rg::Year>()[r] == Year{2015});
        f.pop.get_mut<droits_rg::SalairePorteAuCompte>()[r] = Cents{100};
        CHECK(violations_des_droits(f.pop) == std::vector<Violation>{{InvariantId::DroitsRgWithoutPrivateActivity, r}});
    }
}

TEST_CASE("validate : parents au foyer, quatre trimestres au plus et aucun avant 1972", "[fast][population]") {
    const auto violations = [](int annee, Trimestres cotises, Trimestres avpf) {
        Population pop{Year{2020}};
        const PersonId p = add_person(pop, add_household(pop), ymd(1945, 3, 1));
        add_droits_rg(pop, p, Year{annee}, Cents{100'000}, cotises, Trimestres{0}, avpf);
        return std::ranges::count(validate(pop), InvariantId::TrimestresOutOfRange, &Violation::invariant);
    };
    CHECK(violations(1971, Trimestres{0}, Trimestres{1}) == 1);
    CHECK(violations(1972, Trimestres{0}, Trimestres{1}) == 0);
    CHECK(violations(1980, Trimestres{1}, Trimestres{3}) == 0);
    CHECK(violations(1980, Trimestres{1}, Trimestres{4}) == 1);
}

TEST_CASE("validate_droits : années qui donnent des points Agirc-Arrco", "[fast][population]") {
    SECTION("année manquante") {
        Fixture f{true, ymd(2017, 3, 1), false};
        f.worker_droits(1998, 2019);
        f.worker_points(2015, 2018);
        CHECK(violations_des_droits(f.pop) == std::vector<Violation>{{InvariantId::DroitsAgircArrcoMissingYear, f.worker}});
    }
    SECTION("ligne d'une année d'inactivité") {
        Fixture f{true, ymd(2017, 3, 1), false};
        f.worker_droits(1998, 2019);
        f.worker_points(2014, 2019);
        CHECK(violations_des_droits(f.pop) ==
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
        add_droits_fp(pop, p, Year{2014}, Cents{1'500'000}, Jours{0}, Jours{365});
        add_droits_agirc_arrco(pop, p, Year{2011}, CentiPoints{7'000});
        CHECK(violations_des_droits(pop) == std::vector<Violation>{{InvariantId::DroitsAgircArrcoMissingYear, p}});
        add_droits_agirc_arrco(pop, p, Year{2013}, CentiPoints{7'000});
        CHECK(violations_des_droits(pop).empty());
        const DroitsAgircArrcoId extra = add_droits_agirc_arrco(pop, p, Year{2015}, CentiPoints{0});
        CHECK(violations_des_droits(pop) == std::vector<Violation>{{InvariantId::DroitsAgircArrcoOutsideHistory, extra}});
    }
}

TEST_CASE("validate_droits : années de services publics", "[fast][population][fonction_publique]") {
    // Emploi privé jusqu'au 31 mars 2012, public sédentaire jusqu'à fin 2014, public actif
    // jusqu'au 1er janvier 2017, puis privé : services de 2012 à 2016.
    Population pop{Year{2020}};
    const PersonId p = add_person(pop, add_household(pop), ymd(1980, 6, 10));
    add_episode(pop, p, ymd(2011, 1, 1), ymd(2012, 4, 1), EpisodeState::EmploymentPrivate, Cents{2'000'000});
    add_episode(pop, p, ymd(2012, 4, 1), ymd(2015, 1, 1), EpisodeState::EmploymentFpSedentaire, Cents{2'000'000});
    add_episode(pop, p, ymd(2015, 1, 1), ymd(2017, 1, 1), EpisodeState::EmploymentFpActive, Cents{2'000'000});
    add_episode(pop, p, ymd(2017, 1, 1), std::nullopt, EpisodeState::EmploymentPrivate, Cents{2'000'000});
    for (int y = 2011; y <= 2019; ++y) {
        add_droits_rg(pop, p, Year{y}, Cents{0}, Trimestres{0});
        if (y <= 2012 || y >= 2017) {
            add_droits_agirc_arrco(pop, p, Year{y}, CentiPoints{7'000});
        }
    }
    const auto services = [&](int from, int to) {
        DroitsFpId derniere{};
        for (int y = from; y <= to; ++y) {
            derniere = add_droits_fp(pop, p, Year{y}, Cents{1'500'000}, Jours{y == 2012 ? 275 : 365}, Jours{0});
        }
        return derniere;
    };
    SECTION("conforme") {
        services(2012, 2016);
        CHECK(validate(pop).empty());
        CHECK(violations_des_droits(pop).empty());
    }
    SECTION("aucune ligne") {
        CHECK(violations_des_droits(pop) == std::vector<Violation>{{InvariantId::DroitsFpMissingYear, p}});
    }
    SECTION("première année, incomplète, manquante") {
        services(2013, 2016);
        CHECK(violations_des_droits(pop) == std::vector<Violation>{{InvariantId::DroitsFpMissingYear, p}});
    }
    SECTION("dernière année, en catégorie active, manquante") {
        services(2012, 2015);
        CHECK(violations_des_droits(pop) == std::vector<Violation>{{InvariantId::DroitsFpMissingYear, p}});
    }
    SECTION("ligne d'une année d'emploi privé") {
        const DroitsFpId extra = services(2012, 2017);
        CHECK(violations_des_droits(pop) == std::vector<Violation>{{InvariantId::DroitsFpOutsideHistory, extra}});
    }
}

TEST_CASE("validate : aucun point de la RAFP avant 2005", "[fast][population]") {
    Population pop{2020y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1970, 5, 1));
    add_episode(pop, p, ymd(1995, 1, 1), std::nullopt, EpisodeState::EmploymentFpSedentaire, Cents{2'000'000});
    pop.get_mut<persons::Versant>()[p] = VersantFp::Etat;
    const DroitsFpId d2004 = add_droits_fp(pop, p, 2004y, Cents{1'500'000}, Jours{366}, Jours{0});
    const DroitsFpId d2005 = add_droits_fp(pop, p, 2005y, Cents{1'500'000}, Jours{365}, Jours{0}, Trimestres{4},
                                           VersantFp::Etat, CentiPoints{20'000});
    CHECK(validate(pop).empty());
    pop.get_mut<droits_fp::PointsRafp>()[d2004] = CentiPoints{1};
    CHECK(validate(pop) == std::vector<Violation>{{InvariantId::DroitsFpInconsistent, d2004}});
    pop.get_mut<droits_fp::PointsRafp>()[d2004] = CentiPoints{0};
    pop.get_mut<droits_fp::PointsRafp>()[d2005] = CentiPoints{-1};
    CHECK(validate(pop) == std::vector<Violation>{{InvariantId::DroitsFpInconsistent, d2005}});
}

TEST_CASE("validate_droits : au moins une pension de base au départ, aucune avant", "[fast][population]") {
    const Date depart = ymd(2017, 3, 1);
    SECTION("pas de pension") {
        Fixture f{false};
        f.worker_droits(1998, 2019);
        CHECK(violations_des_droits(f.pop) ==
              std::vector<Violation>{{InvariantId::RetirementWithoutPension, f.retirement}});
    }
    SECTION("pension du régime général après le départ, sans autre pension") {
        Fixture f{true, ymd(2017, 4, 1)};
        f.worker_droits(1998, 2019);
        CHECK(violations_des_droits(f.pop) ==
              std::vector<Violation>{{InvariantId::RetirementWithoutPension, f.retirement}});
    }
    SECTION("pensions avant le départ") {
        Fixture f{true, ymd(2017, 2, 1)};
        f.worker_droits(1998, 2019);
        CHECK(violations_des_droits(f.pop) ==
              std::vector<Violation>{{InvariantId::RetirementWithoutPension, f.retirement},
                                     {InvariantId::PensionWithoutRetirement, f.pension},
                                     {InvariantId::PensionWithoutRetirement, f.pension_aa}});
    }
    SECTION("pension publique au départ, régime général plus tard ou pas encore") {
        const bool rg = GENERATE(true, false);
        Fixture f{rg, ymd(2019, 6, 1), true, true};
        f.worker_droits(1998, 2019);
        add_pension_publique(f.pop, f.retiree, Regime::Sre, f.retiree, depart, Cents{120'000});
        CHECK(validate(f.pop).empty());
        CHECK(violations_des_droits(f.pop).empty());
    }
    SECTION("au départ, ni une réversion publique ni la RAFP ne suffisent") {
        Fixture f{true, ymd(2019, 6, 1), true, true};
        f.worker_droits(1998, 2019);
        add_pension_publique(f.pop, f.retiree, Regime::Rafp, f.retiree, depart, Cents{10'000});
        const PensionId rev = add_pension_publique(f.pop, f.retiree, Regime::Sre, f.worker, depart, Cents{120'000});
        CHECK(violations_des_droits(f.pop) == std::vector<Violation>{{InvariantId::RetirementWithoutPension, f.retirement},
                                                               {InvariantId::ReversionWithoutDroit, rev}});
    }
    SECTION("points de la RAFP : ceux des services, ni plus ni moins") {
        Fixture f{true, ymd(2019, 6, 1), true, true};
        f.worker_droits(1998, 2019);
        add_pension_publique(f.pop, f.retiree, Regime::Sre, f.retiree, depart, Cents{120'000});
        const PensionId rafp =
            add_pension_publique(f.pop, f.retiree, Regime::Rafp, f.retiree, ymd(2018, 1, 1), Cents{10'000});
        CHECK(validate(f.pop).empty());
        CHECK(violations_des_droits(f.pop).empty());
        f.pop.get_mut<droits_fp::PointsRafp>()[DroitsFpId{0}] += CentiPoints{1};
        CHECK(violations_des_droits(f.pop) == std::vector<Violation>{{InvariantId::PensionRafpMismatch, rafp}});
        // Elle peut suivre le départ, jamais le précéder.
        f.pop.get_mut<droits_fp::PointsRafp>()[DroitsFpId{0}] -= CentiPoints{1};
        f.pop.get_mut<pensions::Start>()[rafp] = ymd(2017, 2, 1);
        CHECK(violations_des_droits(f.pop) == std::vector<Violation>{{InvariantId::PensionWithoutRetirement, rafp}});
    }
    SECTION("pension publique avant le départ") {
        Fixture f{true, ymd(2017, 3, 1), true, true};
        f.worker_droits(1998, 2019);
        const PensionId sre =
            add_pension_publique(f.pop, f.retiree, Regime::Sre, f.retiree, ymd(2017, 2, 1), Cents{120'000});
        CHECK(violations_des_droits(f.pop) == std::vector<Violation>{{InvariantId::PensionWithoutRetirement, sre}});
    }
    SECTION("pension publique après le départ, ou de l'autre versant") {
        Fixture f{true, ymd(2017, 3, 1), true, true};
        f.worker_droits(1998, 2019);
        const bool versant = GENERATE(true, false);
        const PensionId r = add_pension_publique(f.pop, f.retiree, versant ? Regime::Cnracl : Regime::Sre, f.retiree,
                                                 versant ? depart : ymd(2017, 4, 1), Cents{120'000});
        CHECK(violations_des_droits(f.pop) == std::vector<Violation>{{InvariantId::PensionPubliqueMismatch, r}});
    }
    SECTION("pension publique sans services") {
        Fixture f;
        f.worker_droits(1998, 2019);
        const PensionId r = add_pension_publique(f.pop, f.retiree, Regime::Sre, f.retiree, depart, Cents{120'000});
        CHECK(violations_des_droits(f.pop) == std::vector<Violation>{{InvariantId::PensionPubliqueMismatch, r}});
    }
    SECTION("pension sans épisode de retraite") {
        Fixture f;
        f.worker_droits(1998, 2019);
        const PensionId extra = add_pension(f.pop, f.worker, ymd(2019, 1, 1), Cents{0});
        // Le salarié a des points : sa pension du régime général en appelle une autre.
        CHECK(violations_des_droits(f.pop) == std::vector<Violation>{{InvariantId::PensionWithoutRetirement, extra},
                                                               {InvariantId::PensionAgircArrcoMissing, extra}});
    }
}

TEST_CASE("validate_droits : une pension Agirc-Arrco par pension RG d'une personne qui a des points",
          "[fast][population]") {
    Fixture f;
    f.worker_droits(1998, 2019);
    SECTION("à une autre date") {
        f.pop.get_mut<pensions::Start>()[f.pension_aa] = ymd(2017, 4, 1);
        CHECK(violations_des_droits(f.pop) ==
              std::vector<Violation>{{InvariantId::PensionAgircArrcoMissing, f.pension},
                                     {InvariantId::PensionAgircArrcoWithoutDroits, f.pension_aa}});
    }
    SECTION("un centième de point de plus que les droits") {
        f.pop.get_mut<pensions::Points>()[f.pension_aa] += CentiPoints{1};
        CHECK(violations_des_droits(f.pop) ==
              std::vector<Violation>{{InvariantId::PensionAgircArrcoWithoutDroits, f.pension_aa}});
    }
    SECTION("sans pension du régime général") {
        const PensionId extra =
            add_pension_agirc_arrco(f.pop, f.worker, ymd(2019, 1, 1), CentiPoints{5 * 8'000}, Cents{0});
        CHECK(violations_des_droits(f.pop) ==
              std::vector<Violation>{{InvariantId::PensionWithoutRetirement, extra},
                                     {InvariantId::PensionAgircArrcoWithoutDroits, extra}});
    }
}
