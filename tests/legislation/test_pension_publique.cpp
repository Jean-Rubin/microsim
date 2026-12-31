// Pension publique dans la simulation (J4, tâche 6) : des carrières écrites à la main, rejouées
// puis simulées. La règle elle-même est dans test_liquidation_fp.cpp, le choix du départ dans
// tests/engine/test_departure.cpp, la date d'effet au régime général dans
// tests/engine/test_effet_rg.cpp.
//
// Barèmes de test avant 2020 : euros constants, donc un salaire porté au compte de 20 000 €
// donne un salaire annuel moyen de 20 000 €. Tous les agents relèvent du SRE, 25 % de primes :
// 24 000 € de salaire, 18 000 € de traitement.

#include "support/engine_support.hpp"
#include "support/essai_naif.hpp"
#include "support/population_gen.hpp"

#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/avpf.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/carriere_effective.hpp"
#include "microsim/legislation/fonction_publique.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"
#include "microsim/table/group_index.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <optional>
#include <span>
#include <tuple>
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
constexpr Cents kPrive{2'000'000};
constexpr Cents kPublic{2'400'000};

constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

const legislation::ContexteRg& etat() {
    static const legislation::ContexteRg ctx = [] {
        legislation::ContexteRg c = reference_legislation();
        c.parts_fp.sre.fill(Taux{100'000});
        return c;
    }();
    return ctx;
}

struct Periode {
    Date debut;
    Date fin;
    EpisodeState etat;
    Cents salaire{etat == EpisodeState::EmploymentPrivate ? kPrive : kPublic};
};

/// Carrière sans interruption, par défaut 20 000 € par an dans le privé et 24 000 € dans le public ;
/// retraite le lendemain si `retraite`, inactivité sinon.
PersonId carriere(Population& pop, Date naissance, const std::vector<Periode>& emplois, bool retraite = true,
                  std::optional<Date> deces = std::nullopt) {
    const PersonId p = add_person(pop, add_household(pop), naissance, deces);
    for (const Periode& e : emplois) {
        add_episode(pop, p, e.debut, e.fin, e.etat, e.salaire);
    }
    add_episode(pop, p, emplois.back().fin, deces, retraite ? EpisodeState::Retirement : EpisodeState::Inactivity,
                Cents{0});
    return p;
}

/// Tout est conforme : invariants, cohérence des droits, audit complet, aucun échec.
void controler(const Population& pop) {
    CHECK(describe(validate(pop)) == describe(std::vector<Violation>{}));
    CHECK(describe(validate_droits(pop)) == describe(std::vector<Violation>{}));
    CHECK(legislation::audit_legislation(pop, etat()).empty());
    CHECK(pop.size<LegislationLog>() == 0);
}

Population rejouer(Population pop) {
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, etat(), DepartureParams{}, rng::Seed{0},
                            rng::Replication{0});
    REQUIRE(r.has_value());
    controler(*r);
    return std::move(*r);
}

void simuler(Population& pop, Year last_year, const legislation::ContexteRg& ctx = etat()) {
    const EngineParams params = quiet_params();
    const AnnualScheduler scheduler = make_annual_scheduler(params, ctx);
    const auto r = simulate(pop, scheduler, SimulationOptions{.seed = kSeed, .last_year = last_year});
    INFO((r ? std::string{"ok"} : describe(r.error().violations)));
    REQUIRE(r.has_value());
}

std::optional<PensionId> pension(const Population& pop, PersonId p, Regime regime,
                                 PensionKind kind = PensionKind::DroitPropre) {
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Person>()[r] == p && pop.get<pensions::Regime>()[r] == regime &&
            pop.get<pensions::Kind>()[r] == kind) {
            return r;
        }
    }
    return std::nullopt;
}

/// Droits à réversion au régime général.
std::vector<DroitsReversionId> reversions_rg(const Population& pop) {
    std::vector<DroitsReversionId> out;
    for (const DroitsReversionId r : pop.table<DroitsReversion>().row_ids()) {
        if (pop.get<droits_reversion::Regime>()[r] == Regime::Rg) {
            out.push_back(r);
        }
    }
    return out;
}

/// Montant attendu, en euros, à un centime près (arrondis successifs).
bool vaut(Cents montant, double euros) {
    return std::abs(montant.value() - std::llround(euros * 100.0)) <= 1;
}

const Periode kPrive1976{ymd(1976, 1, 1), ymd(1990, 1, 1), EpisodeState::EmploymentPrivate};
const Date kDepart = ymd(2019, 7, 1);

}  // namespace

