// Réversion dans la simulation (J2, tâche 9) : cycle des droits d'un conjoint survivant,
// du décès au réexamen annuel, sur des populations construites à la main puis rejouées
// de 2014 à 2019. Les règles de calcul elles-mêmes ont leurs cas types dans
// test_reversion.cpp et legislation/regime_general/tests/.

#include "support/engine_support.hpp"
#include "support/person_trajectory.hpp"
#include "support/population_gen.hpp"

#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/output/paired.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

constexpr Cents kSalaire{2'000'000};

struct Vie {
    Date naissance;
    std::optional<Date> deces = std::nullopt;
    std::optional<Date> emploi_du = std::nullopt;
    std::optional<Date> emploi_au = std::nullopt;  ///< retraite ce jour-là si `retraite`
    bool retraite = false;
    Cents salaire = kSalaire;
    Sex sexe = Sex::Female;
};

PersonId personne(Population& pop, const Vie& v) {
    const PersonId p = add_person(pop, add_household(pop), v.naissance, v.deces, v.sexe);
    if (v.emploi_du) {
        add_episode(pop, p, *v.emploi_du, v.emploi_au ? v.emploi_au : v.deces, EpisodeState::EmploymentPrivate,
                    v.salaire);
    }
    if (v.emploi_au) {
        add_episode(pop, p, *v.emploi_au, v.deces, v.retraite ? EpisodeState::Retirement : EpisodeState::Inactivity,
                    Cents{0});
    }
    return p;
}

/// Assuré né le 15/6/1945, carrière complète, retraité le 1/7/2008.
PersonId retraite_decede(Population& pop, Date deces) {
    return personne(pop, {.naissance = ymd(1945, 6, 15),
                          .deces = deces,
                          .emploi_du = ymd(1965, 7, 1),
                          .emploi_au = ymd(2008, 7, 1),
                          .retraite = true,
                          .sexe = Sex::Male});
}

/// Mariage dissous par le décès de `b`.
void veuvage(Population& pop, PersonId a, PersonId b, Date mariage) {
    add_union(pop, a, b, mariage, pop.get<persons::DeathDate>()[b], UnionEndReason::Widowhood, mariage);
}

/// Chaque couple en cours dans un seul ménage (invariant UnionSplitHousehold).
void loger_les_couples(Population& pop) {
    const auto menage = pop.get_mut<persons::Household>();
    for (const UnionId u : pop.table<Unions>().row_ids()) {
        if (!pop.get<unions::End>()[u]) {
            menage[pop.get<unions::PartnerB>()[u]] = menage[pop.get<unions::PartnerA>()[u]];
        }
    }
}

/// Population rejouée, valide, et conforme à l'audit.
Population rejouer(Population pop, const legislation::ContexteRg& ctx = reference_legislation()) {
    loger_les_couples(pop);
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, ctx, DepartureParams{},
                            rng::Seed{0}, rng::Replication{0});
    REQUIRE(r.has_value());
    const auto violations = validate(*r);
    INFO(describe(violations));
    REQUIRE(violations.empty());
    REQUIRE(validate_droits(*r).empty());
    REQUIRE(legislation::audit_legislation(*r, ctx).empty());
    return std::move(*r);
}

std::optional<DroitsReversionId> droit(const Population& pop, PersonId p, PersonId defunt) {
    for (const DroitsReversionId r : pop.table<DroitsReversion>().row_ids()) {
        if (pop.get<droits_reversion::Regime>()[r] == Regime::Rg && pop.get<droits_reversion::Person>()[r] == p &&
            pop.get<droits_reversion::Origin>()[r] == defunt) {
            return r;
        }
    }
    return std::nullopt;
}

PensionId pension(const Population& pop, PersonId p, PersonId origine) {
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Regime>()[r] == Regime::Rg && pop.get<pensions::Person>()[r] == p &&
            pop.get<pensions::Origin>()[r] == origine) {
            return r;
        }
    }
    FAIL("pension absente");
    std::abort();
}

/// a et b égaux à `tolerance` centimes près (arrondis successifs).
bool proches(Cents a, Cents b, std::int64_t tolerance = 1) { return std::abs(a.value() - b.value()) <= tolerance; }

/// 54 % (D. 353-1) de la pension de base et de la surcote du défunt.
Cents taux_54(Cents assiette) { return Cents{(assiette.value() * 54 + 50) / 100}; }

/// Assiette de la réversion sur la pension du défunt, et dans la ligne de droits.
Cents assiette(const Population& pop, PensionId r) {
    return pop.get<pensions::BaseAmount>()[r] + pop.get<pensions::SurcoteAmount>()[r];
}
Cents assiette(const Population& pop, DroitsReversionId r) {
    return pop.get<droits_reversion::BaseAmount>()[r] + pop.get<droits_reversion::SurcoteAmount>()[r];
}

}  // namespace

TEST_CASE("réversion simulée : décès de l'assuré dans l'année", "[fast][legislation][reversion]") {
    // Le mari, retraité, meurt le 10/5/2019. La veuve a 64 ans et n'a jamais cotisé : la
    // réversion prend effet le 1/6/2019, 54 % de la pension de base et de la
    // surcote, sans minimum ni majoration de 11,1 % (67 ans). Sept mensualités, de juin à décembre.
    Population pop{2020y};
    const PersonId mari = retraite_decede(pop, ymd(2019, 5, 10));
    const PersonId veuve = personne(pop, {.naissance = ymd(1955, 3, 20)});
    veuvage(pop, veuve, mari, ymd(1975, 6, 1));
    pop = rejouer(std::move(pop));

    const auto r = droit(pop, veuve, mari);
    REQUIRE(r.has_value());
    CHECK(pop.get<droits_reversion::DateEffet>()[*r] == ymd(2019, 6, 1));
    // Ni trimestre ni pension personnelle à demander, âge d'ouverture passé : définitive.
    CHECK(pop.get<droits_reversion::Etat>()[*r] == EtatDroitReversion::DefinitiveEntiere);
    const PensionId pn = pension(pop, veuve, mari);
    const Cents base = assiette(pop, pension(pop, mari, mari));
    CHECK(base > Cents{0});
    CHECK(pop.get<pensions::Kind>()[pn] == PensionKind::Reversion);
    CHECK(pop.get<pensions::Start>()[pn] == ymd(2019, 6, 1));
    CHECK(proches(pop.get<pensions::AmountAtStart>()[pn], taux_54(base)));
    CHECK(pop.get<droits_reversion::ServiAnnee>()[*r] == pop.get<pensions::AmountAtStart>()[pn] * std::int64_t{7});

    // Simulée jusqu'en 2023 sans autre événement : la pension du défunt est revalorisée
    // chaque 1er janvier (prix stables jusqu'en 2020, + 1,5 % par an ensuite), la
    // réversion en reste à 54 %, et ses douze mensualités sont comptées. La veuve a
    // 67 ans le 20/3/2022 : majoration de 11,1 % depuis le 1er janvier suivant.
    const EngineParams params = quiet_params();
    const AnnualScheduler scheduler = make_annual_scheduler(params, reference_legislation());
    REQUIRE(simulate(pop, scheduler, SimulationOptions{.seed = rng::Seed{1}, .last_year = 2023y}).has_value());
    REQUIRE(legislation::audit_legislation(pop, reference_legislation()).empty());
    CHECK(proches(assiette(pop, *r), Cents{std::llround(static_cast<double>(base.value()) * 1.015 * 1.015 * 1.015)}, 3));
    const Cents reversion = pop.get<pensions::BaseAmount>()[pn];
    CHECK(proches(reversion, taux_54(assiette(pop, *r))));
    CHECK(proches(pop.get<pensions::MonthlyAmount>()[pn], Cents{reversion.value() * 1111 / 1000}));
    CHECK(proches(pop.get<droits_reversion::ServiAnnee>()[*r],
                  Cents{pop.get<pensions::MonthlyAmount>()[pn].value() * 12 * 1000 / 1015}, 24));
}

