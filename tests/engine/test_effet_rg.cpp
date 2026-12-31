// Date d'effet au régime général distincte du départ (J4, tâche 4) : planification
// (engine/departure.hpp), rejeu, liquidation, arrêt du compte et audit.
//
// C'est la pension publique, au jour du départ, qui dissocie les deux dates. Le montant des
// pensions publiques est vérifié dans tests/legislation/test_pension_publique.cpp.

#include "support/engine_support.hpp"
#include "support/essai_naif.hpp"
#include "support/person_trajectory.hpp"
#include "support/population_gen.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/departure.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;
using legislation::AuditFinding;
using legislation::AuditKind;

constexpr rng::Seed kSeed{20201};
constexpr PersonId kP{0};

constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

Population rejouer(Population pop) {
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, reference_legislation(), DepartureParams{},
                            rng::Seed{0}, rng::Replication{0});
    REQUIRE(r.has_value());
    return std::move(*r);
}

/// Aide-soignant : emploi privé du 1/10/1978 au 1/1/1990, puis public, 20 000 € par an.
/// Départ le 1/8/2015 avec une pension publique de catégorie active. La durée requise (167 trimestres) n'est
/// jamais atteinte : le taux plein du régime général vient à 67 ans.
Population parti_en_2015(Date naissance = ymd(1958, 6, 15), std::optional<Date> deces = std::nullopt) {
    Population pop{2020y};
    const PersonId p = add_person(pop, add_household(pop), naissance, deces);
    const Date depart = ymd(2015, 8, 1);
    add_episode(pop, p, ymd(1978, 10, 1), ymd(1990, 1, 1), EpisodeState::EmploymentPrivate, Cents{2'000'000});
    add_episode(pop, p, ymd(1990, 1, 1), depart, EpisodeState::EmploymentFpActive, Cents{2'000'000});
    add_episode(pop, p, depart, deces, EpisodeState::Retirement, Cents{0});
    return pop;
}

/// Salarié né le 1/1/1958 (62 ans le 1/1/2020), 9 300 € par an depuis le 1/10/1978 : 165
/// trimestres au 31/12/2019, il en manque 2 (calcul dans test_departure.cpp). Avec
/// `publics`, les années 2011 à 2013 sont des services publics : mêmes trimestres, et une
/// pension publique au départ.
Population proche_du_taux_plein(bool publics) {
    Population pop{2020y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1958, 1, 1), std::nullopt, Sex::Male);
    constexpr Cents salaire{930'000};
    if (publics) {
        add_episode(pop, p, ymd(1978, 10, 1), ymd(2011, 1, 1), EpisodeState::EmploymentPrivate, salaire);
        add_episode(pop, p, ymd(2011, 1, 1), ymd(2014, 1, 1), EpisodeState::EmploymentFpSedentaire, salaire);
        add_episode(pop, p, ymd(2014, 1, 1), std::nullopt, EpisodeState::EmploymentPrivate, salaire);
    } else {
        add_episode(pop, p, ymd(1978, 10, 1), std::nullopt, EpisodeState::EmploymentPrivate, salaire);
    }
    return rejouer(std::move(pop));
}

/// Départ en 2020, puis effets de 2020 replanifiés.
void partir_en_2020(Population& pop, PersonId p, Date depart) {
    pop.get_mut<persons::PlannedRetirement>()[p] = depart;
    planifier_effets_rg(View<DepartureAccess>{pop}, YearContext{.year = 2019y, .seed = kSeed},
                        reference_legislation());
    REQUIRE(pop.size<LegislationLog>() == 0);
}

void simuler(Population& pop, Year last_year, const EngineParams& params = quiet_params()) {
    const AnnualScheduler scheduler = make_annual_scheduler(params, reference_legislation());
    const auto r = simulate(pop, scheduler,
                            SimulationOptions{.seed = kSeed, .last_year = last_year, .validate = ValidateEachYear::Yes});
    INFO((r ? std::string{"ok"} : describe(r.error().violations)));
    REQUIRE(r.has_value());
}

void controler(const Population& pop) {
    CHECK(describe(validate(pop)) == describe(std::vector<Violation>{}));
    CHECK(describe(validate_droits(pop)) == describe(std::vector<Violation>{}));
    CHECK(legislation::audit_legislation(pop, reference_legislation()).empty());
}

std::optional<Date> effet_planifie(const Population& pop) { return pop.get<persons::PlannedEffetRg>()[kP]; }

