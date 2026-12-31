// Marges et calage de la population de départ (calibration/calage.hpp ; J5, tâche 9). Marges retenues :
// docs/sources-J5.md, § 12.

#include "support/engine_support.hpp"
#include "support/population_equal.hpp"
#include "support/population_gen.hpp"
#include "support/test_scale.hpp"

#include "microsim/calendar.hpp"
#include "microsim/calibration/calage.hpp"
#include "microsim/calibration/moments.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/population/demographie.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/synthetic.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <map>
#include <numeric>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;
using Catch::Approx;

constexpr rng::Seed kSeed{20201};
constexpr std::array kToutes{FamilleMarges::Population, FamilleMarges::SituationConjugale, FamilleMarges::Durees,
                             FamilleMarges::Pensions};

std::vector<Moment> cibles() {
    std::vector<Moment> out;
    for (const char* f : {"population_insee.csv", "moments.csv"}) {
        auto m = charger_moments(std::filesystem::path{MICROSIM_PARAMS_DIR} / "cibles" / f);
        REQUIRE(m.has_value());
        std::ranges::move(*m, std::back_inserter(out));
    }
    return out;
}

std::vector<Marge> marges(const std::vector<Moment>& c, std::span<const FamilleMarges> familles = kToutes) {
    auto m = marges_de_calage(c, familles, 2020y);
    if (!m) {
        FAIL(m.error());
    }
    return std::move(*m);
}

const legislation::ContexteRg& native() {
    static const NativeTestLegislation l;
    return l.context();
}

PopulationPasseRejoue passe(std::uint32_t households, const EngineParams& params = {},
                            const SituationConjugale& situation = {}) {
    SyntheticParams sp;
    sp.households = households;
    sp.situation = situation;
    auto g = generate_synthetic_population(kSeed, sp, params);
    REQUIRE(g.has_value());
    auto r = rejouer_passe(std::move(*g), native(), params, kSeed, rng::Replication{0});
    REQUIRE(r.has_value());
    return std::move(*r);
}

std::size_t vivantes(const Population& pop) {
    return static_cast<std::size_t>(
        std::ranges::count_if(pop.get<persons::DeathDate>(), [](const auto& d) { return !d; }));
}

/// Deux marges qu'une petite population peut tenir : plus d'hommes de 60 à 69 ans, pensions plus fortes.
std::vector<Marge> deux_marges(const Population& pop) {
    double hommes = 0.0;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const int age = age_on(pop.get<persons::BirthDate>()[p], pop.as_of());
        hommes += !pop.get<persons::DeathDate>()[p] && pop.get<persons::Sex>()[p] == Sex::Male && age >= 60 && age < 70;
    }
    const double part = 100'000.0 * hommes / static_cast<double>(vivantes(pop));
    return {Marge{.mesure = MesureMarge::Effectif, .sexe = Sex::Male, .de = 60, .a = 69, .cible = 1.2 * part, .tolerance = 1.0},
            Marge{.mesure = MesureMarge::PensionMoyenne, .sexe = Sex::Male, .cible = 1900.0, .tolerance = 10.0}};
}

}  // namespace

TEST_CASE("marges : seules les cibles permises, à T0, sont lues", "[fast][calibration]") {
    const std::vector<Moment> c = cibles();
    const std::vector<Marge> m = marges(c);
    std::map<MesureMarge, std::size_t> n;
    for (const Marge& x : m) {
        ++n[x.mesure];
        CHECK(x.tolerance > 0.0);
    }
    CHECK(n[MesureMarge::Effectif] == 40);  // vingt tranches d'âge, deux sexes
    CHECK(n[MesureMarge::Maries] == 6);
    CHECK(n[MesureMarge::Veufs] == 6);
    CHECK(n[MesureMarge::TrimestresValides] == 8);  // quatre par sexe
    CHECK(n[MesureMarge::PensionMoyenne] == 2);
    CHECK(n[MesureMarge::PensionMediane] == 1);  // hommes seulement
    CHECK(n[MesureMarge::PartReversion] == 2);

    // Une cible d'un autre usage, ou absente, ou d'une valeur différente : les marges n'en savent rien.
    const auto noms_et_cibles = [](const std::vector<Marge>& v) {
        std::vector<std::pair<std::string, double>> out;
        for (const Marge& x : v) {
            out.emplace_back(x.nom(), x.cible);
        }
        return out;
    };
    const auto interdite = [](const Moment& x) {
        return x.usage != UsageMoment::Entree && x.usage != UsageMoment::CalagePopulation;
    };
    REQUIRE(std::ranges::count_if(c, interdite) > 100);
    std::vector<Moment> sans = c;
    std::erase_if(sans, interdite);
    CHECK(noms_et_cibles(marges(sans)) == noms_et_cibles(m));
    std::vector<Moment> deguisees = c;
    for (Moment& x : deguisees) {
        if (x.usage == UsageMoment::CalagePopulation) {
            x.usage = UsageMoment::Validation;
        }
    }
    CHECK_FALSE(marges_de_calage(deguisees, kToutes, 2020y).has_value());
}