TEST_CASE("pension publique : polypensionné sédentaire, toutes les pensions le même jour", "[fast][legislation][fonction_publique]") {
    // Né le 15/6/1957, 62 ans au départ. Privé de 1976 à 1989 : 56 trimestres. Public du
    // 1/1/1990 au 30/6/2019 : 10 773 jours, soit 29,49 années de 365,25 jours, 118 trimestres
    // liquidables. Durée : 174, plus que les 166 requis dans les deux régimes : ni décote, ni
    // trimestre civil de surcote.
    //   Publique : 18 000 × 75 % × 118 / 166 / 12 = 799,699 €, portés au minimum garanti. Prix de
    //   test : 16 396,19 € en 2026 font 16 396,19 / 1,015^5 = 15 219,93 € jusqu'en 2020 ; 118
    //   trimestres de services : 57,5 % + 58 × 0,625 % = 93,75 %, soit 1 189,057 €, 389,358 € de plus.
    //   Régime général : 20 000 × 50 % × 56 / 166 / 12 = 281,124 €.
    Population pop{2020y};
    carriere(pop, ymd(1957, 6, 15), {kPrive1976, {ymd(1990, 1, 1), kDepart, EpisodeState::EmploymentFpSedentaire}});
    const Population r = rejouer(std::move(pop));
    // Avec les deux complémentaires, Agirc-Arrco et RAFP.
    REQUIRE(r.size<Pensions>() == 4);
    const PensionId sre = pension(r, kP, Regime::Sre).value();
    const PensionId rg = pension(r, kP, Regime::Rg).value();
    const PensionId aa = pension(r, kP, Regime::AgircArrco).value();
    for (const PensionId k : {sre, rg, aa, pension(r, kP, Regime::Rafp).value()}) {
        CHECK(r.get<pensions::Start>()[k] == kDepart);
    }
    CHECK(vaut(r.get<pensions::BaseAmount>()[sre], 799.699));
    CHECK(vaut(r.get<pensions::MonthlyAmount>()[sre], 1'189.057));
    CHECK(vaut(r.get<pensions::MinimumAmount>()[sre], 389.358));
    CHECK(r.get<pensions::BaseAmountTauxPlein>()[sre] == r.get<pensions::BaseAmount>()[sre]);
    CHECK(r.get<pensions::SurcoteAmount>()[sre] == Cents{0});
    CHECK(vaut(r.get<pensions::BaseAmount>()[rg], 281.124));
    // Des points pour les quatorze années du privé, pas une de plus.
    CHECK(r.size<DroitsAgircArrco>() == 14);
    CHECK(r.size<DroitsFp>() == 30);
}

TEST_CASE("pension publique : polypensionnée active, la seconde pension attend 67 ans",
          "[fast][legislation][fonction_publique][effet_rg]") {
    // Née le 15/6/1960, active, 59 ans au départ. Privé de 1980 à 1989 : 40 trimestres. Public :
    // 118. Il en manque 8 sur 166, moins que les 9 trimestres qui séparent des 61 ans 3 mois.
    //   Publique : 18 000 × 75 % × 118 / 166 × (1 − 8 × 1,25 %) / 12 = 719,729 €.
    //   Régime général : 67 ans le 15/6/2027.
    Population pop{2020y};
    carriere(pop, ymd(1960, 6, 15),
             {{ymd(1980, 1, 1), ymd(1990, 1, 1), EpisodeState::EmploymentPrivate},
              {ymd(1990, 1, 1), kDepart, EpisodeState::EmploymentFpActive}});
    Population r = rejouer(std::move(pop));
    REQUIRE(r.size<Pensions>() == 1);
    const PensionId sre = pension(r, kP, Regime::Sre).value();
    CHECK(vaut(r.get<pensions::BaseAmount>()[sre], 719.729));
    CHECK(vaut(r.get<pensions::BaseAmountTauxPlein>()[sre], 799.699));

    simuler(r, 2028y);
    controler(r);
    const PensionId rg = pension(r, kP, Regime::Rg).value();
    CHECK(r.get<pensions::Start>()[rg] == ymd(2027, 7, 1));
    CHECK(r.get<pensions::BaseAmount>()[rg] == r.get<pensions::BaseAmountTauxPlein>()[rg]);
    // Prix de test : + 1,5 % par an à partir de 2021. Pension publique revalorisée chaque 1er janvier.
    CHECK(std::abs(static_cast<double>(r.get<pensions::BaseAmount>()[sre].value()) - 71'972.9 * std::pow(1.015, 8)) <
          8.0);
}

TEST_CASE("pension publique : moins de deux ans de services, une seule pension de base",
          "[fast][legislation][fonction_publique]") {
    // Le polypensionné sédentaire, mais 546 jours de services seulement, en 2010 et 2011.
    // Services rétablis au régime général, sur leur traitement : 43,5 années à 20 000 € ou moins,
    // dont 25 au moins à 20 000 € : 20 000 × 50 % / 12 = 833,33 €, plus la surcote éventuelle.
    Population pop{2020y};
    carriere(pop, ymd(1957, 6, 15),
             {{ymd(1976, 1, 1), ymd(2010, 1, 1), EpisodeState::EmploymentPrivate},
              {ymd(2010, 1, 1), ymd(2011, 7, 1), EpisodeState::EmploymentFpSedentaire},
              {ymd(2011, 7, 1), kDepart, EpisodeState::EmploymentPrivate}});
    const Population r = rejouer(std::move(pop));
    // Une seule pension de base, l'Agirc-Arrco, et la RAFP : ses points ne sont pas rétablis.
    REQUIRE(r.size<Pensions>() == 3);
    CHECK(pension(r, kP, Regime::AgircArrco).has_value());
    CHECK(r.get<pensions::Start>()[pension(r, kP, Regime::Rafp).value()] == kDepart);
    const PensionId rg = pension(r, kP, Regime::Rg).value();
    CHECK(vaut(r.get<pensions::BaseAmount>()[rg], 833.333));
    CHECK(r.get<pensions::Start>()[rg] == kDepart);
    // L'Agirc-Arrco ne reprend pas les services rétablis (l'Ircantec, qui le fait, est absente :
    // EAD-040). 2011 a des points pour son second semestre, 2010 n'en a pas.
    CHECK(r.size<DroitsAgircArrco>() == 43);

    // 730 jours : pension publique. Un de moins : rétablissement.
    const auto deux_ans = [](Date fin) {
        Population q{2020y};
        carriere(q, ymd(1957, 6, 15),
                 {{ymd(1976, 1, 1), ymd(2009, 1, 1), EpisodeState::EmploymentPrivate},
                  {ymd(2009, 1, 1), fin, EpisodeState::EmploymentFpSedentaire},
                  {fin, kDepart, EpisodeState::EmploymentPrivate}});
        return pension(rejouer(std::move(q)), kP, Regime::Sre).has_value();
    };
    CHECK(deux_ans(ymd(2011, 1, 1)));
    CHECK_FALSE(deux_ans(ymd(2010, 12, 31)));
}

TEST_CASE("pension publique : quinze ans de services exigés avant 2011", "[fast][legislation][fonction_publique]") {
    // Né le 15/6/1945, 62 ans en 2007. Services depuis le 1/1/1993 : 5 478 jours au 31/12/2007.
    const auto regimes = [](Date debut, Date depart) {
        Population q{2020y};
        const PersonId p = carriere(q, ymd(1945, 6, 15),
                                    {{ymd(1965, 1, 1), debut, EpisodeState::EmploymentPrivate},
                                     {debut, depart, EpisodeState::EmploymentFpSedentaire}});
        const Population r = rejouer(std::move(q));
        const PensionId rg = pension(r, p, Regime::Rg).value();
        return std::pair{pension(r, p, Regime::Sre).has_value(), r.get<pensions::BaseAmount>()[rg]};
    };
    const auto [quinze_ans, rg_seul] = regimes(ymd(1993, 1, 1), ymd(2008, 1, 1));
    const auto [un_jour_de_moins, retabli] = regimes(ymd(1993, 1, 2), ymd(2008, 1, 1));
    const auto [en_2011, sans_retablissement] = regimes(ymd(1997, 1, 1), ymd(2011, 1, 1));
    CHECK(quinze_ans);
    CHECK_FALSE(un_jour_de_moins);
    CHECK(retabli > rg_seul);  // ses quinze ans de services sont au régime général
    CHECK(en_2011);
    CHECK(sans_retablissement < retabli);
}

TEST_CASE("pension publique : radié avant 2011 avec moins de quinze ans, pension au régime général",
          "[fast][legislation][fonction_publique]") {
    // Né le 15/6/1957, 62 ans au départ, le 1/7/2019 : la date d'effet ne choisit pas la durée exigée,
    // la fin du dernier emploi public le fait (EAD-076). Privé, public, puis privé de nouveau.
    using Emplois = std::vector<Periode>;
    const auto partir = [](Emplois publics) {
        Population q{2020y};
        Emplois tous;
        Date de = ymd(1976, 1, 1);
        for (const Periode& e : publics) {
            tous.push_back({de, e.debut, EpisodeState::EmploymentPrivate});
            tous.push_back(e);
            de = e.fin;
        }
        if (de < kDepart) {
            tous.push_back({de, kDepart, EpisodeState::EmploymentPrivate});
        }
        carriere(q, ymd(1957, 6, 15), tous);
        return rejouer(std::move(q));
    };
    const auto publique = [&](Emplois publics) { return pension(partir(std::move(publics)), kP, Regime::Sre).has_value(); };
    const auto sedentaire = [](Date de, Date a) { return Periode{de, a, EpisodeState::EmploymentFpSedentaire}; };

    // Onze ans de services moins un jour. Rétablis, ils complètent les 166 trimestres ; 32 années
    // pleines à 20 000 € : 20 000 × 50 % / 12 = 833,333 €. Ses points RAFP ne sont pas rétablis.
    const Population avant = partir({sedentaire(ymd(2000, 1, 1), ymd(2010, 12, 31))});
    CHECK_FALSE(pension(avant, kP, Regime::Sre).has_value());
    CHECK(vaut(avant.get<pensions::BaseAmount>()[pension(avant, kP, Regime::Rg).value()], 833.333));
    CHECK(avant.get<pensions::Start>()[pension(avant, kP, Regime::Rafp).value()] == kDepart);

    // Un jour de plus, radié le 1er janvier 2011 : 4 018 jours, 44 trimestres sur 166.
    //   Publique : 18 000 × 75 % × 44 / 166 / 12 = 298,193 €, portés au minimum garanti,
    //   15 219,93 × 44 / 166 / 12 = 336,183 €.
    //   Régime général : 24 + 8 années et un semestre, 130 trimestres : 833,333 × 130 / 166 = 652,610 €.
    const Population apres = partir({sedentaire(ymd(2000, 1, 1), ymd(2011, 1, 1))});
    const PensionId sre = pension(apres, kP, Regime::Sre).value();
    CHECK(vaut(apres.get<pensions::BaseAmount>()[sre], 298.193));
    CHECK(vaut(apres.get<pensions::MonthlyAmount>()[sre], 336.183));
    CHECK(vaut(apres.get<pensions::BaseAmount>()[pension(apres, kP, Regime::Rg).value()], 652.610));

    // Quinze ans, 5 478 jours, ou un de moins.
    CHECK(publique({sedentaire(ymd(1996, 1, 1), ymd(2010, 12, 31))}));
    CHECK_FALSE(publique({sedentaire(ymd(1996, 1, 2), ymd(2010, 12, 31))}));
    // Cinq ans de services, puis deux mois : en 2012, tous comptent avec la règle des deux ans ; en
    // 2009, la dernière radiation précède 2011.
    const Periode cinq_ans = sedentaire(ymd(2000, 1, 1), ymd(2005, 1, 1));
    CHECK_FALSE(publique({cinq_ans}));
    CHECK(publique({cinq_ans, sedentaire(ymd(2012, 1, 1), ymd(2012, 3, 1))}));
    CHECK_FALSE(publique({cinq_ans, sedentaire(ymd(2009, 1, 1), ymd(2009, 3, 1))}));
    // Encore en service au départ : la radiation est le départ, 730 jours suffisent.
    CHECK(publique({sedentaire(ymd(2017, 7, 1), kDepart)}));
}

TEST_CASE("pension publique : un pur fonctionnaire n'attend rien du régime général",
          "[fast][legislation][fonction_publique][effet_rg]") {
    Population pop{2020y};
    carriere(pop, ymd(1957, 6, 15), {{ymd(1980, 1, 1), kDepart, EpisodeState::EmploymentFpSedentaire}});
    // Avec un enfant, les trimestres du régime général n'y changent rien.
    add_filiation(pop, kP, add_person(pop, add_household(pop), ymd(1985, 3, 1)));
    Population r = rejouer(std::move(pop));
    // Sa pension et la RAFP.
    CHECK(r.size<Pensions>() == 2);
    CHECK(pension(r, kP, Regime::Rafp).has_value());
    CHECK(r.size<DroitsAgircArrco>() == 0);
    CHECK_FALSE(r.get<persons::PlannedEffetRg>()[kP].has_value());
    simuler(r, 2026y);  // 67 ans en 2024
    CHECK(r.size<Pensions>() == 2);
    CHECK_FALSE(r.get<persons::PlannedEffetRg>()[kP].has_value());
    controler(r);
}

TEST_CASE("pension publique : droit prévu, puis refermé avant le départ", "[fast][legislation][fonction_publique]") {
    // Recrutée le 1/2/2018, départ prévu le 1/3/2020 avec deux ans de services. Elle a quitté
    // son emploi le 31/12/2019, après 698 jours : l'effet au régime général n'était pas planifié,
    // la pension y prend pourtant effet au départ, services rétablis.
    Population pop{2020y};
    carriere(pop, ymd(1957, 6, 15),
             {{ymd(1976, 1, 1), ymd(2018, 2, 1), EpisodeState::EmploymentPrivate},
              {ymd(2018, 2, 1), ymd(2019, 12, 31), EpisodeState::EmploymentFpSedentaire}},
             false);
    Population r = rejouer(std::move(pop));
    r.get_mut<persons::PlannedRetirement>()[kP] = ymd(2020, 3, 1);
    r.get_mut<persons::PlannedEffetRg>()[kP] = std::nullopt;
    simuler(r, 2020y);
    controler(r);
    CHECK(r.size<Pensions>() == 3);  // régime général, Agirc-Arrco, RAFP
    CHECK(r.get<pensions::Start>()[pension(r, kP, Regime::Rg).value()] == ymd(2020, 3, 1));

    // L'inverse : l'effet planifié au départ ne vaut plus si la pension publique est ouverte.
    // Active de 58 ans : le régime général n'ouvre qu'à 62 ans.
    Population active{2020y};
    carriere(active, ymd(1961, 6, 15),
             {{ymd(1980, 1, 1), ymd(1990, 1, 1), EpisodeState::EmploymentPrivate},
              {ymd(1990, 1, 1), ymd(2019, 12, 31), EpisodeState::EmploymentFpActive}},
             false);
    Population q = rejouer(std::move(active));
    q.get_mut<persons::PlannedRetirement>()[kP] = ymd(2020, 3, 1);
    q.get_mut<persons::PlannedEffetRg>()[kP] = std::nullopt;
    simuler(q, 2020y);
    controler(q);
    CHECK(q.size<Pensions>() == 1);
    CHECK(pension(q, kP, Regime::Sre).has_value());
}

TEST_CASE("pension publique : partie du public, traitement revalorisé sur les prix",
          "[fast][legislation][fonction_publique]") {
    // Née le 15/6/1963, 62 ans et 9 mois le 15/3/2026. Privé, puis vingt ans de services, 80
    // trimestres, finis le 31/12/2009, puis privé. 173 trimestres au départ, sur 170 requis.
    // Prix de test : stables jusqu'en 2020, puis + 1,5 % par an ; 1,015^5 = 1,07728, soit 1,077.
    //   18 000 × 1,077 × 75 % × 80 / 170 / 12 = 570,176 €.
    //   Minimum garanti de 2026 : 70 % de 16 396,19 €, soit 956,444 €.
    Population pop{2020y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1963, 6, 15));
    add_episode(pop, p, ymd(1983, 1, 1), ymd(1990, 1, 1), EpisodeState::EmploymentPrivate, kPrive);
    add_episode(pop, p, ymd(1990, 1, 1), ymd(2010, 1, 1), EpisodeState::EmploymentFpSedentaire, kPublic);
    add_episode(pop, p, ymd(2010, 1, 1), std::nullopt, EpisodeState::EmploymentPrivate, kPrive);
    Population r = rejouer(std::move(pop));
    simuler(r, 2026y);
    controler(r);
    const PensionId sre = pension(r, p, Regime::Sre).value();
    CHECK(r.get<pensions::Start>()[sre] == ymd(2026, 4, 1));
    CHECK(vaut(r.get<pensions::AmountAtStart>()[sre], 956.444));
    // Revalorisée au 1er janvier 2027, + 1,5 % : la base sans le minimum, et le total.
    CHECK(vaut(r.get<pensions::BaseAmount>()[sre], 570.176 * 1.015));
    CHECK(vaut(r.get<pensions::MinimumAmount>()[sre], 386.268 * 1.015));
    CHECK(vaut(r.get<pensions::MonthlyAmount>()[sre], 956.444 * 1.015));
}

TEST_CASE("pension publique : traitement moyen des meilleures années, carrière simulée",
          "[fast][legislation][fonction_publique]") {
    // Née le 15/6/1966, 63 ans et 3 mois le 15/9/2029 : toutes ses pensions au 1er octobre. Privé de
    // 1984 à 1989, puis 22 ans et demi de services, 90 trimestres, jusqu'au 30/6/2012, puis privé :
    // 172 trimestres requis, atteints, mais 167 seulement cotisés ou réputés tels, avec cinq ans de
    // chômage : pas de carrière longue. Traitement : 36 000 €, 45 000 € de 2005 à 2010, 36 000 € en 2011
    // et 2012 ; 2012 compte pour une année pleine. Prix de test : 1,015^8, soit 1,126.
    //   droit : 36 000 × 1,126 × 75 % × 90 / 172 / 12 = 1 325,67 €
    //   10 meilleures années : 6 × 45 000 et 4 × 36 000, soit 41 400 ; 1 524,52 €
    //   25 meilleures années : les 23, 17 × 36 000 et 6 × 45 000, soit 38 347,83 ; 1 412,13 €
    // Le minimum garanti est plus bas dans les trois cas. Une réforme en vigueur l'année suivante
    // ne change rien.
    struct Cas {
        int annees;
        Date effet;
        double attendu;
    };
    const Cas cas = GENERATE(Cas{0, ymd(2028, 1, 1), 1325.67}, Cas{10, ymd(2028, 1, 1), 1524.52},
                             Cas{25, ymd(2028, 1, 1), 1412.13}, Cas{25, ymd(2030, 1, 1), 1325.67});
    CAPTURE(cas.annees, cas.effet);
    legislation::ReformeFp reforme;
    if (cas.annees > 0) {
        reforme = {.effet_a_partir_du = cas.effet, .annees_traitement_reference = years{cas.annees}};
    }
    const TestLegislation loi{legislation::ReformeRg{}, test_hypotheses(), legislation::ReformeAgircArrco{},
                              legislation::ReformeAspa{}, reforme};
    legislation::ContexteRg ctx = loi.context();
    ctx.parts_fp.sre.fill(Taux{100'000});

    Population pop{2020y};
    // Une autre carrière publique, avant et après : les années de chacun lui restent propres.
    const auto voisin = [&] {
        const PersonId q = add_person(pop, add_household(pop), ymd(1966, 6, 15));
        add_episode(pop, q, ymd(1990, 1, 1), std::nullopt, EpisodeState::EmploymentFpSedentaire, Cents{9'000'000});
    };
    voisin();
    const PersonId p = add_person(pop, add_household(pop), ymd(1966, 6, 15));
    add_episode(pop, p, ymd(1984, 1, 1), ymd(1990, 1, 1), EpisodeState::EmploymentPrivate, kPrive);
    add_episode(pop, p, ymd(1990, 1, 1), ymd(2005, 1, 1), EpisodeState::EmploymentFpSedentaire, Cents{4'800'000});
    add_episode(pop, p, ymd(2005, 1, 1), ymd(2011, 1, 1), EpisodeState::EmploymentFpSedentaire, Cents{6'000'000});
    add_episode(pop, p, ymd(2011, 1, 1), ymd(2012, 7, 1), EpisodeState::EmploymentFpSedentaire, Cents{4'800'000});
    add_episode(pop, p, ymd(2012, 7, 1), ymd(2013, 1, 1), EpisodeState::EmploymentPrivate, kPrive);
    add_episode(pop, p, ymd(2013, 1, 1), ymd(2018, 1, 1), EpisodeState::UnemploymentCompensated, Cents{0});
    add_episode(pop, p, ymd(2018, 1, 1), std::nullopt, EpisodeState::EmploymentPrivate, kPrive);
    voisin();
    Population r = rejouer(std::move(pop));
    simuler(r, 2029y, ctx);
    CHECK(legislation::audit_legislation(r, ctx).empty());
    const PensionId sre = pension(r, p, Regime::Sre).value();
    CHECK(r.get<pensions::Start>()[sre] == ymd(2029, 10, 1));
    CHECK(pension(r, p, Regime::Rg).has_value());
    CHECK(vaut(r.get<pensions::AmountAtStart>()[sre], cas.attendu));
    CHECK(r.get<pensions::MinimumAmount>()[sre] == Cents{0});
}

TEMPLATE_TEST_CASE("pension publique : services à temps partiel, cas R4", "[fast][legislation][fonction_publique][progressive]",
                   TestLegislation, NativeTestLegislation) {
    // Cas R4 (docs/sources-J4bis.md, § 9), pension complète au 1er septembre 2029. Né le
    // 10/5/1966 ; privé, 60 trimestres ; fonctionnaire depuis le 1er juin 2001, à 60 % depuis le 1er
    // juin 2026, 33 600 € par an à temps complet. Durée d'assurance : 173 trimestres, jours
    // entiers. Liquidation : 9 131 + 713 = 9 844 jours, 107,8 → 108 trimestres (R. 26 CPCMR).
    const TestType loi;
    const Date effet = ymd(2029, 9, 1);
    const Quotite q{GENERATE(60, 100)};
    Population pop{2020y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1966, 5, 10));
    const legislation::FamillesRg liens = familles(pop);
    const legislation::DroitsRgColumns dr{
        pop.get<droits_rg::Year>(), pop.get<droits_rg::SalairePorteAuCompte>(), pop.get<droits_rg::TrimestresCotises>(),
        pop.get<droits_rg::TrimestresAssimiles>(), pop.get<droits_rg::TrimestresAvpf>()};
    legislation::LotCarrieresRg carrieres{liens, dr};
    carrieres.ouvrir(p, effet, {});
    for (int y = 1986; y <= 2000; ++y) {
        carrieres.ligne_rg(year{y}, Cents{2'400'000}, Trimestres{4}, Trimestres{0});
    }
    std::int32_t duree = 60;
    for (int y = 2001; y <= 2029; ++y) {
        const auto jours = [&](Date debut, Date fin) {
            const Date a = std::max(debut, ymd(y, 1, 1));
            return std::int64_t{std::max(std::chrono::days{0}, std::min(fin, ymd(y + 1, 1, 1)) - a).count()};
        };
        const std::int64_t pleins = jours(ymd(2001, 6, 1), ymd(2026, 6, 1));
        const std::int64_t partiels = jours(ymd(2026, 6, 1), effet);
        const std::int64_t n = pleins + partiels;
        const std::int32_t trimestres = y == 2001 ? 2 : y == 2029 ? 3 : 4;
        duree += trimestres;
        const std::int64_t annee = year{y}.is_leap() ? 366 : 365;
        const std::int64_t plein = 3'360'000 * n / annee;
        carrieres.services({ymd(2001, 6, 1), effet, effet}, year{y},
                           {.traitement = Cents{3'360'000 * (100 * pleins + q.value() * partiels) / (100 * annee)},
                            .sedentaires = Jours{static_cast<std::int32_t>(n)},
                            .actifs = Jours{0},
                            .trimestres = Trimestres{trimestres},
                            .traitement_temps_plein = Cents{plein},
                            .liquidables = CentiJours{100 * pleins + q.value() * partiels}});
    }
    REQUIRE(duree == 173);
    REQUIRE(carrieres.executer(loi.context()).has_value());
    CHECK(carrieres.faits_publics(0).services == Jours{9'131 + 1'188});
    CHECK(carrieres.faits_publics(0).liquidables == Jours{q == kTempsPlein ? 9'131 + 1'188 : 9'131 + 713});
    legislation::LotLiquidationFp lot;
    lot.ajouter(carrieres, 0, ymd(1966, 5, 10), effet, effet);
    REQUIRE(lot.executer(loi.context()).has_value());
    CHECK(lot.trimestres_decote(0) == Trimestres{0});
    // 33 600 × 75 % × 108/172 / 12 = 1 318,60 € ; à temps plein, 113/172 : 1 379,65 €.
    CHECK(lot.montants(0).base == Cents{q == kTempsPlein ? 137'965 : 131'860});
}

TEST_CASE("pension publique : traitement moyen, un lot de plusieurs tranches", "[fast][legislation][fonction_publique][omp]") {
    // Un lot est calculé par tranches de 16 384 lignes : les années de services de la seconde ne
    // sont pas celles de la première. Trois carrières se suivent en boucle, donc décalées d'une
    // tranche à l'autre : toutes les lignes d'une carrière doivent avoir la même pension.
    const NativeTestLegislation loi{
        legislation::ReformeRg{}, test_hypotheses(), legislation::ReformeAgircArrco{}, legislation::ReformeAspa{},
        legislation::ReformeFp{.effet_a_partir_du = ymd(2028, 1, 1), .annees_traitement_reference = years{25}}};
    Population pop{2020y};
    for (int i = 0; i < 3; ++i) {
        add_person(pop, add_household(pop), ymd(1966, 6, 15));
    }
    const legislation::FamillesRg liens = familles(pop);
    const legislation::DroitsRgColumns dr{
        pop.get<droits_rg::Year>(), pop.get<droits_rg::SalairePorteAuCompte>(), pop.get<droits_rg::TrimestresCotises>(),
        pop.get<droits_rg::TrimestresAssimiles>(), pop.get<droits_rg::TrimestresAvpf>()};
    const Date effet = ymd(2030, 1, 1);
    legislation::LotCarrieresRg carrieres{liens, dr};
    for (const auto& [i, debut, traitement] : {std::tuple{0U, 1986, 4'000'000}, std::tuple{1U, 1999, 7'000'000},
                                               std::tuple{2U, 1992, 5'000'000}}) {
        carrieres.ouvrir(PersonId{i}, effet, {});
        for (int y = debut; y < 2030; ++y) {
            carrieres.services({ymd(debut, 1, 1), effet, effet}, year{y},
                               {.traitement = Cents{0},  // la pension ne lit que le traitement à temps complet
                                .sedentaires = Jours{365},
                                .actifs = Jours{0},
                                .trimestres = Trimestres{4},
                                .traitement_temps_plein = Cents{traitement + 10'000 * (y - debut)},
                                .liquidables = CentiJours{36'500}});
        }
    }
    REQUIRE(carrieres.executer(loi.context()).has_value());
    legislation::LotLiquidationFp lot;
    constexpr std::size_t kLignes = 40'001;
    for (std::size_t k = 0; k < kLignes; ++k) {
        lot.ajouter(carrieres, k % 3, ymd(1966, 6, 15), effet, effet);
    }
    REQUIRE(lot.executer(loi.context()).has_value());
    CHECK(lot.montants(0).total != lot.montants(1).total);
    CHECK(lot.montants(1).total != lot.montants(2).total);
    CHECK(lot.montants(0).total != lot.montants(2).total);
    std::size_t faux = 0;
    for (std::size_t k = 0; k < kLignes; ++k) {
        faux += lot.montants(k).total != lot.montants(k % 3).total ? 1U : 0U;
    }
    CHECK(faux == 0);
}

TEST_CASE("pension publique : la catégorie active attend les dix-sept ans révolus au 31 décembre",
          "[fast][legislation][fonction_publique]") {
    // Née le 15/3/1963, 57 ans en 2020. Active depuis le 1/7/2003 : 6 209 jours le 30/6/2020.
    // Avec 160 trimestres fin 2019 et huit pour deux enfants, il ne lui manque que ce droit. Les
    // jours projetés comptent comme sédentaires : rien en 2020, départ le 1/1/2021.
    Population pop{2020y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1963, 3, 15));
    add_episode(pop, p, ymd(1980, 1, 1), ymd(2003, 7, 1), EpisodeState::EmploymentPrivate, kPrive);
    add_episode(pop, p, ymd(2003, 7, 1), std::nullopt, EpisodeState::EmploymentFpActive, kPublic);
    for (const int annee : {1985, 1988}) {
        add_filiation(pop, p, add_person(pop, add_household(pop), ymd(annee, 5, 10)));
    }
    Population r = rejouer(std::move(pop));
    CHECK_FALSE(r.get<persons::PlannedRetirement>()[p].has_value());
    simuler(r, 2020y);
    CHECK(r.get<persons::PlannedRetirement>()[p] == ymd(2021, 1, 1));
    simuler(r, 2021y);
    controler(r);
    CHECK(r.get<pensions::Start>()[pension(r, p, Regime::Sre).value()] == ymd(2021, 1, 1));
}

TEST_CASE("pension publique : l'ancien agent actif en emploi privé attend l'âge légal",
          "[fast][legislation][fonction_publique]") {
    // Nés le 15/3/1962, actifs de 1984 à 2009 : 26 ans, droit public dès 57 ans. Il leur manque
    // des trimestres : taux plein à l'âge d'annulation de la décote d'un actif, 61 ans et 9 mois,
    // le 15/12/2023, donc le 1/1/2024. Âge légal : 62 ans et 6 mois, le 15/9/2024 (EAD-044).
    // Débuts à 22 ans : aucune carrière longue.
    Population pop{2020y};
    const auto agent = [&](EpisodeState ensuite) {
        const PersonId p = add_person(pop, add_household(pop), ymd(1962, 3, 15));
        add_episode(pop, p, ymd(1984, 1, 1), ymd(2010, 1, 1), EpisodeState::EmploymentFpActive, kPublic);
        add_episode(pop, p, ymd(2010, 1, 1), std::nullopt, ensuite,
                    ensuite == EpisodeState::Inactivity ? Cents{0} : kPrive);
        return p;
    };
    const PersonId prive = agent(EpisodeState::EmploymentPrivate);
    const PersonId public_ = agent(EpisodeState::EmploymentFpSedentaire);
    const PersonId sans_emploi = agent(EpisodeState::Inactivity);
    Population r = rejouer(std::move(pop));
    simuler(r, 2024y);
    controler(r);
    const auto effet = [&](PersonId p) { return r.get<pensions::Start>()[pension(r, p, Regime::Sre).value()]; };
    CHECK(effet(prive) == ymd(2024, 10, 1));
    CHECK(effet(public_) == ymd(2024, 1, 1));
    CHECK(effet(sans_emploi) == ymd(2024, 1, 1));
}

namespace {

/// Refuse les services de `sans_services` et le rétablissement de `sans_retablissement`.
struct BackendEnPanne : legislation::NativeBackend {
    using NativeBackend::NativeBackend;
    static constexpr PersonId kSansServices{0};
    static constexpr PersonId kSansRetablissement{1};

    static legislation::BatchResult panne(legislation::BatchResult r, std::span<const PersonId> person, PersonId p) {
        if (std::ranges::find(person, p) == person.end()) {
            return r;
        }
        return std::unexpected(std::vector<legislation::LegislationFailure>{
            {p, legislation::LegislationError::MissingBareme}});
    }
    [[nodiscard]] legislation::BatchResult acquisition_fp(Year annee, const legislation::AcquisitionFpIn& in,
                                                          const legislation::AcquisitionFpOut& out) const {
        return panne(NativeBackend::acquisition_fp(annee, in, out), in.person, kSansServices);
    }
    [[nodiscard]] legislation::BatchResult retablissement_rg(const legislation::RetablissementRgIn& in,
                                                             const legislation::RetablissementRgOut& out) const {
        return panne(NativeBackend::retablissement_rg(in, out), in.person, kSansRetablissement);
    }
};

}  // namespace

TEST_CASE("pension publique : un échec n'atteint que la personne", "[fast][legislation][fonction_publique]") {
    // Trois départs le 1/3/2020 : une fonctionnaire dont l'année 2020 échoue, une salariée dont
    // les services rétablis échouent, et une salariée, mère de trois enfants.
    Population pop{2020y};
    const Periode longue{ymd(1976, 1, 1), ymd(2009, 1, 1), EpisodeState::EmploymentPrivate};
    const Periode suite{ymd(2010, 1, 1), ymd(2019, 12, 31), EpisodeState::EmploymentPrivate};
    const PersonId fonctionnaire = add_person(pop, add_household(pop), ymd(1957, 6, 15));
    add_episode(pop, fonctionnaire, ymd(1980, 1, 1), std::nullopt, EpisodeState::EmploymentFpSedentaire, kPublic);
    const PersonId retablie = carriere(
        pop, ymd(1957, 6, 15), {longue, {ymd(2009, 1, 1), ymd(2010, 1, 1), EpisodeState::EmploymentFpSedentaire}, suite},
        false);
    const PersonId mere = carriere(pop, ymd(1957, 6, 15), {longue}, false);
    for (const int annee : {1981, 1983, 1985}) {
        add_filiation(pop, mere, add_person(pop, add_household(pop), ymd(annee, 5, 10)));
    }
    REQUIRE(fonctionnaire == BackendEnPanne::kSansServices);
    REQUIRE(retablie == BackendEnPanne::kSansRetablissement);
    Population r = rejouer(std::move(pop));
    for (const PersonId p : {fonctionnaire, retablie, mere}) {
        r.get_mut<persons::PlannedRetirement>()[p] = ymd(2020, 3, 1);
        r.get_mut<persons::PlannedEffetRg>()[p] = std::nullopt;
    }
    const BasicTestLegislation<BackendEnPanne> loi;
    const EngineParams params = quiet_params();
    const AnnualScheduler scheduler = make_annual_scheduler(params, loi.context());
    // L'année est simulée jusqu'au bout, puis la simulation s'arrête sur les échecs journalisés.
    const auto arret = simulate(r, scheduler,
                                SimulationOptions{.seed = kSeed, .last_year = 2020y, .validate = ValidateEachYear::No});
    REQUIRE_FALSE(arret.has_value());
    CHECK_FALSE(arret.error().legislation.empty());

    // Pas de pension calculée sur une carrière incomplète.
    CHECK_FALSE(pension(r, fonctionnaire, Regime::Sre).has_value());
    CHECK_FALSE(pension(r, fonctionnaire, Regime::Cnracl).has_value());
    CHECK_FALSE(pension(r, retablie, Regime::Rg).has_value());
    // La troisième garde ses propres enfants : majoration de 10 % dans les deux régimes.
    for (const Regime regime : {Regime::Rg, Regime::AgircArrco}) {
        const PensionId k = pension(r, mere, regime).value();
        CHECK(r.get<pensions::MonthlyAmount>()[k] > r.get<pensions::BaseAmount>()[k]);
    }
    for (const PersonId p : {fonctionnaire, retablie}) {
        CHECK(std::ranges::count(r.get<legislation_log::Person>(), p) >= 1);
    }
    CHECK(std::ranges::count(r.get<legislation_log::Person>(), mere) == 0);
}

TEST_CASE("pension publique : chaque jour d'emploi compte dans un seul régime",
          "[fast][long][legislation][fonction_publique][omp]") {
    // Conservation, sur une population générée, à T0 puis cinq ans plus tard, tous risques actifs :
    //   1. chaque année, les jours publics des épisodes sont exactement ceux de DroitsFp, et le
    //      salaire porté au compte du régime général celui de l'emploi privé seul, à l'assiette forfaitaire
    //      des parents au foyer près ;
    //   2. au départ, les trimestres de services comptent soit dans la pension publique, soit dans
    //      celle du régime général : jamais dans les deux, jamais dans aucune.
    Population pop = population_avec_agents(kSeed, 225);
    const legislation::ContexteRg& ctx = reference_legislation();
    if (GENERATE(false, true)) {
        const EngineParams params{};
        const AnnualScheduler scheduler = make_annual_scheduler(params, ctx);
        REQUIRE(simulate(pop, scheduler, SimulationOptions{.seed = kSeed, .last_year = 2024y}).has_value());
    }
    const std::size_t n = pop.size<Persons>();
    const EpisodeColumns ep{pop.get<episodes::Start>(), pop.get<episodes::End>(), pop.get<episodes::State>(),
                            pop.get<episodes::Wage>(), pop.get<episodes::Quotite>()};
    const auto eps = group_by<episodes::Person>(pop.table<Episodes>(), n);
    const auto lignes_rg = group_by<droits_rg::Person>(pop.table<DroitsRg>(), n);
    const auto lignes_fp = group_by<droits_fp::Person>(pop.table<DroitsFp>(), n);
    const Year fin = pop.first_unsimulated_year();

    const legislation::FamillesRg parents = familles(pop);
    const legislation::BaremesRg& baremes = legislation_de_reference().baremes_du_test();
    std::size_t services = 0;
    std::size_t compte = 0;
    std::size_t au_foyer = 0;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        INFO("personne " << p.value());
        Jours attendus{0};
        for (const EpisodeId e : eps[p]) {
            if (ep.state[e] == EpisodeState::EmploymentFpSedentaire || ep.state[e] == EpisodeState::EmploymentFpActive) {
                const Date borne = std::min(ep.end[e].value_or(first_day_of(fin)), first_day_of(fin));
                attendus += Jours{static_cast<std::int32_t>(std::max(0L, (borne - ep.start[e]).count()))};
            }
        }
        Jours inscrits{0};
        for (const DroitsFpId r : lignes_fp[p]) {
            inscrits += pop.get<droits_fp::JoursSedentaires>()[r] + pop.get<droits_fp::JoursActifs>()[r];
        }
        CHECK(inscrits == attendus);
        services += inscrits > Jours{0} ? 1U : 0U;
        for (const DroitsRgId r : lignes_rg[p]) {
            const BilanAnnuel b = bilan(ep, eps[p], annee_civile(pop.get<droits_rg::Year>()[r]));
            const bool prive = b.jours_en(EpisodeState::EmploymentPrivate) > Jours{0};
            if (!prive) {
                const Year annee = pop.get<droits_rg::Year>()[r];
                const auto mois = legislation::mois_avpf(ctx, parents, p, ep, eps[p], annee_civile(annee));
                REQUIRE(baremes.valeurs(annee) != nullptr);
                const std::int64_t entier = mois.count() * baremes.valeurs(annee)->assiette_avpf_mensuelle.value();
                const std::int64_t porte = pop.get<droits_rg::SalairePorteAuCompte>()[r].value();
                // Un décès ou un départ arrête le compte en cours d'année.
                const auto arrete = [&](const std::optional<Date>& d) { return d && year_of(*d) <= annee; };
                if (arrete(pop.get<persons::DeathDate>()[p]) || arrete(pop.get<persons::DateDepart>()[p])) {
                    CHECK(porte >= 0);
                    CHECK(porte <= entier);
                } else {
                    CHECK(porte == entier);
                }
                CHECK(pop.get<droits_rg::TrimestresCotises>()[r] == Trimestres{0});
                au_foyer += mois.count() > 0 ? 1U : 0U;
            }
            compte += prive ? 1U : 0U;
        }
    }
    CHECK(services > 50);
    CHECK(compte > 1'000);
    CHECK(au_foyer > 50);

    std::size_t publiques = 0;
    std::size_t retablies = 0;
    legislation::FamillesRg liens = familles(pop);
    const legislation::DroitsRgColumns dr{
        pop.get<droits_rg::Year>(), pop.get<droits_rg::SalairePorteAuCompte>(),
        pop.get<droits_rg::TrimestresCotises>(), pop.get<droits_rg::TrimestresAssimiles>(), pop.get<droits_rg::TrimestresAvpf>()};
    const legislation::ServicesPublics publics{
        .fp = {pop.get<droits_fp::Year>(), pop.get<droits_fp::Traitement>(), pop.get<droits_fp::JoursSedentaires>(),
               pop.get<droits_fp::JoursActifs>(), pop.get<droits_fp::Trimestres>(),
               pop.get<droits_fp::TraitementTempsPlein>(), pop.get<droits_fp::JoursLiquidables>()},
        .lignes_de = lignes_fp,
        .ep = ep,
        .episodes_de = eps,
        .versant = pop.get<persons::Versant>(),
        .depart = pop.get<persons::DateDepart>()};
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (!pop.get<persons::DateDepart>()[p] || lignes_fp[p].empty()) {
            continue;
        }
        INFO("retraitée " << p.value());
        Trimestres trimestres{0};
        for (const DroitsFpId r : lignes_fp[p]) {
            trimestres += pop.get<droits_fp::Trimestres>()[r];
        }
        Trimestres compte_rg{0};
        for (const DroitsRgId r : lignes_rg[p]) {
            compte_rg += pop.get<droits_rg::TrimestresCotises>()[r];
        }
        legislation::LotCarrieresRg carriere{liens, dr};
        const Date effet = *pop.get<persons::DateDepart>()[p];
        // Vue de l'effet au régime général, plus tardif, la pension publique garde sa date.
        CHECK(publics.effet_public(p, effet + days{400}) == effet);
        CHECK(publics.effet_public(p, effet - days{30}) == effet - days{30});
        carriere.ouvrir(p, effet, lignes_rg[p]);
        publics.verser(p, effet, carriere);
        REQUIRE(carriere.executer(ctx).has_value());
        const bool publique = pension(pop, p, Regime::Sre) || pension(pop, p, Regime::Cnracl);
        CHECK((carriere.sort_des_services(0) == legislation::SortDesServices::PensionPublique) == publique);
        Trimestres dans_la_publique{0};
        carriere.pour_chaque_ligne(0, [&](Year, Cents, Trimestres, Trimestres, Trimestres services_annee, Trimestres) {
            dans_la_publique += services_annee;
        });
        CHECK(dans_la_publique == (publique ? trimestres : Trimestres{0}));
        if (publique) {
            CHECK(carriere.cotises_rg(0) == compte_rg);
            ++publiques;
        } else {
            CHECK(pension(pop, p, Regime::Rg).has_value());
            if (trimestres > Trimestres{0}) {
                CHECK(carriere.cotises_rg(0) >= compte_rg);
            }
            ++retablies;
        }
    }
    INFO(publiques << " pensions publiques, " << retablies << " personnes aux services rétablis");
    CHECK(publiques > 0);
    CHECK(retablies > 0);
}

TEST_CASE("pension publique : l'audit la recalcule", "[fast][legislation][fonction_publique][audit]") {
    Population pop{2020y};
    carriere(pop, ymd(1957, 6, 15), {kPrive1976, {ymd(1990, 1, 1), kDepart, EpisodeState::EmploymentFpSedentaire}});
    carriere(pop, ymd(1957, 6, 15), {{ymd(1976, 1, 1), kDepart, EpisodeState::EmploymentPrivate}});
    const Population initiale = rejouer(std::move(pop));
    const PensionId sre = pension(initiale, kP, Regime::Sre).value();
    const auto ecart = [](AuditKind k) { return std::vector<AuditFinding>{{k, kP, 2019y}}; };
    const AuditFinding publique = ecart(AuditKind::PensionPubliqueMismatch).front();
    const auto audit = [&](const Population& q) { return legislation::audit_legislation(q, etat()); };

    SECTION("montants") {
        Population q = initiale;
        SECTION("servi") {
            q.get_mut<pensions::MonthlyAmount>()[sre] += Cents{1};
            CHECK(audit(q) == ecart(AuditKind::PensionMismatch));
        }
        SECTION("à la date d'effet") {
            q.get_mut<pensions::AmountAtStart>()[sre] += Cents{1};
            CHECK(audit(q) == ecart(AuditKind::PensionAtStartMismatch));
        }
        SECTION("composantes") {
            SECTION("pension de base") { q.get_mut<pensions::BaseAmount>()[sre] += Cents{1}; }
            SECTION("surcote") { q.get_mut<pensions::SurcoteAmount>()[sre] += Cents{1}; }
            SECTION("sans décote") { q.get_mut<pensions::BaseAmountTauxPlein>()[sre] += Cents{1}; }
            CHECK(audit(q) == ecart(AuditKind::PensionComponentsMismatch));
        }
    }
    SECTION("autre régime") {
        Population q = initiale;
        q.get_mut<pensions::Regime>()[sre] = Regime::Cnracl;
        const auto trouves = audit(q);
        REQUIRE_FALSE(trouves.empty());
        CHECK(trouves.front() == publique);
    }
    SECTION("autre date") {
        Population q = initiale;
        q.get_mut<pensions::Start>()[sre] = ymd(2019, 8, 1);
        CHECK(std::ranges::count(audit(q), publique) >= 1);
        CHECK_FALSE(validate_droits(q).empty());
    }
    SECTION("absente") {
        // La ligne est donnée à l'autre personne, qui n'a pas de service.
        Population q = initiale;
        q.get_mut<pensions::Person>()[sre] = PersonId{1};
        q.get_mut<pensions::Origin>()[sre] = PersonId{1};
        const auto trouves = audit(q);
        CHECK(std::ranges::count(trouves, publique) == 1);
        CHECK(std::ranges::count(trouves, AuditFinding{AuditKind::PensionPubliqueMismatch, PersonId{1}, 2019y}) == 1);
        CHECK_FALSE(validate_droits(q).empty());
    }
}

TEST_CASE("pension publique : le défunt ne laisse au privé que les droits du régime général",
          "[fast][legislation][fonction_publique][reversion]") {
    const Date deces = ymd(2019, 9, 10);
    const auto veuve_de = [](Population& pop, PersonId defunt, Date mort) {
        const PersonId v = add_person(pop, add_household(pop), ymd(1955, 3, 20), std::nullopt, Sex::Male);
        add_union(pop, v, defunt, ymd(1980, 6, 1), mort, UnionEndReason::Widowhood, ymd(1980, 6, 1));
        return v;
    };
    SECTION("polypensionnée, retraitée") {
        // 40 000 € par an dans le privé : 562,249 €, dont 54 % font 303,614 €, plus que le
        // minimum de réversion. La réversion publique : tests/legislation/test_reversion_publique.cpp.
        Population pop{2020y};
        Periode prive = kPrive1976;
        prive.salaire = Cents{4'000'000};
        const PersonId p = carriere(
            pop, ymd(1957, 6, 15), {prive, {ymd(1990, 1, 1), kDepart, EpisodeState::EmploymentFpSedentaire}},
            true, deces);
        // Les deux enfants sont à la fonction publique : 56 trimestres au régime général.
        for (const int annee : {1985, 1987}) {
            add_filiation(pop, p, add_person(pop, add_household(pop), ymd(annee, 3, 1)));
        }
        const PersonId v = veuve_de(pop, p, deces);
        const Population r = rejouer(std::move(pop));
        const PensionId rev = pension(r, v, Regime::Rg, PensionKind::Reversion).value();
        CHECK(vaut(r.get<pensions::BaseAmount>()[rev], 303.614));
        CHECK(pension(r, v, Regime::Sre, PensionKind::Reversion).has_value());
        const std::vector<DroitsReversionId> droits = reversions_rg(r);
        REQUIRE(droits.size() == 1);
        CHECK(r.get<droits_reversion::DureeAssurance>()[droits.front()] == Trimestres{56});
    }
    SECTION("mortes avant la retraite : services rétablis, ou perdus pour le régime général") {
        // Privé de 1983 à 2004, puis un an et demi ou six ans de services, décès à 62 ans. Un jour de
        // moins que six ans : radiée avant 2011, il lui en fallait quinze.
        const auto defunte = [&](Population& pop, Date fin, EpisodeState etat) {
            return carriere(pop, ymd(1957, 6, 15),
                            {{ymd(1983, 1, 1), ymd(2005, 1, 1), EpisodeState::EmploymentPrivate},
                             {ymd(2005, 1, 1), fin, etat}},
                            false, deces);
        };
        Population pop{2020y};
        const PersonId courte = defunte(pop, ymd(2006, 7, 1), EpisodeState::EmploymentFpSedentaire);
        const PersonId privee = defunte(pop, ymd(2006, 7, 1), EpisodeState::EmploymentPrivate);
        const PersonId longue = defunte(pop, ymd(2011, 1, 1), EpisodeState::EmploymentFpSedentaire);
        const PersonId radiee = defunte(pop, ymd(2010, 12, 31), EpisodeState::EmploymentFpSedentaire);
        for (const PersonId p : {courte, privee, longue, radiee}) {
            veuve_de(pop, p, deces);
        }
        const Population r = rejouer(std::move(pop));
        const auto duree = [&](PersonId defunt) {
            for (const DroitsReversionId k : reversions_rg(r)) {
                if (r.get<droits_reversion::Origin>()[k] == defunt) {
                    return r.get<droits_reversion::DureeAssurance>()[k];
                }
            }
            return Trimestres{-1};
        };
        // Premier semestre 2006 : 9 918 €, quatre trimestres par le salaire ; rétablis, les
        // services gardent leur durée, 181 jours, deux trimestres.
        CHECK(duree(privee) == Trimestres{22 * 4 + 4 + 4});
        CHECK(duree(courte) == Trimestres{22 * 4 + 4 + 2});
        CHECK(duree(longue) == Trimestres{22 * 4});
        CHECK(duree(radiee) == Trimestres{22 * 4 + 6 * 4});
    }
    SECTION("jamais au privé : des droits au régime général seulement si les services y sont rétablis") {
        // Dix-huit mois ou six ans de services, rien d'autre.
        const auto defunte = [&](Population& pop, Date fin) {
            return carriere(pop, ymd(1957, 6, 15), {{ymd(2005, 1, 1), fin, EpisodeState::EmploymentFpSedentaire}}, false,
                            deces);
        };
        Population pop{2020y};
        const PersonId courte = defunte(pop, ymd(2006, 7, 1));
        const PersonId longue = defunte(pop, ymd(2011, 1, 1));
        const PersonId veuf = veuve_de(pop, courte, deces);
        veuve_de(pop, longue, deces);
        const Population r = rejouer(std::move(pop));
        const std::vector<DroitsReversionId> droits = reversions_rg(r);
        REQUIRE(droits.size() == 1);
        CHECK(r.get<droits_reversion::Person>()[droits.front()] == veuf);
        CHECK(r.get<droits_reversion::DureeAssurance>()[droits.front()] == Trimestres{6});
    }
    SECTION("ex-conjoint : la part Agirc-Arrco lit la durée rétablie") {
        // Mariés dix ans : 120 mois sur 3 × 94 mois d'assurance, dont six trimestres rétablis.
        Population pop{2020y};
        const PersonId p = carriere(pop, ymd(1957, 6, 15),
                                    {{ymd(1983, 1, 1), ymd(2005, 1, 1), EpisodeState::EmploymentPrivate},
                                     {ymd(2005, 1, 1), ymd(2006, 7, 1), EpisodeState::EmploymentFpSedentaire}},
                                    false, deces);
        const PersonId ex = add_person(pop, add_household(pop), ymd(1955, 3, 20), std::nullopt, Sex::Male);
        add_union(pop, ex, p, ymd(1980, 6, 1), ymd(1990, 6, 1), UnionEndReason::Separation, ymd(1980, 6, 1));
        const Population r = rejouer(std::move(pop));
        std::int64_t acquis = 0;
        for (const DroitsAgircArrcoId k : r.table<DroitsAgircArrco>().row_ids()) {
            acquis += r.get<droits_agirc_arrco::PointsTranche1>()[k].value();
        }
        const PensionId rev = pension(r, ex, Regime::AgircArrco, PensionKind::Reversion).value();
        const double attendus = static_cast<double>(acquis) * 0.6 * 120.0 / (3.0 * 94.0);
        CHECK(std::abs(static_cast<double>(r.get<pensions::Points>()[rev].value()) - attendus) <= 1.0);
    }
    SECTION("veuf fonctionnaire : son salaire compte dans les ressources") {
        // 40 000 € par an, dans le privé ou le public : bien plus que 2 080 SMIC horaires.
        for (const EpisodeState etat :
             {EpisodeState::EmploymentPrivate, EpisodeState::EmploymentFpSedentaire, EpisodeState::EmploymentFpActive}) {
            Population pop{2020y};
            const PersonId p = carriere(pop, ymd(1957, 6, 15), {{ymd(1976, 1, 1), kDepart, EpisodeState::EmploymentPrivate}},
                                        true, deces);
            const PersonId v = add_person(pop, add_household(pop), ymd(1964, 3, 20), std::nullopt, Sex::Male);
            add_union(pop, v, p, ymd(1990, 6, 1), deces, UnionEndReason::Widowhood, ymd(1990, 6, 1));
            add_episode(pop, v, ymd(2010, 1, 1), std::nullopt, etat, Cents{4'000'000});
            const Population r = rejouer(std::move(pop));
            REQUIRE(r.size<DroitsReversion>() == 1);
            CHECK(r.get<droits_reversion::Etat>()[DroitsReversionId{0}] == EtatDroitReversion::EnAttente);
        }
    }
}