TEST_CASE("réversion simulée : décès des deux conjoints la même année", "[fast][legislation][reversion]") {
    Population pop{2020y};
    // Huit mensualités, d'avril à novembre : la mensualité du mois du décès est due.
    const PersonId mari = retraite_decede(pop, ymd(2019, 3, 10));
    const PersonId veuve = personne(pop, {.naissance = ymd(1955, 3, 20), .deces = ymd(2019, 11, 20)});
    veuvage(pop, veuve, mari, ymd(1975, 6, 1));
    // Morte avant le premier jour possible (1/4/2019) : aucun droit.
    const PersonId mari2 = retraite_decede(pop, ymd(2019, 3, 10));
    const PersonId veuve2 = personne(pop, {.naissance = ymd(1955, 3, 20), .deces = ymd(2019, 3, 25)});
    veuvage(pop, veuve2, mari2, ymd(1975, 6, 1));
    pop = rejouer(std::move(pop));

    const auto r = droit(pop, veuve, mari);
    REQUIRE(r.has_value());
    CHECK(pop.get<droits_reversion::DateEffet>()[*r] == ymd(2019, 4, 1));
    const PensionId pn = pension(pop, veuve, mari);
    CHECK(pop.get<droits_reversion::ServiAnnee>()[*r] == pop.get<pensions::AmountAtStart>()[pn] * std::int64_t{8});
    // Plus rien ne change après le décès : pas de revalorisation au 1/1/2020.
    CHECK(pop.get<pensions::MonthlyAmount>()[pn] == pop.get<pensions::AmountAtStart>()[pn]);
    CHECK(pop.size<DroitsReversion>() == 1);
}

TEST_CASE("réversion simulée : veuvage avant 55 ans", "[fast][legislation][reversion]") {
    Population pop{2020y};
    const PersonId mari = retraite_decede(pop, ymd(2014, 5, 5));
    // 55 ans le 20/7/2017 : ouverture au 1/8/2017.
    const PersonId veuve = personne(pop, {.naissance = ymd(1962, 7, 20)});
    veuvage(pop, veuve, mari, ymd(1985, 6, 1));
    // 49 ans à T0 : droit en attente, montants du défunt revalorisés.
    const PersonId mari2 = retraite_decede(pop, ymd(2014, 5, 5));
    const PersonId jeune = personne(pop, {.naissance = ymd(1970, 7, 20)});
    veuvage(pop, jeune, mari2, ymd(1995, 6, 1));
    pop = rejouer(std::move(pop));

    const auto r = droit(pop, veuve, mari);
    REQUIRE(r.has_value());
    CHECK(pop.get<droits_reversion::DateEffet>()[*r] == ymd(2017, 8, 1));
    const PensionId pn = pension(pop, veuve, mari);
    CHECK(pop.get<pensions::Start>()[pn] == ymd(2017, 8, 1));
    CHECK(proches(pop.get<pensions::MonthlyAmount>()[pn], taux_54(assiette(pop, *r))));

    const auto attente = droit(pop, jeune, mari2);
    REQUIRE(attente.has_value());
    CHECK(pop.get<droits_reversion::Etat>()[*attente] == EtatDroitReversion::EnAttente);
    CHECK_FALSE(pop.get<droits_reversion::DateEffet>()[*attente].has_value());
    CHECK(pop.get<droits_reversion::BaseAmount>()[*attente] == pop.get<droits_reversion::BaseAmount>()[*r]);
    CHECK(pop.get<droits_reversion::ServiAnnee>()[*attente] == Cents{0});
    // Dans chacun des deux régimes : deux droits propres et une réversion, celle de la veuve.
    CHECK(pop.size<Pensions>() == 6);
}

TEST_CASE("réversion simulée : plusieurs ex-conjoints et report de part", "[fast][legislation][reversion]") {
    // Mariages du 1/1/1970 au 1/1/1985 (180 mois) et du 1/1/1990 au décès, le 15/12/2015
    // (311 mois entiers). La seconde épouse meurt le 12/4/2018 : le 1/5/2018, la première
    // reçoit la réversion entière, alors que ses droits sont définitifs depuis 2017.
    // Une compagne non mariée (1986-1989) n'a aucun droit.
    Population pop{2020y};
    const PersonId assure = retraite_decede(pop, ymd(2015, 12, 15));
    const PersonId premiere = personne(pop, {.naissance = ymd(1955, 1, 20)});
    const PersonId compagne = personne(pop, {.naissance = ymd(1955, 1, 20)});
    const PersonId seconde = personne(pop, {.naissance = ymd(1955, 1, 20), .deces = ymd(2018, 4, 12)});
    // Âge minimal d'union : 1970 est trop tôt pour une personne née en 1955.
    pop.get_mut<persons::BirthDate>()[premiere] = ymd(1951, 12, 20);
    add_union(pop, premiere, assure, ymd(1970, 1, 1), ymd(1985, 1, 1), UnionEndReason::Separation, ymd(1970, 1, 1));
    add_union(pop, compagne, assure, ymd(1986, 1, 1), ymd(1989, 1, 1), UnionEndReason::Separation, std::nullopt);
    veuvage(pop, seconde, assure, ymd(1990, 1, 1));
    pop = rejouer(std::move(pop));

    CHECK_FALSE(droit(pop, compagne, assure).has_value());
    const auto r1 = droit(pop, premiere, assure);
    const auto r2 = droit(pop, seconde, assure);
    REQUIRE(r1.has_value());
    REQUIRE(r2.has_value());
    const PensionId p1 = pension(pop, premiere, assure);
    const PensionId p2 = pension(pop, seconde, assure);
    const std::int64_t entiere = taux_54(assiette(pop, pension(pop, assure, assure))).value();
    CHECK(pop.get<pensions::Start>()[p1] == ymd(2016, 1, 1));
    CHECK(pop.get<pensions::Start>()[p2] == ymd(2016, 1, 1));
    CHECK(proches(pop.get<pensions::AmountAtStart>()[p1], Cents{entiere * 180 / 491}, 2));
    CHECK(proches(pop.get<pensions::AmountAtStart>()[p2], Cents{entiere * 311 / 491}, 2));
    // Après le report : 54 % de la pension du défunt, et 11,1 % de plus à 67 ans.
    CHECK(pop.get<droits_reversion::Etat>()[*r1] == EtatDroitReversion::DefinitiveEntiere);
    CHECK(proches(pop.get<pensions::BaseAmount>()[p1], Cents{entiere}));
    CHECK(proches(pop.get<pensions::MonthlyAmount>()[p1], Cents{entiere * 1111 / 1000}));
    // Quatre mensualités l'année de son décès, de janvier à avril ; les lignes d'une
    // bénéficiaire décédée ne changent plus.
    CHECK(pop.get<droits_reversion::ServiAnnee>()[*r2] ==
          pop.get<pensions::AmountAtStart>()[p2] * std::int64_t{4});
}