TEST_CASE("marges : unités, tranches et générations", "[fast][calibration]") {
    const std::vector<Moment> c = cibles();
    // Population : des parts, dont la somme fait 100 000 ; la tolérance publiée de 1 % suit.
    double total = 0.0;
    const std::array population{FamilleMarges::Population};
    for (const Marge& m : marges(c, population)) {
        total += m.cible;
        CHECK(m.tolerance == Approx(0.01 * m.cible).epsilon(1e-3));
    }
    CHECK(total == Approx(100'000.0));

    // Durées : le cumul le plus long de chaque génération publiée, par sexe ; huit générations par marge, sans trou.
    const std::array durees{FamilleMarges::Durees};
    const std::vector<Marge> d = marges(c, durees);
    REQUIRE(d.size() == 8);
    CHECK(d.front().nom() == "trimestres_valides_hommes_nes_1954_1961_50_ans");
    CHECK(d.front().cible == Approx(106.3));
    CHECK(d[3].nom() == "trimestres_valides_hommes_nes_1978_1985_30_ans");
    CHECK(d[4].nom() == "trimestres_valides_femmes_nes_1954_1961_50_ans");
    CHECK(d[4].cible == Approx(98.3));
    CHECK(d.back().nom() == "trimestres_valides_femmes_nes_1978_1985_30_ans");
    for (std::size_t i = 1; i < d.size(); ++i) {
        CHECK(d[i].de == (i == 4 ? d.front().de : d[i - 1].a + 1));
    }

    const std::array pensions{FamilleMarges::Pensions};
    CHECK(marges(c, pensions).front().cible == Approx(1957.0));  // euros par mois, hommes

    // Cible absente : la famille est refusée, et la cible nommée.
    std::vector<Moment> sans = c;
    std::erase_if(sans, [](const Moment& x) { return x.nom == "part_veufs" && x.sexe == Sex::Female; });
    const std::array conjugale{FamilleMarges::SituationConjugale};
    const auto refusee = marges_de_calage(sans, conjugale, 2020y);
    REQUIRE_FALSE(refusee.has_value());
    CHECK(refusee.error().find("part_veufs") != std::string::npos);
    CHECK(refusee.error().find("femmes") != std::string::npos);
    // Un autre T0 n'a pas de cible.
    CHECK_FALSE(marges_de_calage(c, conjugale, 2021y).has_value());
}

TEST_CASE("calage : chaque mesure, à la main", "[fast][calibration]") {
    // Quatre hommes de 66 ans et deux femmes vivantes.
    Population pop{2020y};
    const auto jour = [](int y, unsigned m, unsigned d) -> Date { return sys_days{year{y} / month{m} / day{d}}; };
    const auto homme = [&] { return add_person(pop, add_household(pop), jour(1953, 6, 1), std::nullopt, Sex::Male); };
    const auto femme = [&](std::optional<Date> deces = std::nullopt) {
        return add_person(pop, add_household(pop), jour(1955, 6, 1), deces);
    };
    const PersonId marie = homme();
    const PersonId veuf = homme();
    const PersonId remis = homme();    // veuf, puis en union libre : ni marié, ni veuf
    const PersonId divorce = homme();
    const Date noces = jour(1980, 6, 1);
    add_union(pop, marie, femme(), noces, std::nullopt, UnionEndReason{}, noces);
    const PersonId defunte = femme(jour(2015, 3, 1));
    add_union(pop, veuf, defunte, noces, jour(2015, 3, 1), UnionEndReason::Widowhood, noces);
    add_union(pop, remis, femme(jour(2010, 3, 1)), noces, jour(2010, 3, 1), UnionEndReason::Widowhood, noces);
    add_union(pop, remis, femme(), jour(2012, 3, 1), std::nullopt, UnionEndReason{});
    add_union(pop, divorce, femme(jour(2018, 3, 1)), noces, jour(2000, 3, 1), UnionEndReason::Separation, noces);

    // Trois retraités : 1 500, 800 et 2 000 € de droit propre, et 300 € de réversion.
    add_pension(pop, marie, jour(2015, 7, 1), Cents{100'000});
    add_pension_agirc_arrco(pop, marie, jour(2015, 7, 1), CentiPoints{400'000}, Cents{50'000});
    add_pension(pop, veuf, jour(2015, 7, 1), Cents{80'000});
    add_reversion(pop, veuf, defunte, jour(2015, 4, 1), Cents{30'000});
    add_pension(pop, remis, jour(2015, 7, 1), Cents{200'000});

    // Trimestres validés jusqu'en 2003, l'année des 50 ans. Quatre par an au plus, tous régimes : 4 + 2 ;
    // 4 ; hors champ, sans droit avant 2018 ; 3 au titre des parents au foyer, ses autres droits viennent après.
    const Cents salaire{1'000'000};
    add_droits_rg(pop, marie, 2000y, salaire, Trimestres{3}, Trimestres{3});
    add_droits_rg(pop, marie, 2003y, salaire, Trimestres{2});
    add_droits_rg(pop, marie, 2004y, salaire, Trimestres{4});
    add_droits_rg(pop, veuf, 2003y, salaire, Trimestres{2});
    add_droits_fp(pop, veuf, 2003y, salaire, Jours{360});
    add_droits_rg(pop, remis, 2018y, salaire, Trimestres{4});
    add_droits_rg(pop, divorce, 2001y, Cents{0}, Trimestres{0}, Trimestres{0}, Trimestres{3});
    add_droits_rg(pop, divorce, 2010y, salaire, Trimestres{4});

    const auto mesure = [&](Marge m, double attendu) {
        // La cible est la valeur attendue : une mesure différente changerait `avant`.
        m.cible = attendu;
        m.tolerance = 1.0;
        CalageParams params;
        params.personnes = 600;
        params.rapport_min = 0.01;
        params.rapport_max = 100.0;
        const auto r = caler(PopulationPasseRejoue{pop}, std::vector{m}, params, kSeed, rng::Replication{0});
        INFO(m.nom());
        if (!r) {
            FAIL(r.error());
        }
        CHECK(r->rapport.marges.front().avant == Approx(attendu));
    };
    const Sex h = Sex::Male;
    mesure({.mesure = MesureMarge::Effectif, .sexe = h, .de = 65, .a = 69}, 100'000.0 * 4 / 6);
    mesure({.mesure = MesureMarge::Maries, .sexe = h, .de = 65, .a = 69}, 25.0);
    mesure({.mesure = MesureMarge::Veufs, .sexe = h, .de = 65, .a = 69}, 25.0);
    mesure({.mesure = MesureMarge::TrimestresValides, .sexe = h, .de = 1953, .a = 1953, .jusqu_a = 50}, 13.0 / 3);
    mesure({.mesure = MesureMarge::PensionMoyenne, .sexe = h}, 4300.0 / 3);
    mesure({.mesure = MesureMarge::PensionMediane, .sexe = h}, 1500.0);
    mesure({.mesure = MesureMarge::PartReversion, .sexe = h}, 100.0 * 300 / 4600);
}

TEST_CASE("calage : marges tenues, taille visée, compte rendu juste", "[fast][long][calibration][omp]") {
    PopulationPasseRejoue p = passe(300);
    const Population avant = p.population();
    const std::vector<Marge> m = deux_marges(avant);
    CalageParams params;
    params.personnes = 1'500;  // deux fois plus que la population générée environ
    const auto r = caler(std::move(p), m, params, kSeed, rng::Replication{0});
    if (!r) {
        FAIL(r.error());
    }
    const RapportCalage& c = r->rapport;
    CHECK(c.foyers == 300);
    CHECK(c.personnes_avant == vivantes(avant));
    CHECK(c.personnes_apres == vivantes(r->population.population()));
    // Le nombre de foyers est tenu à une unité près ; les personnes, à quelques foyers.
    CHECK(static_cast<double>(c.personnes_apres) == Approx(1'500.0).epsilon(0.03));
    CHECK(std::accumulate(c.foyers_par_copies.begin(), c.foyers_par_copies.end(), std::size_t{0}) == c.foyers);
    CHECK(c.rapport_min > params.rapport_min);
    CHECK(c.rapport_max < params.rapport_max);
    CHECK(c.foyers_efficaces < 300.0);
    CHECK(c.coefficient_variation > 0.0);
    REQUIRE(c.marges.size() == m.size());
    for (const MargeObtenue& o : c.marges) {
        INFO(o.marge.nom());
        CHECK(std::abs(o.avant - o.marge.cible) > o.marge.tolerance);
        CHECK(o.poids == Approx(o.marge.cible).epsilon(1e-6));
        CHECK(std::abs(o.copies - o.marge.cible) < std::abs(o.avant - o.marge.cible));
    }
    // Les invariants portent sur une population ouverte : entre les deux temps du rejeu, il reste les départs
    // planifiés de 2019.
    const auto ouverte = ouvrir_t0(PopulationPasseRejoue{r->population.population()}, native(), DepartureParams{}, kSeed,
                                   rng::Replication{0});
    REQUIRE(ouverte.has_value());
    CHECK(describe(validate(*ouverte)) == describe({}));
    CHECK(describe(validate_droits(*ouverte)) == describe({}));
}

TEST_CASE("calage : sans marge, la population ne change pas", "[fast][calibration][omp]") {
    PopulationPasseRejoue p = passe(60);
    const Population avant = p.population();
    const auto r = caler(std::move(p), {}, CalageParams{}, kSeed, rng::Replication{0});
    REQUIRE(r.has_value());
    CHECK(first_difference(avant, r->population.population()).empty());
    CHECK(r->rapport.coefficient_variation == Approx(0.0).margin(1e-6));
}

TEST_CASE("calage : une marge impossible arrête, et l'erreur la nomme", "[fast][calibration][omp]") {
    PopulationPasseRejoue p = passe(60);
    const auto essai = [&](const Marge& m) {
        const auto r = caler(PopulationPasseRejoue{p.population()}, std::vector{m}, CalageParams{}, kSeed, rng::Replication{0});
        REQUIRE_FALSE(r.has_value());
        return r.error();
    };
    // Personne n'a dix millions par mois ; personne n'a 115 ans ou plus.
    const std::string riche = essai({.mesure = MesureMarge::PensionMoyenne, .sexe = Sex::Male, .cible = 1e7, .tolerance = 1.0});
    CHECK(riche.find("pension_moyenne_hommes") != std::string::npos);
    CHECK(riche.find("hors d'atteinte") != std::string::npos);
    const std::string vieux = essai({.mesure = MesureMarge::Maries, .sexe = Sex::Female, .de = 115, .a = 120, .cible = 50.0, .tolerance = 1.0});
    CHECK(vieux.find("part_maries_femmes_115_120_ans") != std::string::npos);
}

TEST_CASE("calage : marges publiées tenues ; invariants et audit de chaque année après duplication",
          "[slow][calibration][omp]") {
    // Avec quelques centaines de foyers, les veufs de 65 à 69 ans manquent pour tenir les marges : la taille ne
    // descend pas à celle des autres tests sous sanitizers, l'horizon si.
    const std::uint32_t households = kSanitizedBuild ? 1'500 : 4'300;
    const Year fin = kSanitizedBuild ? 2022y : 2070y;
    const auto demographie = charger_demographie(std::filesystem::path{MICROSIM_PARAMS_DIR} / "demographie");
    REQUIRE(demographie.has_value());
    const EngineParams params = parametres_de_reference();
    PopulationPasseRejoue p = passe(households, params, demographie->situation);
    const std::vector<Marge> m = marges(cibles());
    auto r = caler(std::move(p), m, CalageParams{}, kSeed, rng::Replication{0});
    if (!r) {
        FAIL(r.error());
    }

    // Avec les poids, chaque marge est exacte, bien en deçà de sa tolérance. L'arrondi ajoute le bruit d'un
    // tirage : borné ici à quatre fois celui d'un sondage simple, foyer par foyer, d'une part.
    for (const MargeObtenue& o : r->rapport.marges) {
        INFO(o.marge.nom() << " : " << o.avant << ", " << o.poids << ", " << o.copies);
        if (o.marge.mesure == MesureMarge::PensionMediane) {
            CHECK(std::abs(o.poids - o.marge.cible) < 0.1 * o.marge.tolerance);  // une médiane saute d'un montant à l'autre
        } else {
            CHECK(o.poids == Approx(o.marge.cible).epsilon(1e-6));
        }
        if (o.marge.mesure == MesureMarge::Effectif) {
            const double n = static_cast<double>(r->rapport.personnes_apres);
            CHECK(std::abs(o.copies - o.marge.cible) < 4.0 * std::sqrt(o.marge.cible * 100'000.0 / n));
        }
    }

    // Recalcul indépendant sur la population dupliquée : ce que dit le compte rendu, elle l'a.
    const Population& calee = r->population.population();
    std::map<std::pair<Sex, int>, double> effectifs;
    std::vector<double> propre(calee.size<Persons>(), 0.0);
    std::vector<bool> retraite(calee.size<Persons>(), false);
    for (const PensionId x : calee.table<Pensions>().row_ids()) {
        const PensionKind k = calee.get<pensions::Kind>()[x];
        if (k == PensionKind::Reversion || k == PensionKind::ReversionNouvelle) {
            continue;
        }
        const std::size_t i = calee.get<pensions::Person>()[x].value();
        propre[i] += static_cast<double>(calee.get<pensions::MonthlyAmount>()[x].value()) / 100.0;
        retraite[i] = retraite[i] || (k == PensionKind::DroitPropre && calee.get<pensions::Capital>()[x] == Cents{0});
    }
    double somme = 0.0;
    double hommes = 0.0;
    for (const PersonId q : calee.table<Persons>().row_ids()) {
        if (calee.get<persons::DeathDate>()[q]) {
            continue;
        }
        const Sex s = calee.get<persons::Sex>()[q];
        effectifs[{s, std::min(age_on(calee.get<persons::BirthDate>()[q], calee.as_of()) / 5, 19)}] += 1.0;
        if (s == Sex::Male && retraite[q.value()]) {
            somme += propre[q.value()];
            hommes += 1.0;
        }
    }
    const double n = static_cast<double>(vivantes(calee));
    for (const MargeObtenue& o : r->rapport.marges) {
        INFO(o.marge.nom());
        if (o.marge.mesure == MesureMarge::Effectif) {
            CHECK(o.copies == Approx(100'000.0 * effectifs[{o.marge.sexe, o.marge.de / 5}] / n));
        }
        if (o.marge.mesure == MesureMarge::PensionMoyenne && o.marge.sexe == Sex::Male) {
            CHECK(o.copies == Approx(somme / hommes));
        }
    }

    auto ouverte = ouvrir_t0(std::move(r->population), native(), params.departure, kSeed, rng::Replication{0});
    REQUIRE(ouverte.has_value());
    Population pop = std::move(*ouverte);
    CHECK(describe(validate(pop)) == describe({}));
    CHECK(describe(validate_droits(pop)) == describe({}));
    const AnnualScheduler scheduler = make_annual_scheduler(params, native());
    for (Year y = 2020y; y <= fin; ++y) {
        INFO("année " << static_cast<int>(y));
        REQUIRE(simulate(pop, scheduler, SimulationOptions{.seed = kSeed, .last_year = y}).has_value());
        REQUIRE(describe(validate_droits(pop)) == describe({}));
        REQUIRE(legislation::audit_legislation(pop, native(), legislation::AuditScope::only(y)).empty());
    }
}