/// Pension de droit propre d'un régime ; invalide si elle manque.
PensionId pension(const Population& pop, Regime regime, PersonId p = kP) {
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Regime>()[r] == regime && pop.get<pensions::Person>()[r] == p &&
            pop.get<pensions::Kind>()[r] == PensionKind::DroitPropre) {
            return r;
        }
    }
    return PensionId::invalid();
}

DroitsRgId droits_de(const Population& pop, Year y) {
    for (const DroitsRgId r : pop.table<DroitsRg>().row_ids()) {
        if (pop.get<droits_rg::Person>()[r] == kP && pop.get<droits_rg::Year>()[r] == y) {
            return r;
        }
    }
    return DroitsRgId::invalid();
}

}  // namespace

TEST_CASE("effet RG : parti avant T0, effet à 67 ans, dix ans après", "[fast][engine][effet_rg]") {
    Population pop = rejouer(parti_en_2015());

    // Rejeu : une pension publique, mais ni pension du régime général, ni date planifiée ;
    // les points attendent aussi.
    CHECK(pop.size<Pensions>() == 1);
    CHECK(is_public_base(pop.get<pensions::Regime>()[PensionId{0}]));
    CHECK(pop.get<pensions::Start>()[PensionId{0}] == ymd(2015, 8, 1));
    CHECK_FALSE(effet_planifie(pop).has_value());
    CHECK_FALSE(pop.get<persons::PlannedRetirement>()[kP].has_value());
    controler(pop);

    // Du 1er janvier au 31 juillet 2015 : 212 jours de services, et une ligne vide au régime
    // général.
    CHECK(pop.get<droits_fp::JoursActifs>()[DroitsFpId{static_cast<std::uint32_t>(pop.size<DroitsFp>() - 1)}] ==
          Jours{212});
    const DroitsRgId r2015 = droits_de(pop, 2015y);
    REQUIRE(r2015.is_valid());
    CHECK(pop.get<droits_rg::SalairePorteAuCompte>()[r2015] == Cents{0});
    CHECK(pop.get<droits_rg::TrimestresCotises>()[r2015] == Trimestres{0});
    CHECK_FALSE(droits_de(pop, 2016y).is_valid());

    // Horizon de 2023 : l'effet n'a pas eu lieu, et n'a jamais été planifié.
    simuler(pop, 2023y);
    CHECK_FALSE(pension(pop, Regime::Rg).is_valid());
    CHECK_FALSE(effet_planifie(pop).has_value());
    controler(pop);

    // 67 ans le 15/6/2025 : effet le 1er juillet, aux deux régimes, sans décote.
    simuler(pop, 2024y);
    CHECK(effet_planifie(pop) == ymd(2025, 7, 1));
    CHECK_FALSE(pension(pop, Regime::Rg).is_valid());
    simuler(pop, 2026y);
    const PensionId rg = pension(pop, Regime::Rg);
    const PensionId aa = pension(pop, Regime::AgircArrco);
    REQUIRE(rg.is_valid());
    REQUIRE(aa.is_valid());
    CHECK(pop.get<pensions::Start>()[rg] == ymd(2025, 7, 1));
    CHECK(pop.get<pensions::Start>()[aa] == ymd(2025, 7, 1));
    CHECK(pop.get<pensions::BaseAmount>()[rg] == pop.get<pensions::BaseAmountTauxPlein>()[rg]);
    CHECK(pop.get<pensions::Coefficient>()[aa] == Taux{100'000});
    CHECK_FALSE(effet_planifie(pop).has_value());
    // Effet unique : une pension par régime, dont la RAFP, ouverte à 62 ans et versée en capital.
    CHECK(pop.size<Pensions>() == 4);
    CHECK(pop.get<pensions::Start>()[pension(pop, Regime::Rafp)] == ymd(2020, 7, 1));
    // Revalorisée le 1er janvier qui suit l'effet, pas le départ : une seule fois.
    CHECK(pop.get<pensions::MonthlyAmount>()[rg] > pop.get<pensions::AmountAtStart>()[rg]);
    controler(pop);
}

TEST_CASE("effet RG : parti avant T0, effet avant T0 ou l'année de T0", "[fast][engine][effet_rg]") {
    SECTION("dans le passé : liquidé par le rejeu") {
        // Génération 1952 : 60 ans et 9 mois, donc taux plein automatique à 65 ans et 9 mois, le
        // 15/3/2018.
        const Population pop = rejouer(parti_en_2015(ymd(1952, 6, 15)));
        REQUIRE(pension(pop, Regime::Rg).is_valid());
        CHECK(pop.get<pensions::Start>()[pension(pop, Regime::Rg)] == ymd(2018, 4, 1));
        CHECK(pop.get<pensions::Start>()[pension(pop, Regime::AgircArrco)] == ymd(2018, 4, 1));
        CHECK_FALSE(effet_planifie(pop).has_value());
        controler(pop);
    }
    SECTION("l'année de T0 : planifié par le rejeu, comme les départs de T0") {
        // Génération 1953 : 61 ans et 2 mois, donc taux plein automatique à 66 ans et 2 mois, le
        // 15/2/2020.
        Population pop = rejouer(parti_en_2015(ymd(1953, 12, 15)));
        // La pension publique et la RAFP, toutes deux au départ : à 61 ans et 7 mois, l'âge légal est passé.
        CHECK(pop.size<Pensions>() == 2);
        CHECK(pop.get<pensions::Start>()[pension(pop, Regime::Rafp)] == ymd(2015, 8, 1));
        CHECK(effet_planifie(pop) == ymd(2020, 3, 1));
        controler(pop);
        simuler(pop, 2020y);
        REQUIRE(pension(pop, Regime::Rg).is_valid());
        CHECK(pop.get<pensions::Start>()[pension(pop, Regime::Rg)] == ymd(2020, 3, 1));
        controler(pop);
    }
}

TEST_CASE("effet RG : départ et effet la même année", "[fast][engine][effet_rg]") {
    const Population initial = proche_du_taux_plein(true);
    const auto effet = [&](Date depart) {
        Population pop = initial;
        partir_en_2020(pop, kP, depart);
        CHECK(pop.get<persons::PlannedRetirement>()[kP] == depart);  // le départ n'est pas touché
        return effet_planifie(pop);
    };
    // Rien n'est acquis après le départ. Jusqu'au 1er avril : 91 jours, 2 312 €, un trimestre,
    // il en manque encore un. Prolonger l'emploi au-delà donnerait à tort le taux plein.
    CHECK_FALSE(effet(ymd(2020, 2, 1)).has_value());
    CHECK_FALSE(effet(ymd(2020, 4, 1)).has_value());
    // Jusqu'au 1er mai : 121 jours, 3 074 €, deux trimestres, mais le compte d'un effet de mai
    // ou de juin s'arrête au 31 mars. Taux plein au 1er juillet.
    CHECK(effet(ymd(2020, 5, 1)) == ymd(2020, 7, 1));
    CHECK(effet(ymd(2020, 7, 1)) == ymd(2020, 7, 1));
    // Taux plein acquis depuis juillet : effet au départ, pas avant.
    CHECK(effet(ymd(2020, 9, 1)) == ymd(2020, 9, 1));

    SECTION("compte arrêté à l'effet, dans l'année") {
        Population pop = initial;
        partir_en_2020(pop, kP, ymd(2020, 5, 1));
        simuler(pop, 2020y);
        const PensionId rg = pension(pop, Regime::Rg);
        REQUIRE(rg.is_valid());
        CHECK(pop.get<pensions::Start>()[rg] == ymd(2020, 7, 1));
        CHECK(pop.get<pensions::BaseAmount>()[rg] == pop.get<pensions::BaseAmountTauxPlein>()[rg]);
        // La pension publique, elle, a pris effet au départ, sans décote : le salaire versé
        // jusqu'au 1er mai valide les deux trimestres manquants, quel que soit le trimestre civil.
        CHECK(pop.size<Pensions>() == 4);  // avec l'Agirc-Arrco et la RAFP
        CHECK(pension(pop, Regime::Rafp).is_valid());
        CHECK(is_public_base(pop.get<pensions::Regime>()[PensionId{0}]));
        CHECK(pop.get<pensions::Start>()[PensionId{0}] == ymd(2020, 5, 1));
        CHECK(pop.get<pensions::BaseAmount>()[PensionId{0}] ==
              pop.get<pensions::BaseAmountTauxPlein>()[PensionId{0}]);
        // Le départ ne clôt pas le compte : le trimestre commencé au 1er avril y laisse le
        // salaire d'avril. Du 1er janvier au 30 avril, 121 jours sur 366 : 3 074,59 €.
        CHECK(pop.get<droits_rg::SalairePorteAuCompte>()[droits_de(pop, 2020y)] == Cents{307'459});
        CHECK(pop.get<droits_rg::TrimestresCotises>()[droits_de(pop, 2020y)] == Trimestres{2});
        controler(pop);
    }
    SECTION("sans taux plein par la durée, 67 ans le 1/1/2025") {
        Population pop = initial;
        partir_en_2020(pop, kP, ymd(2020, 2, 1));
        simuler(pop, 2025y);
        // Pension publique avec décote : il manque un trimestre au moins.
        CHECK(pop.get<pensions::BaseAmount>()[PensionId{0}] <
              pop.get<pensions::BaseAmountTauxPlein>()[PensionId{0}]);
        const PensionId rg = pension(pop, Regime::Rg);
        REQUIRE(rg.is_valid());
        CHECK(pop.get<pensions::Start>()[rg] == ymd(2025, 1, 1));
        controler(pop);
    }
    SECTION("sans pension publique : effet au départ, avec sa décote") {
        Population pop = proche_du_taux_plein(false);
        pop.get_mut<persons::PlannedRetirement>()[kP] = ymd(2020, 4, 1);
        planifier_effets_rg(View<DepartureAccess>{pop}, YearContext{.year = 2019y, .seed = kSeed},
                            reference_legislation());
        CHECK(effet_planifie(pop) == ymd(2020, 4, 1));
        simuler(pop, 2020y);
        const PensionId rg = pension(pop, Regime::Rg);
        REQUIRE(rg.is_valid());
        CHECK(pop.get<pensions::BaseAmount>()[rg] < pop.get<pensions::BaseAmountTauxPlein>()[rg]);
        controler(pop);
    }
}

TEST_CASE("effet RG : l'année d'un départ passé vaut au plus un trimestre par trimestre civil écoulé",
          "[fast][engine][effet_rg][historique]") {
    // 60 000 € par an depuis 20 ans : trois mois de salaire suffiraient à valider quatre trimestres. Départs
    // rejoués à 65 ans, aux quatre saisons, sous les règles de chaque période (R. 351-1 ; circulaire CNAV
    // n° 2018-04, § 3.2).
    struct Depart {
        int annee;
        unsigned mois;
        int trimestres;
    };
    const std::vector<Depart> departs{{1985, 2, 0},  {1985, 6, 1},  {1995, 7, 2},  {1995, 12, 3},
                                      {2005, 4, 1},  {2005, 11, 3}, {2015, 9, 2},  {2015, 10, 3}};
    Population avant{2020y};
    for (const Depart& d : departs) {
        const PersonId p = add_person(avant, add_household(avant), ymd(d.annee - 65, d.mois, 1));
        const Date depart = ymd(d.annee, d.mois, 1);
        add_episode(avant, p, ymd(d.annee - 45, 1, 1), depart, EpisodeState::EmploymentPrivate, Cents{6'000'000});
        add_episode(avant, p, depart, std::nullopt, EpisodeState::Retirement, Cents{0});
    }
    const Population pop = rejouer(std::move(avant));
    controler(pop);
    for (std::size_t i = 0; i < departs.size(); ++i) {
        const Depart& d = departs[i];
        CAPTURE(d.annee, d.mois);
        const PersonId p{static_cast<PersonId::rep>(i)};
        CHECK(pop.get<pensions::Start>()[pension(pop, Regime::Rg, p)] == ymd(d.annee, d.mois, 1));
        int l_annee = 0;
        int la_precedente = 0;
        for (const DroitsRgId r : pop.table<DroitsRg>().row_ids()) {
            if (pop.get<droits_rg::Person>()[r] == p) {
                const int t = pop.get<droits_rg::TrimestresCotises>()[r].value();
                const Year y = pop.get<droits_rg::Year>()[r];
                l_annee += y == Year{d.annee} ? t : 0;
                la_precedente += y == Year{d.annee - 1} ? t : 0;
            }
        }
        CHECK(l_annee == d.trimestres);
        CHECK(la_precedente == 4);
    }
}

TEST_CASE("effet RG : décès entre le départ et l'effet, le jour de l'effet, ou le lendemain",
          "[fast][engine][effet_rg]") {
    // Départ le 1/5/2020, effet le 1/7/2020 ; décès certain à 65 ans.
    const auto run = [](Date naissance) {
        Population pop{2020y};
        const PersonId p = add_person(pop, add_household(pop), naissance, std::nullopt, Sex::Male);
        add_episode(pop, p, ymd(1974, 1, 1), ymd(2011, 1, 1), EpisodeState::EmploymentPrivate, Cents{3'000'000});
        add_episode(pop, p, ymd(2011, 1, 1), ymd(2014, 1, 1), EpisodeState::EmploymentFpSedentaire, Cents{3'000'000});
        add_episode(pop, p, ymd(2014, 1, 1), std::nullopt, EpisodeState::EmploymentPrivate, Cents{3'000'000});
        pop = rejouer(std::move(pop));
        pop.get_mut<persons::PlannedRetirement>()[p] = ymd(2020, 5, 1);
        pop.get_mut<persons::PlannedEffetRg>()[p] = ymd(2020, 7, 1);
        EngineParams params = quiet_params();
        params.mortality.omega = years{65};
        simuler(pop, 2021y, params);
        controler(pop);
        return pop;
    };
    SECTION("entre les deux") {
        const Population pop = run(ymd(1955, 6, 10));
        REQUIRE(pop.get<persons::DeathDate>()[kP] == ymd(2020, 6, 10));
        CHECK(pop.size<Pensions>() == 2);  // publique et RAFP
        CHECK_FALSE(pension(pop, Regime::Rg).is_valid());
        // Le compte est clos par le décès, au 31 mars : 91 jours de salaire sur 366.
        CHECK(pop.get<droits_rg::SalairePorteAuCompte>()[droits_de(pop, 2020y)] == Cents{745'902});
    }
    SECTION("le jour de l'effet : pas de pension") {
        const Population pop = run(ymd(1955, 7, 1));
        REQUIRE(pop.get<persons::DeathDate>()[kP] == ymd(2020, 7, 1));
        CHECK(pop.size<Pensions>() == 2);  // publique et RAFP
        CHECK_FALSE(pension(pop, Regime::Rg).is_valid());
    }
    SECTION("le lendemain : pension, à son montant d'origine") {
        const Population pop = run(ymd(1955, 7, 2));
        REQUIRE(pop.get<persons::DeathDate>()[kP] == ymd(2020, 7, 2));
        const PensionId rg = pension(pop, Regime::Rg);
        REQUIRE(rg.is_valid());
        CHECK(pop.get<pensions::Start>()[rg] == ymd(2020, 7, 1));
        CHECK(pop.get<pensions::MonthlyAmount>()[rg] == pop.get<pensions::AmountAtStart>()[rg]);
    }
}

namespace {

/// Sur une population rejouée : des candidats au départ de `annee`, un sur trois est déjà
/// parti dans l'année précédente, avec une pension publique ; les autres partent dans
/// l'année. Départ planifié à la main ; `publique` : deux ans de services ce jour-là. S'y
/// ajoutent les personnes parties avant T0 avec leur seule pension publique.
struct Dissociee {
    Population pop;
    std::vector<std::optional<Date>> depart;
    std::vector<unsigned char> publique;
};

Dissociee dissocier(const Population& initial, Year annee) {
    const std::size_t n = initial.size<Persons>();
    Dissociee x{initial, std::vector<std::optional<Date>>(n), std::vector<unsigned char>(n, 0)};
    const EssaiNaif naif{initial};
    int k = 0;
    // Déjà parties à T0, encore sans pension du régime général : elles attendent aussi.
    std::vector<unsigned char> rg(n, 0);
    for (const PensionId r : initial.table<Pensions>().row_ids()) {
        if (initial.get<pensions::Regime>()[r] == Regime::Rg &&
            initial.get<pensions::Kind>()[r] == PensionKind::DroitPropre) {
            rg[initial.get<pensions::Person>()[r].value()] = 1;
        }
    }
    for (const EpisodeId e : initial.table<Episodes>().row_ids()) {
        const PersonId p = initial.get<episodes::Person>()[e];
        if (initial.get<episodes::State>()[e] == EpisodeState::Retirement && rg[p.value()] == 0 &&
            !initial.get<persons::DeathDate>()[p]) {
            x.depart[p.value()] = initial.get<episodes::Start>()[e];
            x.publique[p.value()] = 1;
        }
    }
    for (const PersonId p : initial.table<Persons>().row_ids()) {
        x.pop.get_mut<persons::PlannedRetirement>()[p] = std::nullopt;
        if (!naif.candidat(p, annee, DepartureParams{}.age_examen)) {
            continue;
        }
        const bool avant = k % 3 == 0;
        const Year y = avant ? annee - years{1} : annee;
        const Date d = first_of_month_plus(first_day_of(y), months{(k / 3 * 5 + k) % 12});
        ++k;
        const bool publique = naif.droit_public(p, annee, d);
        if (avant && (!publique || !naif.situation_commencee(p, d))) {
            continue;
        }
        x.publique[p.value()] = publique ? 1 : 0;
        x.depart[p.value()] = d;
        if (avant) {
            EpisodeId dernier = EpisodeId::invalid();
            for (const EpisodeId e : initial.table<Episodes>().row_ids()) {
                if (initial.get<episodes::Person>()[e] == p) {
                    dernier = e;
                }
            }
            x.pop.get_mut<episodes::End>()[dernier] = d;
            add_episode(x.pop, p, d, std::nullopt, EpisodeState::Retirement, Cents{0});
        } else {
            x.pop.get_mut<persons::PlannedRetirement>()[p] = d;
        }
    }
    return x;
}

/// Au moins une ligne DroitsRg non nulle.
bool affilie_au_rg(const Population& pop, PersonId p) {
    return std::ranges::any_of(pop.table<DroitsRg>().row_ids(), [&](DroitsRgId r) {
        return pop.get<droits_rg::Person>()[r] == p &&
               (pop.get<droits_rg::SalairePorteAuCompte>()[r] > Cents{0} ||
                pop.get<droits_rg::TrimestresCotises>()[r] + pop.get<droits_rg::TrimestresAssimiles>()[r] >
                    Trimestres{0});
    });
}

/// Date d'effet attendue : essai de chacun des douze mois, sans la propriété P. Sans pension
/// publique, le jour du départ ; sans affiliation au régime général, jamais.
std::optional<Date> effet_naif(const Population& pop, const EssaiNaif& naif, const legislation::ContexteRg& ctx,
                               PersonId p, Year annee, Date depart, bool publique) {
    if (!publique && depart >= first_day_of(annee)) {
        return depart;
    }
    if (!affilie_au_rg(pop, p)) {
        return std::nullopt;
    }
    for (int m = 0; m < 12; ++m) {
        const Date d = first_of_month_plus(first_day_of(annee), months{m});
        const IssueNaive i = naif.essayer(ctx, p, annee, m, depart, pop.get<persons::DepartAnticipe>()[p].has_value());
        if (d >= depart && i.ouvert && i.decote == Trimestres{0}) {
            return d;
        }
    }
    return std::nullopt;
}

}  // namespace

TEST_CASE("effet RG : la planification égale un balayage complet des 12 mois", "[fast][long][engine][effet_rg][omp]") {
    // Propriété P après le départ (departure.hpp) : seul décembre est essayé pour tous.
    // Mêmes années et mêmes réformes que pour le départ (test_departure.cpp).
    legislation::ReformeRg aod;
    aod.decalage_age_ouverture_droits = months{12};
    aod.decalage_aod_nes_a_partir_du = ymd(1965, 1, 1);
    aod.decalage_aod_effet_a_partir_du = ymd(2028, 1, 1);
    const TestLegislation reforme{aod};
    legislation::ReformeRg duree;
    duree.decalage_duree_requise = Trimestres{-6};
    const TestLegislation duree_abaissee{duree};
    const legislation::ContexteRg& reference = reference_legislation();
    const Population initial = population_avec_agents(kSeed, 450);

    std::size_t au_depart = 0;
    std::size_t plus_tard = 0;
    std::size_t en_attente = 0;
    std::size_t agents_seuls = 0;
    std::size_t sans_droit = 0;
    std::size_t longues = 0;   // effet ouvert par la seule carrière longue
    std::size_t retenues = 0;  // de même, mais l'année d'un départ qui n'est pas anticipé : refusé
    const std::vector<std::pair<const legislation::ContexteRg*, Year>> runs{
        {&reference, 2020y}, {&reference, 2023y}, {&duree_abaissee.context(), 2023y}, {&reference, 2026y},
        {&reference, 2027y}, {&reforme.context(), 2027y}, {&reforme.context(), 2028y}};
    for (const auto& [ctx, annee] : runs) {
        Dissociee x = dissocier(initial, annee);
        const auto planned = std::vector(x.pop.get<persons::PlannedRetirement>().begin(),
                                         x.pop.get<persons::PlannedRetirement>().end());
        planifier_effets_rg(View<DepartureAccess>{x.pop}, YearContext{.year = annee - years{1}, .seed = kSeed}, *ctx);
        REQUIRE(x.pop.size<LegislationLog>() == 0);
        CHECK(std::ranges::equal(planned, x.pop.get<persons::PlannedRetirement>()));
        const EssaiNaif naif{x.pop};
        for (const PersonId p : x.pop.table<Persons>().row_ids()) {
            INFO("année " << static_cast<int>(annee) << ", personne " << p.value());
            const std::optional<Date> depart = x.depart[p.value()];
            const std::optional<Date> effet = x.pop.get<persons::PlannedEffetRg>()[p];
            if (!depart) {
                CHECK_FALSE(effet.has_value());
                continue;
            }
            const bool publique = x.publique[p.value()] != 0;
            CHECK(effet == effet_naif(x.pop, naif, *ctx, p, annee, *depart, publique));
            agents_seuls += publique && !affilie_au_rg(x.pop, p) ? 1U : 0U;
            sans_droit += !publique && naif.services(p, annee, *depart) > Jours{0} ? 1U : 0U;
            const bool anticipe = x.pop.get<persons::DepartAnticipe>()[p].has_value();
            const auto par_carriere_longue = [&](Date d, bool admis) {
                const int m = static_cast<int>(static_cast<unsigned>(year_month_day{d}.month())) - 1;
                return naif.essayer(*ctx, p, annee, m, *depart, admis).carriere_longue;
            };
            longues += publique && effet && par_carriere_longue(*effet, anticipe) ? 1U : 0U;
            retenues += publique && !effet && *depart >= first_day_of(annee) && !anticipe &&
                                par_carriere_longue(first_of_month_plus(first_day_of(annee), months{11}), true)
                            ? 1U
                            : 0U;
            CHECK((!effet || *effet >= *depart));
            au_depart += effet == depart ? 1U : 0U;
            plus_tard += effet && *effet > *depart ? 1U : 0U;
            en_attente += effet ? 0U : 1U;
        }
    }
    INFO(au_depart << " au départ, " << plus_tard << " plus tard, " << en_attente << " en attente, "
                   << agents_seuls << " sans affiliation, " << sans_droit << " à services rétablis, "
                   << longues << " pour carrière longue, " << retenues << " retenues l'année du départ");
    CHECK(longues > 0);
    CHECK(retenues > 0);
    CHECK(au_depart > 0);
    CHECK(plus_tard > 0);
    CHECK(en_attente > 0);
    CHECK(agents_seuls > 0);
    CHECK(sans_droit > 0);
}

TEST_CASE("effet RG : même règle pour les deux modules de départ", "[fast][long][engine][effet_rg][omp]") {
    DepartureParams params;
    params.module = GENERATE(DepartureModule::TauxPlein, DepartureModule::HasardCale);
    Population pop = population_avec_agents(kSeed, 450);
    const EssaiNaif naif{pop};
    make_departure(params, reference_legislation()).run(pop, YearContext{.year = 2019y, .seed = kSeed});
    std::size_t departs = 0;
    std::size_t differes = 0;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const std::optional<Date> depart = pop.get<persons::PlannedRetirement>()[p];
        if (!depart) {
            continue;
        }
        INFO("personne " << p.value());
        const bool publique = naif.droit_public(p, 2020y, *depart);
        const std::optional<Date> effet = pop.get<persons::PlannedEffetRg>()[p];
        CHECK(effet == effet_naif(pop, naif, reference_legislation(), p, 2020y, *depart, publique));
        ++departs;
        differes += effet != depart ? 1U : 0U;
    }
    INFO(departs << " départs, dont " << differes << " sans effet ce jour-là");
    CHECK(departs > differes);
    CHECK(differes > 0);
}

TEST_CASE("effet RG : ni les épisodes ni les décès n'en dépendent", "[fast][long][engine][effet_rg][omp]") {
    // Nombres aléatoires communs, tous risques actifs. Mêmes départs de 2020 : dans `sans`,
    // l'effet au régime général est ramené au jour du départ si le droit y est ouvert ; dans
    // `avec`, il attend.
    EngineParams params;
    params.departure.module = DepartureModule::HasardCale;
    Population avec = population_avec_agents(kSeed, 450);
    make_departure(params.departure, reference_legislation()).run(avec, YearContext{.year = 2019y, .seed = kSeed});
    Population sans = avec;
    const EssaiNaif naif{avec};
    for (const PersonId p : sans.table<Persons>().row_ids()) {
        const std::optional<Date> d = sans.get<persons::PlannedRetirement>()[p];
        if (d && affilie_au_rg(avec, p) &&
            naif.essayer(reference_legislation(), p, 2020y, static_cast<int>(static_cast<unsigned>(
                                                                 year_month_day{*d}.month())) - 1, *d).ouvert) {
            sans.get_mut<persons::PlannedEffetRg>()[p] = d;
        }
    }
    const AnnualScheduler scheduler = make_annual_scheduler(params, reference_legislation());
    const SimulationOptions options{.seed = kSeed, .last_year = 2023y};
    REQUIRE(simulate(sans, scheduler, options).has_value());
    REQUIRE(simulate(avec, scheduler, options).has_value());
    CHECK(std::ranges::equal(sans.get<persons::DeathDate>(), avec.get<persons::DeathDate>()));
    const auto a = trajectories(sans);
    const auto b = trajectories(avec);
    REQUIRE(a.size() == b.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        INFO("personne " << i);
        CHECK(a[i].episodes == b[i].episodes);
    }
    // Les effets, eux, diffèrent.
    CHECK(std::ranges::count(avec.get<pensions::Regime>(), Regime::Rg) <
          std::ranges::count(sans.get<pensions::Regime>(), Regime::Rg));
}

TEST_CASE("effet RG : l'audit signale un effet oublié ou une pension différée avec décote",
          "[fast][engine][effet_rg][audit]") {
    SECTION("oublié : taux plein acquis le 1er janvier, et toujours pas de pension") {
        // Génération 1953 : 66 ans et 2 mois le 15/12/2019, effet le 1/1/2020.
        Population pop = rejouer(parti_en_2015(ymd(1953, 10, 15)));
        REQUIRE(effet_planifie(pop) == ymd(2020, 1, 1));
        pop.get_mut<persons::PlannedEffetRg>()[kP] = std::nullopt;
        simuler(pop, 2020y);
        const std::vector<AuditFinding> attendu{{AuditKind::EffetRgMismatch, kP, 2020y}};
        CHECK(legislation::audit_legislation(pop, reference_legislation()) == attendu);
        CHECK(legislation::audit_legislation(pop, reference_legislation(), legislation::AuditScope::only(2020y)) ==
              attendu);
        // Le module se rattrape : effet au 1er janvier suivant.
        CHECK(effet_planifie(pop) == ymd(2021, 1, 1));
    }
    SECTION("oublié : le taux plein ne tient qu'aux services publics") {
        // Née le 15/6/1960, active. Privé : 54 trimestres. Public : 118. Avec 172 trimestres sur
        // 167, taux plein à 62 ans ; avec 54, il faudrait attendre 67 ans. Trois années de chômage :
        // 164 trimestres cotisés ou réputés tels, pas de carrière longue.
        Population initiale{2020y};
        const PersonId p = add_person(initiale, add_household(initiale), ymd(1960, 6, 15));
        add_episode(initiale, p, ymd(1976, 7, 1), ymd(1987, 1, 1), EpisodeState::EmploymentPrivate, Cents{2'000'000});
        add_episode(initiale, p, ymd(1987, 1, 1), ymd(1990, 1, 1), EpisodeState::UnemploymentCompensated, Cents{0});
        add_episode(initiale, p, ymd(1990, 1, 1), ymd(2019, 7, 1), EpisodeState::EmploymentFpActive, Cents{2'400'000});
        add_episode(initiale, p, ymd(2019, 7, 1), std::nullopt, EpisodeState::Retirement, Cents{0});
        Population pop = rejouer(std::move(initiale));
        simuler(pop, 2021y);
        REQUIRE(effet_planifie(pop) == ymd(2022, 7, 1));
        CHECK(legislation::audit_legislation(pop, reference_legislation()).empty());
        for (const Year y : {2022y, 2023y}) {
            pop.get_mut<persons::PlannedEffetRg>()[kP] = std::nullopt;
            simuler(pop, y);
        }
        CHECK(legislation::audit_legislation(pop, reference_legislation()) ==
              std::vector<AuditFinding>{{AuditKind::EffetRgMismatch, kP, 2023y}});
    }
    SECTION("différée, avec décote") {
        // 62 ans en 2020, 151 trimestres sur 167.
        Population pop = rejouer(parti_en_2015());
        pop.get_mut<persons::PlannedEffetRg>()[kP] = ymd(2020, 8, 1);
        simuler(pop, 2020y);
        REQUIRE(pension(pop, Regime::Rg).is_valid());
        CHECK(legislation::audit_legislation(pop, reference_legislation()) ==
              std::vector<AuditFinding>{{AuditKind::EffetRgMismatch, kP, 2020y}});
    }
}