TEST_CASE("réversion simulée : assuré mort sans pension", "[fast][legislation][reversion]") {
    // Né en 1965, en emploi depuis le 1/1/1985, mort le 20/8/2016 : compte arrêté au
    // 30/6/2016, dernier trimestre civil avant le décès, soit 31 × 4 + 2 = 126 trimestres.
    Population pop{2020y};
    const PersonId assure = personne(pop, {.naissance = ymd(1965, 2, 3),
                                           .deces = ymd(2016, 8, 20),
                                           .emploi_du = ymd(1985, 1, 1),
                                           .salaire = Cents{700'000},
                                           .sexe = Sex::Male});
    const PersonId veuve = personne(pop, {.naissance = ymd(1958, 2, 10)});
    veuvage(pop, veuve, assure, ymd(1990, 6, 1));
    // Ni trimestre ni pension : le conjoint survivant n'a pas de droit.
    const PersonId sans_carriere =
        personne(pop, {.naissance = ymd(1950, 2, 3), .deces = ymd(2016, 8, 20), .sexe = Sex::Male});
    const PersonId veuve2 = personne(pop, {.naissance = ymd(1958, 2, 10)});
    veuvage(pop, veuve2, sans_carriere, ymd(1990, 6, 1));
    pop = rejouer(std::move(pop));

    std::optional<Trimestres> derniers;
    for (const DroitsRgId r : pop.table<DroitsRg>().row_ids()) {
        if (pop.get<droits_rg::Person>()[r] == assure && pop.get<droits_rg::Year>()[r] == 2016y) {
            derniers = pop.get<droits_rg::TrimestresCotises>()[r];
        }
    }
    REQUIRE(derniers.has_value());
    CHECK(derniers->value() == 2);
    const auto r = droit(pop, veuve, assure);
    REQUIRE(r.has_value());
    CHECK(pop.get<droits_reversion::DateEffet>()[*r] == ymd(2016, 9, 1));
    CHECK(pop.get<droits_reversion::DureeAssurance>()[*r].value() == 126);
    CHECK(pop.get<droits_reversion::BaseAmount>()[*r] > Cents{0});
    CHECK_FALSE(droit(pop, veuve2, sans_carriere).has_value());
}

TEST_CASE("réversion simulée : décès entre le départ et l'effet au régime général",
          "[fast][legislation][reversion][effet_rg]") {
    // Deux jumeaux nés le 15/6/1958 : emploi privé dès le 1/10/1978, public du 1/1/1990 au
    // 1/8/2015, morts le 10/5/2019. L'un part en retraite avec une pension publique, et
    // attend 67 ans au régime général ; l'autre devient inactif, sans pension. Leurs
    // droits au régime général et à l'Agirc-Arrco sont les mêmes, donc aussi ceux des veuves.
    Population pop{2020y};
    const Date depart = ymd(2015, 8, 1);
    const Date deces = ymd(2019, 5, 10);
    const auto assure = [&](bool retraite) {
        const PersonId p = add_person(pop, add_household(pop), ymd(1958, 6, 15), deces, Sex::Male);
        // Assez pour que la réversion dépasse son minimum.
        add_episode(pop, p, ymd(1978, 10, 1), ymd(1990, 1, 1), EpisodeState::EmploymentPrivate, Cents{4'000'000});
        add_episode(pop, p, ymd(1990, 1, 1), depart, EpisodeState::EmploymentFpActive, kSalaire);
        add_episode(pop, p, depart, deces, retraite ? EpisodeState::Retirement : EpisodeState::Inactivity, Cents{0});
        return p;
    };
    const PersonId parti = assure(true);
    const PersonId inactif = assure(false);
    const auto veuve_de = [&](PersonId mari, Date naissance) {
        const PersonId p = personne(pop, {.naissance = naissance});
        add_union(pop, p, mari, ymd(1990, 6, 1), deces, UnionEndReason::Widowhood, ymd(1990, 6, 1));
        return p;
    };
    // Une veuve de 64 ans, dont la réversion s'ouvre aussitôt ; pour une veuve de 48 ans, elle
    // attend les 55 ans : un défunt chacune, pour ne pas partager la réversion.
    const Date agee = ymd(1955, 3, 20);
    const Date jeune = ymd(1970, 7, 20);
    const PersonId veuve_a = veuve_de(parti, agee);
    const PersonId veuve_b = veuve_de(inactif, agee);
    const PersonId parti_2 = assure(true);
    const PersonId inactif_2 = assure(false);
    const PersonId jeune_a = veuve_de(parti_2, jeune);
    const PersonId jeune_b = veuve_de(inactif_2, jeune);
    pop = rejouer(std::move(pop));

    // Mort avant l'effet : aucune pension propre au régime général ni à l'Agirc-Arrco.
    // La pension publique s'éteint au décès, et sa réversion n'attend pas celle du régime
    // général : les quatre veuves l'ont aussitôt, quel que soit leur âge.
    std::size_t publiques = 0;
    std::size_t reversions_publiques = 0;
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        const bool publique = is_public_base(pop.get<pensions::Regime>()[r]);
        const bool reversion = pop.get<pensions::Kind>()[r] == PensionKind::Reversion;
        CHECK((reversion || publique));
        publiques += publique && !reversion ? 1U : 0U;
        reversions_publiques += publique && reversion ? 1U : 0U;
    }
    CHECK(publiques == 2);
    CHECK(reversions_publiques == 4);
    const auto memes_droits = [&](PersonId x, PersonId mari_x, PersonId y, PersonId mari_y) {
        const auto a = droit(pop, x, mari_x);
        const auto b = droit(pop, y, mari_y);
        REQUIRE(a.has_value());
        REQUIRE(b.has_value());
        CHECK(pop.get<droits_reversion::Etat>()[*a] == pop.get<droits_reversion::Etat>()[*b]);
        CHECK(pop.get<droits_reversion::DateEffet>()[*a] == pop.get<droits_reversion::DateEffet>()[*b]);
        CHECK(pop.get<droits_reversion::DureeAssurance>()[*a] == pop.get<droits_reversion::DureeAssurance>()[*b]);
        CHECK(pop.get<droits_reversion::BaseAmount>()[*a] == pop.get<droits_reversion::BaseAmount>()[*b]);
        CHECK(pop.get<droits_reversion::SurcoteAmount>()[*a] == pop.get<droits_reversion::SurcoteAmount>()[*b]);
        CHECK(pop.get<droits_reversion::MontantReduit>()[*a] == pop.get<droits_reversion::MontantReduit>()[*b]);
        CHECK(pop.get<droits_reversion::BaseAmount>()[*a] > Cents{0});
        return *a;
    };
    const DroitsReversionId ouvert = memes_droits(veuve_a, parti, veuve_b, inactif);
    CHECK(pop.get<droits_reversion::DateEffet>()[ouvert] == ymd(2019, 6, 1));
    const DroitsReversionId attente = memes_droits(jeune_a, parti_2, jeune_b, inactif_2);
    CHECK(pop.get<droits_reversion::Etat>()[attente] == EtatDroitReversion::EnAttente);
    CHECK(proches(pop.get<pensions::BaseAmount>()[pension(pop, veuve_a, parti)], taux_54(assiette(pop, ouvert))));

    // Agirc-Arrco : 60 % des points acquis, sans minoration.
    const auto complementaire = [&](PersonId veuve) {
        PensionId out = PensionId::invalid();
        for (const PensionId r : pop.table<Pensions>().row_ids()) {
            if (pop.get<pensions::Regime>()[r] == Regime::AgircArrco && pop.get<pensions::Person>()[r] == veuve) {
                out = r;
            }
        }
        REQUIRE(out.is_valid());
        return out;
    };
    const PensionId aa_a = complementaire(veuve_a);
    const PensionId aa_b = complementaire(veuve_b);
    CHECK(pop.get<pensions::Points>()[aa_a] > CentiPoints{0});
    CHECK(pop.get<pensions::Points>()[aa_a] == pop.get<pensions::Points>()[aa_b]);
    CHECK(pop.get<pensions::Coefficient>()[aa_a] == Taux{100'000});
    CHECK(pop.get<pensions::MonthlyAmount>()[aa_a] == pop.get<pensions::MonthlyAmount>()[aa_b]);
}

TEST_CASE("réversion simulée : bénéficiaire partie, sans pension du régime général encore",
          "[fast][legislation][reversion][effet_rg]") {
    // Née le 15/6/1956, partie le 1/8/2013 avec une pension publique ; 67 ans, donc effet au
    // régime général, le 1/7/2023. Le mari meurt le 10/5/2019. Tant que toutes ses pensions
    // n'ont pas pris effet, sa réversion reste révisable (R. 353-1-1).
    Population pop{2020y};
    const PersonId mari = retraite_decede(pop, ymd(2019, 5, 10));
    const PersonId veuve = add_person(pop, add_household(pop), ymd(1956, 6, 15));
    const Date depart = ymd(2013, 8, 1);
    add_episode(pop, veuve, ymd(1980, 1, 1), ymd(1990, 1, 1), EpisodeState::EmploymentPrivate, Cents{1'000'000});
    add_episode(pop, veuve, ymd(1990, 1, 1), depart, EpisodeState::EmploymentFpActive, Cents{1'000'000});
    add_episode(pop, veuve, depart, std::nullopt, EpisodeState::Retirement, Cents{0});
    veuvage(pop, veuve, mari, ymd(1980, 6, 1));
    pop = rejouer(std::move(pop));
    const auto r = droit(pop, veuve, mari);
    REQUIRE(r.has_value());
    CHECK(pop.get<droits_reversion::DateEffet>()[*r] == ymd(2019, 6, 1));
    CHECK(pop.get<droits_reversion::Etat>()[*r] == EtatDroitReversion::Revisable);

    const EngineParams params = quiet_params();
    const AnnualScheduler scheduler = make_annual_scheduler(params, reference_legislation());
    REQUIRE(simulate(pop, scheduler, SimulationOptions{.seed = rng::Seed{1}, .last_year = 2022y}).has_value());
    CHECK(pop.get<droits_reversion::Etat>()[*r] == EtatDroitReversion::Revisable);
    CHECK_FALSE(pop.get<droits_reversion::DateDefinitive>()[*r].has_value());
    REQUIRE(simulate(pop, scheduler, SimulationOptions{.seed = rng::Seed{1}, .last_year = 2023y}).has_value());
    CHECK(pop.get<pensions::Start>()[pension(pop, veuve, veuve)] == ymd(2023, 7, 1));
    CHECK(pop.get<droits_reversion::DateDefinitive>()[*r] == ymd(2023, 10, 1));
    CHECK(pop.get<droits_reversion::Etat>()[*r] != EtatDroitReversion::Revisable);
    CHECK(legislation::audit_legislation(pop, reference_legislation()).empty());
}

TEST_CASE("réversion simulée : pension complémentaire et minimum contributif dans les ressources",
          "[fast][legislation][reversion]") {
    // Plafond d'une personne seule en 2020 : 2 080 × 10,15 € = 21 112 €, soit 1 759,33 €
    // par mois. Chaque veuve, retraitée depuis le 1/7/2017, perd son mari le 10/5/2019.
    const Cents plafond{175'933};
    Population pop{2020y};
    const auto veuve = [&](Cents salaire, Cents salaire_du_mari) {
        const PersonId mari = personne(pop, {.naissance = ymd(1945, 6, 15),
                                             .deces = ymd(2019, 5, 10),
                                             .emploi_du = ymd(1965, 7, 1),
                                             .emploi_au = ymd(2008, 7, 1),
                                             .retraite = true,
                                             .salaire = salaire_du_mari,
                                             .sexe = Sex::Male});
        const PersonId p = add_person(pop, add_household(pop), ymd(1955, 3, 20));
        add_episode(pop, p, ymd(1974, 1, 1), ymd(2017, 7, 1), EpisodeState::EmploymentPrivate, salaire);
        add_episode(pop, p, ymd(2017, 7, 1), std::nullopt, EpisodeState::Retirement, Cents{0});
        veuvage(pop, p, mari, ymd(1980, 6, 1));
        return std::pair{p, mari};
    };
    // 1. Salaire de 26 000 € : pension de 1 083 €, au-dessus du minimum. Réversion entière :
    //    0,54 × 833 = 450 €. Sans complémentaire, le total reste sous le plafond.
    const auto privee = veuve(Cents{2'600'000}, kSalaire);
    // 2. Salaire de 12 000 € : 500 €, portés à 803 € par le minimum. Le mari gagnait 40 000 € :
    //    réversion entière de 0,54 × 1 667 = 900 €.
    const auto modeste = veuve(Cents{1'200'000}, Cents{4'000'000});
    pop = rejouer(std::move(pop));

    struct Montants {
        Cents base, minimum, complementaire, reversion, entiere;
    };
    const auto montants = [&](std::pair<PersonId, PersonId> couple) {
        const auto [p, mari] = couple;
        Montants m{};
        for (const PensionId r : pop.table<Pensions>().row_ids()) {
            if (pop.get<pensions::Person>()[r] != p) {
                continue;
            }
            const Regime regime = pop.get<pensions::Regime>()[r];
            const bool rg = regime == Regime::Rg;
            if (pop.get<pensions::Kind>()[r] == PensionKind::Reversion) {
                // La réversion Agirc-Arrco n'est pas une ressource.
                m.reversion = rg ? pop.get<pensions::BaseAmount>()[r] : m.reversion;
            } else if (rg) {
                m.base = assiette(pop, r);
                m.minimum = pop.get<pensions::MinimumAmount>()[r];
            } else if (regime == Regime::AgircArrco) {
                m.complementaire = pop.get<pensions::BaseAmount>()[r];
            }
        }
        m.entiere = taux_54(assiette(pop, pension(pop, mari, mari)));
        return m;
    };
    // La complémentaire réduit la réversion : sans elle, le total resterait sous le plafond.
    const Montants b = montants(privee);
    CHECK(b.minimum == Cents{0});
    CHECK(b.base + b.entiere < plafond);
    CHECK(b.complementaire > Cents{0});
    CHECK(b.base + b.complementaire + b.entiere > plafond);
    CHECK(proches(b.reversion, plafond - b.base - b.complementaire, 2));

    // Le minimum réduit la réversion : sans lui, le total resterait sous le plafond.
    const Montants c = montants(modeste);
    CHECK(c.minimum > Cents{0});
    CHECK(c.base + c.complementaire + c.entiere < plafond);
    CHECK(proches(c.reversion, plafond - c.base - c.minimum - c.complementaire, 2));
}

TEST_CASE("réversion simulée : ressources du bénéficiaire et de son ménage", "[fast][legislation][reversion]") {
    Population pop{2020y};
    const Cents eleve{4'000'000};
    // 1. Salariée jusqu'au 1/1/2017 : demandes rejetées en 2015, 2016 et 2017 (ses
    //    salaires de l'année passée, même réduits de 30 %, dépassent 2 080 SMIC
    //    horaires) ; la demande du 1/1/2018 aboutit.
    const PersonId mari1 = retraite_decede(pop, ymd(2015, 3, 10));
    const PersonId salariee = personne(pop, {.naissance = ymd(1959, 1, 10),
                                             .emploi_du = ymd(1985, 1, 1),
                                             .emploi_au = ymd(2017, 1, 1),
                                             .salaire = eleve});
    veuvage(pop, salariee, mari1, ymd(1985, 6, 1));
    // 2. Sans ressources propres, mais en couple avec un salarié bien payé : rejetée.
    const PersonId mari2 = retraite_decede(pop, ymd(2015, 3, 10));
    const PersonId remise = personne(pop, {.naissance = ymd(1955, 1, 10)});
    veuvage(pop, remise, mari2, ymd(1985, 6, 1));
    const PersonId compagnon = personne(
        pop, {.naissance = ymd(1965, 1, 10), .emploi_du = ymd(1985, 1, 1), .salaire = eleve, .sexe = Sex::Male});
    add_union(pop, remise, compagnon, ymd(2015, 3, 20), std::nullopt, UnionEndReason::Ongoing);
    // 3. Séparée de lui le 15/6/2018 : ouverture à la demande du 1/1/2019, où il ne
    //    compte plus (ressources du ménage à la date de la demande).
    const PersonId mari3 = retraite_decede(pop, ymd(2015, 3, 10));
    const PersonId separee = personne(pop, {.naissance = ymd(1955, 1, 10)});
    veuvage(pop, separee, mari3, ymd(1985, 6, 1));
    const PersonId compagnon3 = personne(
        pop, {.naissance = ymd(1965, 1, 10), .emploi_du = ymd(1985, 1, 1), .salaire = eleve, .sexe = Sex::Male});
    add_union(pop, separee, compagnon3, ymd(2015, 3, 20), ymd(2018, 6, 15), UnionEndReason::Separation);
    // 4. Un peu sous le plafond d'un ménage : réversion réduite, à titre définitif.
    const PersonId mari4 = retraite_decede(pop, ymd(2019, 5, 10));
    const PersonId reduite = personne(pop, {.naissance = ymd(1955, 1, 10)});
    veuvage(pop, reduite, mari4, ymd(1985, 6, 1));
    const PersonId compagnon4 = personne(pop, {.naissance = ymd(1965, 1, 10),
                                               .emploi_du = ymd(1985, 1, 1),
                                               .salaire = Cents{3'100'000},
                                               .sexe = Sex::Male});
    add_union(pop, reduite, compagnon4, ymd(2019, 5, 15), std::nullopt, UnionEndReason::Ongoing);
    pop = rejouer(std::move(pop));

    const auto r1 = droit(pop, salariee, mari1);
    REQUIRE(r1.has_value());
    CHECK(pop.get<droits_reversion::DateEffet>()[*r1] == ymd(2018, 1, 1));
    // Elle a cotisé et n'a pas demandé sa pension : la réversion reste révisable.
    CHECK(pop.get<droits_reversion::Etat>()[*r1] == EtatDroitReversion::Revisable);

    const auto r2 = droit(pop, remise, mari2);
    REQUIRE(r2.has_value());
    CHECK(pop.get<droits_reversion::Etat>()[*r2] == EtatDroitReversion::EnAttente);

    const auto r3 = droit(pop, separee, mari3);
    REQUIRE(r3.has_value());
    CHECK(pop.get<droits_reversion::DateEffet>()[*r3] == ymd(2019, 1, 1));

    // Plafond trimestriel d'un ménage : 1,6 × 520 × 10,15 = 8 444,80 € (les barèmes de
    // test, stables avant 2021, donnent à 2019 le SMIC de 2020). Salaire de mars à mai :
    // 92 jours sur 365. La réversion mensuelle est le tiers de l'écart.
    const auto r4 = droit(pop, reduite, mari4);
    REQUIRE(r4.has_value());
    CHECK(pop.get<droits_reversion::Etat>()[*r4] == EtatDroitReversion::DefinitiveReduite);
    std::optional<Cents> salaire_2019;
    for (const DroitsRgId r : pop.table<DroitsRg>().row_ids()) {
        if (pop.get<droits_rg::Person>()[r] == compagnon4 && pop.get<droits_rg::Year>()[r] == 2019y) {
            salaire_2019 = pop.get<droits_rg::SalairePorteAuCompte>()[r];
        }
    }
    REQUIRE(salaire_2019.has_value());
    const Cents attendu{(844'480 - salaire_2019->value() * 92 / 365) / 3};
    const Cents obtenu = pop.get<pensions::AmountAtStart>()[pension(pop, reduite, mari4)];
    INFO("salaire " << salaire_2019->value() << ", attendu " << attendu.value() << ", obtenu " << obtenu.value());
    CHECK(attendu > Cents{0});
    CHECK(attendu < taux_54(assiette(pop, pension(pop, mari4, mari4))));
    CHECK(proches(obtenu, attendu, 2));
}

namespace {

/// Veuve deux fois, le 10/3/2015 puis le 10/5/2017 : deux réversions du même bénéficiaire.
/// Le second mari gagnait la moitié du premier.
struct VeuveDeuxFois {
    PersonId veuve;
    PersonId premier;
    PersonId second;
};

VeuveDeuxFois veuve_deux_fois(Population& pop, const Vie& vie, Cents salaire_du_premier) {
    const auto mari = [&](Date deces, Cents salaire) {
        return personne(pop, {.naissance = ymd(1945, 6, 15),
                              .deces = deces,
                              .emploi_du = ymd(1965, 7, 1),
                              .emploi_au = ymd(2008, 7, 1),
                              .retraite = true,
                              .salaire = salaire,
                              .sexe = Sex::Male});
    };
    VeuveDeuxFois v{.veuve = PersonId::invalid(),
                    .premier = mari(ymd(2015, 3, 10), salaire_du_premier),
                    .second = mari(ymd(2017, 5, 10), Cents{salaire_du_premier.value() / 2})};
    v.veuve = personne(pop, vie);
    veuvage(pop, v.veuve, v.premier, ymd(1985, 6, 1));
    veuvage(pop, v.veuve, v.second, ymd(2015, 6, 1));
    return v;
}

/// Backend Catala qui compte les lignes de réversion calculées.
struct CompteurDeReversions : legislation::CatalaBackend {
    using CatalaBackend::CatalaBackend;
    inline static std::atomic<std::size_t> lignes{0};

    [[nodiscard]] legislation::BatchResult reversion_rg(const legislation::ReversionRgIn& in,
                                                        const legislation::ReversionRgOut& out) const {
        lignes += in.person.size();
        return CatalaBackend::reversion_rg(in, out);
    }
};

}  // namespace

TEST_CASE("réversion simulée : deux défunts, deux réductions séparées", "[fast][legislation][reversion]") {
    // Salariée de 60 ans, sans pension : ses réversions restent révisables. Au 1/1/2020,
    // ses salaires d'octobre à décembre (92 jours sur 365), réduits de 30 %, et ses deux
    // réversions dépassent le plafond trimestriel d'une personne seule, 520 × 10,15 =
    // 5 278 €. La réversion d'un autre défunt est exclue des ressources (circulaire CNAV
    // n° 2006-37, § 32) : chacune est comparée seule au plafond, la première est réduite à ce
    // qu'il laisse, la seconde aussi si elle le dépasse, et leur total peut le dépasser.
    Population pop{2020y};
    const auto [veuve, premier, second] = veuve_deux_fois(
        pop, {.naissance = ymd(1959, 1, 10), .emploi_du = ymd(1985, 1, 1)}, Cents{3'000'000});
    pop = rejouer(std::move(pop));

    const auto r1 = droit(pop, veuve, premier);
    const auto r2 = droit(pop, veuve, second);
    REQUIRE(r1.has_value());
    REQUIRE(r2.has_value());
    CHECK(pop.get<droits_reversion::Etat>()[*r1] == EtatDroitReversion::Revisable);
    CHECK(pop.get<droits_reversion::Etat>()[*r2] == EtatDroitReversion::Revisable);
    std::optional<Cents> salaire_2019;
    for (const DroitsRgId r : pop.table<DroitsRg>().row_ids()) {
        if (pop.get<droits_rg::Person>()[r] == veuve && pop.get<droits_rg::Year>()[r] == 2019y) {
            salaire_2019 = pop.get<droits_rg::SalairePorteAuCompte>()[r];
        }
    }
    REQUIRE(salaire_2019.has_value());
    const Cents attendu{(527'800 - salaire_2019->value() * 92 / 365 * 7 / 10) / 3};
    const Cents m1 = pop.get<pensions::BaseAmount>()[pension(pop, veuve, premier)];
    const Cents m2 = pop.get<pensions::BaseAmount>()[pension(pop, veuve, second)];
    const Cents entiere1 = taux_54(assiette(pop, *r1));
    const Cents entiere2 = taux_54(assiette(pop, *r2));
    INFO("attendu " << attendu.value() << ", obtenu " << m1.value() << " + " << m2.value() << ", entières "
                    << entiere1.value() << " et " << entiere2.value());
    CHECK(attendu < entiere1);
    CHECK(proches(m1, attendu, 2));
    CHECK(proches(m2, std::min(attendu, entiere2), 2));
    CHECK(m1 + m2 > attendu + Cents{1'000});
}

TEST_CASE("réversion simulée : majoration de deux réversions définitives, sans calcul inutile",
          "[fast][legislation][reversion]") {
    // 68 ans et sans droit propre au 1/1/2020 : réversions entières et définitives. Avec celles de
    // l'Agirc-Arrco, aux montants d'octobre à décembre 2019 (R. 353-12), et la majoration de
    // 11,1 %, leur total dépasserait 2 613,81 € par trimestre (barème de 2020) ; la majoration
    // comble donc l'écart, sans plus (L. 353-6).
    const auto rejouee = [](Year observation, bool remariage = false) {
        Population p{observation};
        const VeuveDeuxFois v = veuve_deux_fois(p, {.naissance = ymd(1952, 1, 10)}, Cents{1'800'000});
        if (remariage) {
            const PersonId autre = add_person(p, p.get<persons::Household>()[v.veuve], ymd(1950, 3, 10));
            add_union(p, v.veuve, autre, ymd(2019, 6, 1), std::nullopt, UnionEndReason::Ongoing, ymd(2019, 6, 1));
        }
        return std::pair{rejouer(std::move(p)), v};
    };
    auto [pop, qui] = rejouee(2020y);
    const auto [veuve, premier, second] = qui;
    const Population en_2019 = rejouee(2019y).first;
    Cents complementaires{0};
    for (const PensionId r : en_2019.table<Pensions>().row_ids()) {
        if (en_2019.get<pensions::Regime>()[r] == Regime::AgircArrco &&
            en_2019.get<pensions::Kind>()[r] == PensionKind::Reversion) {
            complementaires += en_2019.get<pensions::MonthlyAmount>()[r];
        }
    }
    CHECK(complementaires > Cents{0});
    const Cents reste = Cents{261'381} - complementaires * std::int64_t{3};

    const PensionId p1 = pension(pop, veuve, premier);
    const PensionId p2 = pension(pop, veuve, second);
    const Cents base = pop.get<pensions::BaseAmount>()[p1] + pop.get<pensions::BaseAmount>()[p2];
    const Cents total = pop.get<pensions::MonthlyAmount>()[p1] + pop.get<pensions::MonthlyAmount>()[p2];
    INFO("sans majoration " << base.value() << ", avec " << total.value() << ", complémentaires "
                          << complementaires.value());
    CHECK(pop.get<droits_reversion::Etat>()[*droit(pop, veuve, premier)] == EtatDroitReversion::DefinitiveEntiere);
    CHECK(pop.get<droits_reversion::Etat>()[*droit(pop, veuve, second)] == EtatDroitReversion::DefinitiveEntiere);
    CHECK(base * std::int64_t{3} < reste);
    CHECK(base * std::int64_t{1111 * 3} > reste * std::int64_t{1000});
    CHECK(proches(total * std::int64_t{3}, reste, 6));
    // Remariée le 1/6/2019 : les réversions Agirc-Arrco sont éteintes, la majoration est entière.
    const Population remariee = rejouee(2020y, true).first;
    const Cents avec_majoration = remariee.get<pensions::MonthlyAmount>()[pension(remariee, veuve, premier)] +
                                  remariee.get<pensions::MonthlyAmount>()[pension(remariee, veuve, second)];
    CHECK(proches(avec_majoration * std::int64_t{1000}, base * std::int64_t{1111}, 2'000));

    // Une année de plus : chaque réversion est calculée une fois pour elle-même, puis une
    // fois pour la majoration. Le calcul de la réduction n'a pas lieu : elles sont définitives.
    const BasicTestLegislation<CompteurDeReversions> loi{};
    const EngineParams params = quiet_params();
    const AnnualScheduler scheduler = make_annual_scheduler(params, loi.context());
    CompteurDeReversions::lignes = 0;
    REQUIRE(simulate(pop, scheduler, SimulationOptions{.seed = rng::Seed{1}, .last_year = 2020y}).has_value());
    CHECK(CompteurDeReversions::lignes == 4);
    CHECK(legislation::audit_legislation(pop, reference_legislation()).empty());
}

TEST_CASE("réversion simulée : l'audit et les invariants détectent une ligne altérée", "[fast][legislation][reversion]") {
    Population pop{2020y};
    const PersonId mari = retraite_decede(pop, ymd(2016, 5, 10));
    const PersonId veuve = personne(pop, {.naissance = ymd(1955, 3, 20)});
    veuvage(pop, veuve, mari, ymd(1975, 6, 1));
    const PersonId tiers = personne(pop, {.naissance = ymd(1955, 3, 20)});
    pop = rejouer(std::move(pop));
    const DroitsReversionId r = *droit(pop, veuve, mari);
    const PensionId pn = pension(pop, veuve, mari);
    using legislation::AuditFinding;
    using legislation::AuditKind;
    const auto audit = [&](legislation::AuditScope scope = legislation::AuditScope::full()) {
        return legislation::audit_legislation(pop, reference_legislation(), scope);
    };
    const std::vector<AuditFinding> ecart{{AuditKind::ReversionMismatch, veuve, 2016y}};
    const Cents un{1};
    REQUIRE(audit().empty());

    SECTION("montant servi") {
        pop.get_mut<pensions::MonthlyAmount>()[pn] += un;
        CHECK(audit() == ecart);
        CHECK(audit(legislation::AuditScope::only(2016y)) == ecart);
        CHECK(audit(legislation::AuditScope::only(2017y)).empty());  // année d'un autre décès
    }
    SECTION("mensualités de l'année") {
        pop.get_mut<droits_reversion::ServiAnnee>()[r] += un;
        CHECK(audit() == ecart);
    }
    SECTION("montant du défunt") {
        pop.get_mut<droits_reversion::BaseAmount>()[r] -= un;
        CHECK(audit() == ecart);
    }
    SECTION("état") {
        pop.get_mut<droits_reversion::Etat>()[r] = EtatDroitReversion::Eteinte;
        CHECK(audit() == ecart);
    }
    SECTION("droit et pension d'une personne qui n'était pas mariée au défunt") {
        const DroitsReversionId faux = add_droits_reversion(pop, tiers, mari, ymd(2016, 6, 1));
        const PensionId fausse = add_reversion(pop, tiers, mari, ymd(2016, 6, 1), Cents{100});
        const auto trouve = audit();
        CHECK(std::ranges::find(trouve, AuditFinding{AuditKind::ReversionMismatch, tiers, 2016y}) != trouve.end());
        CHECK(validate(pop).empty());
        CHECK(validate_droits(pop) ==
              std::vector<Violation>{{InvariantId::DroitsReversionWithoutMarriage, faux}});
        // Date d'effet différente dans les deux tables : la pension et le droit sont signalés.
        pop.get_mut<droits_reversion::DateEffet>()[faux] = ymd(2016, 7, 1);
        CHECK(validate_droits(pop) ==
              std::vector<Violation>{{InvariantId::ReversionWithoutDroit, fausse},
                                     {InvariantId::DroitsReversionWithoutPension, faux},
                                     {InvariantId::DroitsReversionWithoutMarriage, faux}});
    }
    SECTION("réversion d'un bénéficiaire mineur") {
        const PersonId mineur = personne(pop, {.naissance = ymd(2000, 1, 1)});
        const PensionId trop_tot = add_reversion(pop, mineur, mari, ymd(2016, 6, 1), Cents{100});
        CHECK(validate(pop) == std::vector<Violation>{{InvariantId::PensionBeforeMinAge, trop_tot}});
    }
}

TEST_CASE("réversion simulée : aucun droit avant le rejeu", "[fast][legislation][reversion]") {
    Population pop{2020y};
    const PersonId mari = personne(pop, {.naissance = ymd(1945, 6, 15), .deces = ymd(2016, 5, 10), .sexe = Sex::Male});
    const PersonId veuve = personne(pop, {.naissance = ymd(1955, 3, 20)});
    veuvage(pop, veuve, mari, ymd(1975, 6, 1));
    const DroitsReversionId r = add_droits_reversion(pop, veuve, mari);
    CHECK(validate(PopulationBeforeReplay{std::move(pop)}) == std::vector<Violation>{{InvariantId::DroitsReversionBeforeReplay, r}});
}

TEST_CASE("réversion simulée : une réforme de l'âge s'arrête au premier degré du lien, l'ASPA au second",
          "[fast][legislation][reversion][paired]") {
    // Âge d'ouverture + 1 an pour les générations 1965 et suivantes. Histoire écrite
    // jusqu'en 2036 et rejouée sous les deux droits, mêmes dates de départ : la réforme
    // ne change que des montants (un an de surcote de moins). Salaires choisis pour que
    // les ressources des ménages restent près du plafond.
    legislation::ReformeRg reforme;
    reforme.decalage_age_ouverture_droits = months{12};
    reforme.decalage_aod_nes_a_partir_du = ymd(1965, 1, 1);
    reforme.decalage_aod_effet_a_partir_du = ymd(2028, 1, 1);

    Population pop{2036y};
    // Né en 1965, retraité à 65 ans avec surcote : seule génération visée.
    const auto vise = [&](std::optional<Date> deces, Sex sexe) {
        return personne(pop, {.naissance = ymd(1965, 2, 3),
                              .deces = deces,
                              .emploi_du = ymd(1985, 1, 1),
                              .emploi_au = ymd(2031, 1, 1),
                              .retraite = true,
                              .salaire = Cents{2'600'000},
                              .sexe = sexe});
    };
    // Né en 1953 : non visé.
    const auto ancien = [&](Date deces, Sex sexe = Sex::Male, Date retraite = ymd(2018, 1, 1)) {
        return personne(pop, {.naissance = ymd(1953, 2, 3),
                              .deces = deces,
                              .emploi_du = ymd(1973, 1, 1),
                              .emploi_au = retraite,
                              .retraite = true,
                              .salaire = Cents{2'600'000},
                              .sexe = sexe});
    };
    const auto sans_carriere = [&](int annee) { return personne(pop, {.naissance = ymd(annee, 8, 10)}); };

    // 1. Deux ayants droit d'un assuré visé : tous deux liés, tous deux touchés.
    const PersonId assure = vise(ymd(2033, 5, 10), Sex::Male);
    const PersonId divorcee = sans_carriere(1964);
    const PersonId veuve = sans_carriere(1963);
    add_union(pop, divorcee, assure, ymd(1990, 1, 1), ymd(2005, 1, 1), UnionEndReason::Separation, ymd(1990, 1, 1));
    veuvage(pop, veuve, assure, ymd(2008, 1, 1));
    // 2. Second degré : le compagnon de la divorcée, dont l'ex-épouse meurt à son tour.
    //    Sa pension et cette réversion (toutes deux relevées par une longue surcote)
    //    dépassent le plafond du ménage : la réversion est réduite, donc sensible à toute
    //    ressource de plus. La réversion de sa compagne, déjà servie, n'en est pas une.
    const PersonId epouse = ancien(ymd(2034, 6, 10), Sex::Female, ymd(2024, 1, 1));
    const PersonId compagnon = personne(pop, {.naissance = ymd(1960, 2, 3),
                                              .emploi_du = ymd(1980, 1, 1),
                                              .emploi_au = ymd(2031, 1, 1),
                                              .retraite = true,
                                              .salaire = Cents{2'950'000},
                                              .sexe = Sex::Male});
    add_union(pop, compagnon, epouse, ymd(1985, 1, 1), ymd(2004, 1, 1), UnionEndReason::Separation, ymd(1985, 1, 1));
    add_union(pop, divorcee, compagnon, ymd(2006, 1, 1), std::nullopt, UnionEndReason::Ongoing);
    // 3. Ressources du ménage : l'ex-épouse d'un assuré non visé vit avec une personne
    //    visée, dont la pension réduit sa réversion.
    const PersonId defunt = ancien(ymd(2031, 8, 10));
    const PersonId partenaire = vise(std::nullopt, Sex::Male);
    const PersonId remise = personne(pop, {.naissance = ymd(1960, 8, 10),
                                           .emploi_du = ymd(1980, 1, 1),
                                           .emploi_au = ymd(2026, 1, 1),
                                           .retraite = true,
                                           .salaire = Cents{800'000}});
    add_union(pop, remise, defunt, ymd(1985, 1, 1), ymd(2015, 1, 1), UnionEndReason::Separation, ymd(1985, 1, 1));
    add_union(pop, remise, partenaire, ymd(2016, 1, 1), std::nullopt, UnionEndReason::Ongoing);
    // 4. La même, séparée de la personne visée avant le décès : ni liée, ni touchée.
    const PersonId defunt4 = ancien(ymd(2031, 8, 10));
    const PersonId ex_partenaire = vise(std::nullopt, Sex::Male);
    const PersonId separee = sans_carriere(1960);
    add_union(pop, separee, ex_partenaire, ymd(1985, 1, 1), ymd(1995, 1, 1), UnionEndReason::Separation, std::nullopt);
    veuvage(pop, separee, defunt4, ymd(1996, 1, 1));
    // 5. Deux ayants droit d'un assuré non visé, dont l'une est visée : la part de l'autre
    //    ne dépend pas d'elle, même quand sa mort la lui reporte.
    const PersonId defunt5 = ancien(ymd(2031, 8, 10));
    const PersonId premiere = sans_carriere(1958);
    const PersonId seconde = vise(ymd(2034, 3, 3), Sex::Female);
    add_union(pop, premiere, defunt5, ymd(1980, 1, 1), ymd(1995, 1, 1), UnionEndReason::Separation, ymd(1980, 1, 1));
    veuvage(pop, seconde, defunt5, ymd(1996, 1, 1));
    // 6. Union formée après le décès : veuve d'un assuré non visé, encore en emploi, donc
    //    à la réversion révisable, qui se met en couple avec une personne visée.
    const PersonId defunt6 = ancien(ymd(2031, 8, 10));
    const PersonId nouveau = vise(std::nullopt, Sex::Male);
    const PersonId remariee = personne(pop, {.naissance = ymd(1964, 8, 10),
                                             .emploi_du = ymd(1984, 1, 1),
                                             .emploi_au = ymd(2035, 1, 1),
                                             .retraite = true,
                                             .salaire = Cents{800'000}});
    veuvage(pop, remariee, defunt6, ymd(1990, 1, 1));
    add_union(pop, remariee, nouveau, ymd(2033, 2, 1), std::nullopt, UnionEndReason::Ongoing);
    // 7. Second degré par l'ASPA : l'allocataire, sans pension, vit avec la veuve d'un
    //    assuré visé. La réversion de sa compagne dépend de l'assuré, et son allocation, de
    //    cette réversion. Aucun des deux n'est visé.
    const PersonId assure7 = vise(ymd(2033, 5, 10), Sex::Male);
    const PersonId veuve7 = sans_carriere(1964);
    const PersonId allocataire = sans_carriere(1958);
    veuvage(pop, veuve7, assure7, ymd(1995, 1, 1));
    add_union(pop, allocataire, veuve7, ymd(2034, 3, 1), std::nullopt, UnionEndReason::Ongoing);
    // 8. Le même lien, mais l'union est close avant la date d'effet de la réforme.
    const PersonId ancien_compagnon = sans_carriere(1950);
    add_union(pop, ancien_compagnon, divorcee, ymd(2005, 3, 1), ymd(2005, 11, 1), UnionEndReason::Separation);
    // 9. Compagnon d'une titulaire de réversion, trop jeune pour que son ASPA soit examinée
    //    (55 ans au dernier calcul) : voir plus bas, réforme de la réversion.
    const PersonId jeune = sans_carriere(1980);
    add_union(pop, jeune, veuve, ymd(2034, 3, 1), std::nullopt, UnionEndReason::Ongoing);

    const BasicTestLegislation<legislation::CatalaBackend> loi{reforme};
    const Population ref = rejouer(pop);
    const Population ref_reforme = rejouer(pop, loi.context());
    const output::PairingSpec spec{2036y, 2036y, output::reform_scope({}, {.rg = reforme}), reference_legislation().indices};
    const output::PensionCumul cumul{*reference_legislation().indices};
    const auto ecarts = output::pair_individuals(ref, ref_reforme, cumul, cumul, {}, spec);
    REQUIRE(ecarts.has_value());
    const auto a = person_records(ref);
    const auto b = person_records(ref_reforme);
    const auto lien = [&](PersonId p) {
        const auto it = std::ranges::find(*ecarts, p, &output::PairedPerson::person);
        REQUIRE(it != ecarts->end());
        CHECK_FALSE(it->concerned);
        return it->link;
    };
    using enum output::Link;
    const auto touche = [&](PersonId p) { return a[p.value()] != b[p.value()]; };

    CHECK(touche(partenaire));  // la réforme change bien les pensions visées
    CHECK((lien(divorcee) == Reversion && touche(divorcee)));
    const auto servie = [&](const Population& q) { return q.get<pensions::MonthlyAmount>()[pension(q, divorcee, assure)]; };
    CHECK(servie(ref) > servie(ref_reforme));  // sa réversion est servie, et change
    CHECK(servie(ref_reforme) > Cents{0});
    CHECK((lien(veuve) == Reversion && touche(veuve)));
    CHECK((lien(remise) == Reversion && touche(remise)));
    // La réversion de sa compagne change : son ASPA pourrait en dépendre, pas sa réversion.
    // Ses ressources sont trop élevées pour une allocation : rien ne change pour lui.
    CHECK(lien(compagnon) == Aspa);
    CHECK_FALSE(touche(compagnon));
    const Cents reduite = ref.get<pensions::BaseAmount>()[pension(ref, compagnon, epouse)];
    CHECK(reduite > Cents{0});  // sensible aux ressources : ni nulle, ni entière
    CHECK(reduite < taux_54(assiette(ref, *droit(ref, compagnon, epouse))));
    CHECK(lien(separee) == None);
    CHECK_FALSE(touche(separee));
    CHECK(lien(premiere) == None);
    CHECK_FALSE(touche(premiere));
    CHECK((lien(remariee) == Reversion && touche(remariee)));
    const Cents reduite6 = ref.get<pensions::BaseAmount>()[pension(ref, remariee, defunt6)];
    CHECK(reduite6 > Cents{0});  // réduite par la pension du nouveau partenaire
    CHECK(reduite6 < taux_54(assiette(ref, *droit(ref, remariee, defunt6))));

    CHECK((lien(veuve7) == Reversion && touche(veuve7)));
    CHECK((lien(allocataire) == Aspa && touche(allocataire)));
    PersonRecord sans_aspa = a[allocataire.value()];
    REQUIRE(sans_aspa.allocations.size() == 1);
    REQUIRE(b[allocataire.value()].allocations.size() == 1);
    // Plafond du couple moins la réversion : plus elle est faible, plus l'allocation est forte.
    CHECK(std::get<2>(b[allocataire.value()].allocations[0]) > std::get<2>(sans_aspa.allocations[0]));
    sans_aspa.allocations = b[allocataire.value()].allocations;
    CHECK(sans_aspa == b[allocataire.value()]);  // rien d'autre ne change
    const auto ecart = std::ranges::find(*ecarts, allocataire, &output::PairedPerson::person);
    CHECK(ecart->divergence_kind == output::DivergenceKind::LegislationOnly);
    CHECK(ecart->divergence == ymd(2036, 1, 1));  // seul calcul du rejeu
    CHECK(lien(ancien_compagnon) == None);
    CHECK_FALSE(touche(ancien_compagnon));

    // Même population, champ d'une réforme de la réversion : les titulaires sont concernés,
    // et lient leur partenaire par l'ASPA, s'il est en âge d'être examiné.
    legislation::ReformeRg plafond;
    plafond.plafond_ressources_reversion = legislation::PlafondRessources::Supprime;
    plafond.reversion_effet_a_partir_du = ymd(2028, 1, 1);
    const output::PairingSpec spec_plafond{2020y, 2036y, output::reform_scope({}, {.rg = plafond}), reference_legislation().indices};
    const auto champ = output::pair_individuals(ref, ref, cumul, cumul, {}, spec_plafond);
    REQUIRE(champ.has_value());
    const auto place = [&](PersonId p) {
        const auto it = std::ranges::find(*champ, p, &output::PairedPerson::person);
        REQUIRE(it != champ->end());
        return std::pair{it->concerned, it->link};
    };
    CHECK(place(veuve7) == std::pair{true, None});
    CHECK(place(allocataire) == std::pair{false, Aspa});
    CHECK(place(veuve) == std::pair{true, None});
    CHECK(place(jeune) == std::pair{false, None});
    // Le défunt vivait encore en couple après 2028 : sa veuve n'avait pas de réversion.
    CHECK(place(assure7) == std::pair{false, None});
}

TEST_CASE("réversion simulée : champ de la fin du plafond, au jour près", "[fast][legislation][reversion][paired]") {
    // Plafond supprimé pour les réversions prenant effet à compter du 1/1/2028. Des veuves
    // au salaire trop élevé, rejetées chaque année dans la référence, ne diffèrent que par
    // la date de leur décès.
    legislation::ReformeRg reforme;
    reforme.plafond_ressources_reversion = legislation::PlafondRessources::Supprime;
    reforme.reversion_effet_a_partir_du = ymd(2028, 1, 1);

    Population pop{2030y};
    const auto veuve_salariee = [&](std::optional<Date> deces) {
        const PersonId mari = retraite_decede(pop, ymd(2020, 5, 10));
        const PersonId p = personne(
            pop, {.naissance = ymd(1963, 1, 10), .deces = deces, .emploi_du = ymd(1985, 1, 1), .salaire = Cents{4'000'000}});
        veuvage(pop, p, mari, ymd(1985, 6, 1));
        return p;
    };
    const PersonId vivante = veuve_salariee(std::nullopt);
    const PersonId morte_la_veille = veuve_salariee(ymd(2027, 12, 31));
    const PersonId morte_le_jour = veuve_salariee(ymd(2028, 1, 1));  // vivante ce jour-là pour la législation
    // Réversion ouverte avant 2028 : le plafond lui reste applicable.
    const PersonId mari = retraite_decede(pop, ymd(2026, 5, 10));
    const PersonId ouverte = personne(pop, {.naissance = ymd(1960, 1, 10)});
    veuvage(pop, ouverte, mari, ymd(1985, 6, 1));

    const BasicTestLegislation<legislation::CatalaBackend> loi{reforme};
    const Population ref = rejouer(pop);
    const Population sans_plafond = rejouer(pop, loi.context());
    const output::PairingSpec spec{2020y, 2030y, output::reform_scope({}, {.rg = reforme}), reference_legislation().indices};
    const output::PensionCumul cumul{*reference_legislation().indices};
    const auto ecarts = output::pair_individuals(ref, sans_plafond, cumul, cumul, {}, spec);
    REQUIRE(ecarts.has_value());
    const auto a = person_records(ref);
    const auto b = person_records(sans_plafond);
    const auto verifier = [&](PersonId p, bool attendu) {
        const auto it = std::ranges::find(*ecarts, p, &output::PairedPerson::person);
        REQUIRE(it != ecarts->end());
        INFO("personne " << p.value());
        CHECK_FALSE(it->linked());
        CHECK(it->concerned == attendu);
        CHECK((a[p.value()] != b[p.value()]) == attendu);
    };
    verifier(vivante, true);
    verifier(morte_le_jour, true);
    verifier(morte_la_veille, false);
    verifier(ouverte, false);
}
