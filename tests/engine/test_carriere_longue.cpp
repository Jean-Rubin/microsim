// Départs pour carrière longue (J4 bis, tâche 3 ; engine/departure.hpp) : planification, leviers,
// annulation, effet au régime général, minimum contributif. Les conditions elles-mêmes sont
// testées avec la législation (tests/legislation/, test_rg_carriere_longue.catala_fr) ; la
// recherche des dates, par les balayages de test_departure, test_effet_rg et test_hasard_cale.
//
// Salaires en euros de 2020, 30 000 € par an : un salaire d'un trimestre civil en vaudrait
// quatre, mais une année en cours ne valide qu'un trimestre par trimestre civil avant l'effet.

#include "support/engine_support.hpp"
#include "support/population_gen.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/departure.hpp"
#include "microsim/engine/hazard.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/ouverture.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"
#include "microsim/table/group_index.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

constexpr rng::Seed kSeed{20201};
constexpr Cents kSalaire{3'000'000};
constexpr auto kPrive = EpisodeState::EmploymentPrivate;
constexpr auto kChomage = EpisodeState::UnemploymentCompensated;

constexpr Date le(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

struct Episode {
    Date debut;
    EpisodeState etat = kPrive;
    Cents salaire = kSalaire;
};

PersonId personne(Population& pop, Date naissance, const std::vector<Episode>& episodes) {
    const PersonId p = add_person(pop, add_household(pop), naissance, std::nullopt, Sex::Male);
    for (std::size_t i = 0; i < episodes.size(); ++i) {
        add_episode(pop, p, episodes[i].debut,
                    i + 1 < episodes.size() ? std::optional{episodes[i + 1].debut} : std::nullopt, episodes[i].etat,
                    episodes[i].salaire);
    }
    return p;
}

/// Droits rejoués et départs de T0 planifiés, avec le droit en vigueur.
Population rejouer(Population pop) {
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, reference_legislation(), DepartureParams{}, kSeed,
                            rng::Replication{0});
    REQUIRE(r.has_value());
    return std::move(*r);
}

/// Départs de T0, avec une autre loi.
void replanifier(Population& pop, const legislation::ContexteRg& ctx) {
    TauxPlein{DepartureParams{}, ctx}.run(View<TauxPlein::access>{pop},
                                          YearContext{pop.first_unsimulated_year() - years{1}, kSeed});
}

/// Simule jusqu'à `fin` : invariants chaque année, puis audit de tout l'historique.
void simuler(Population& pop, Year fin, const EngineParams& params = quiet_params()) {
    const legislation::ContexteRg& ctx = reference_legislation();
    const auto r = simulate(pop, make_annual_scheduler(params, ctx),
                            SimulationOptions{.seed = kSeed, .last_year = fin, .validate = ValidateEachYear::Yes});
    INFO((r ? std::string{"ok"} : describe(r.error().violations)));
    REQUIRE(r.has_value());
    CHECK(legislation::audit_legislation(pop, ctx).empty());
}

std::optional<Date> depart(const Population& pop, PersonId p) { return pop.get<persons::PlannedRetirement>()[p]; }
bool anticipe(const Population& pop, PersonId p) {
    return pop.get<persons::DepartAnticipe>()[p] == DepartAnticipe::CarriereLongue;
}
std::optional<Date> effet_rg(const Population& pop, PersonId p) { return pop.get<persons::PlannedEffetRg>()[p]; }

/// Pension propre d'un régime ; REQUIRE qu'elle existe.
PensionId pension(const Population& pop, PersonId p, Regime regime) {
    std::optional<PensionId> out;
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Person>()[r] == p && pop.get<pensions::Regime>()[r] == regime &&
            pop.get<pensions::Kind>()[r] == PensionKind::DroitPropre) {
            out = r;
        }
    }
    REQUIRE(out.has_value());
    return *out;
}

legislation::ReformeRg duree_requise(int trimestres) {
    legislation::ReformeRg r;
    r.decalage_duree_requise = Trimestres{trimestres};
    return r;
}

/// T0 = 2027, débuts le 1er juillet 1984 : 172 trimestres cotisés au 31 décembre 2026
/// (1984 à 2026, 43 années), autant que la durée requise des générations nées dès 1966.
struct Trois {
    Population pop;
    PersonId avant_16;  ///< né le 10/3/1969, débuts à 15 ans
    PersonId avant_18;  ///< né le 10/3/1967, débuts à 17 ans
    PersonId avant_20;  ///< né le 10/6/1966, débuts à 18 ans
};

Trois trois() {
    Population pop{2027y};
    const Date debut = le(1984, 7, 1);
    const PersonId a = personne(pop, le(1969, 3, 10), {{debut}});
    const PersonId b = personne(pop, le(1967, 3, 10), {{debut}});
    const PersonId c = personne(pop, le(1966, 6, 10), {{debut}});
    return {rejouer(std::move(pop)), a, b, c};
}

}  // namespace

TEST_CASE("carrière longue : départ dès l'âge abaissé, au taux plein", "[fast][engine][carriere_longue]") {
    // D. 351-1-1 CSS, rédaction de 2026 : 58 ans (début avant 16 ans), 60 ans (18 ans), 60 ans et
    // 9 mois pour la génération 1966 (20 ans), 63 ans (21 ans). Premier jour du mois qui suit.
    Trois x = trois();
    CHECK(depart(x.pop, x.avant_16) == le(2027, 4, 1));
    CHECK(depart(x.pop, x.avant_18) == le(2027, 4, 1));
    CHECK(depart(x.pop, x.avant_20) == le(2027, 4, 1));
    simuler(x.pop, 2027y);
    for (const PersonId p : {x.avant_16, x.avant_18, x.avant_20}) {
        INFO("personne " << p.value());
        CHECK(anticipe(x.pop, p));  // fait du départ : conservé ensuite
        const PensionId r = pension(x.pop, p, Regime::Rg);
        CHECK(x.pop.get<pensions::Start>()[r] == le(2027, 4, 1));
        CHECK(x.pop.get<pensions::BaseAmount>()[r] == x.pop.get<pensions::BaseAmountTauxPlein>()[r]);
        CHECK(x.pop.get<pensions::Start>()[pension(x.pop, p, Regime::AgircArrco)] == le(2027, 4, 1));
    }

    // Débuts à 20 ans, donc avant 21 ans : 63 ans le 10/3/2029, quand l'âge légal est de 63 ans et
    // 3 mois (génération 1966).
    Population pop{2029y};
    const PersonId d = personne(pop, le(1966, 3, 10), {{le(1986, 7, 1)}});
    pop = rejouer(std::move(pop));
    CHECK(depart(pop, d) == le(2029, 4, 1));
    CHECK(anticipe(pop, d));
}

TEST_CASE("carrière longue : durée cotisée insuffisante, pas de départ anticipé", "[fast][engine][carriere_longue]") {
    // Mêmes personnes que ci-dessus (débuts avant 18 ans), mais trois années de chômage : 172
    // trimestres validés, dont 160 cotisés et 4 réputés tels (D. 351-1-2). Une seule année de
    // chômage : 168 cotisés et 4 réputés, la condition est remplie.
    Population pop{2027y};
    const auto avec_chomage = [&](int annees) {
        return personne(pop, le(1967, 3, 10),
                        {{le(1984, 7, 1)}, {le(1990, 1, 1), kChomage, Cents{0}}, {le(1990 + annees, 1, 1)}});
    };
    const PersonId trois_ans = avec_chomage(3);
    const PersonId un_an = avec_chomage(1);
    pop = rejouer(std::move(pop));
    CHECK_FALSE(depart(pop, trois_ans).has_value());
    CHECK_FALSE(anticipe(pop, trois_ans));
    CHECK(depart(pop, un_an) == le(2027, 4, 1));
}

TEST_CASE("carrière longue : leviers de l'âge et de la durée", "[fast][engine][carriere_longue]") {
    Trois x = trois();
    SECTION("l'âge légal recule d'un an, les âges abaissés ne bougent pas") {
        legislation::ReformeRg r;
        r.decalage_age_ouverture_droits = months{12};
        const TestLegislation loi{r};
        replanifier(x.pop, loi.context());
        for (const PersonId p : {x.avant_16, x.avant_18, x.avant_20}) {
            CHECK(depart(x.pop, p) == le(2027, 4, 1));
            CHECK(anticipe(x.pop, p));
        }
    }
    SECTION("la durée requise déplace le seuil de durée cotisée") {
        // 172 trimestres à la fin de 2026, puis un par trimestre civil de 2027 avant l'effet :
        // 173 au 1er avril, 174 au 1er juillet, 175 au 1er octobre.
        for (const auto& [plus, attendu] : {std::pair{1, le(2027, 4, 1)}, std::pair{2, le(2027, 7, 1)},
                                            std::pair{3, le(2027, 10, 1)}}) {
            INFO("durée requise : " << 172 + plus);
            const TestLegislation loi{duree_requise(plus)};
            replanifier(x.pop, loi.context());
            CHECK(depart(x.pop, x.avant_18) == attendu);
        }
        const TestLegislation plus_4{duree_requise(4)};
        replanifier(x.pop, plus_4.context());
        for (const PersonId p : {x.avant_16, x.avant_18, x.avant_20}) {
            CHECK_FALSE(depart(x.pop, p).has_value());
            CHECK_FALSE(anticipe(x.pop, p));
        }
    }
}

TEST_CASE("carrière longue : la clause de sauvegarde ignore le levier de durée", "[fast][engine][carriere_longue]") {
    // Débuts le 1er juillet 1981. Né le 10/3/1962 (19 ans) : 60 ans dès mars 2022, 168 trimestres
    // cotisés à la fin de 2022, ceux que demande la rédaction de 2014. La clause (décret
    // n° 2023-436, art. 8) lui garde ce droit, compté avant la réforme, quelle que soit la durée
    // requise ensuite. Né le 10/1/1964 (17 ans) : la règle nouvelle seule, 60 ans le 10/1/2024.
    Population initiale{2024y};
    const PersonId protege = personne(initiale, le(1962, 3, 10), {{le(1981, 7, 1)}});
    const PersonId ordinaire = personne(initiale, le(1964, 1, 10), {{le(1981, 7, 1)}});
    Population pop = rejouer(std::move(initiale));
    CHECK(depart(pop, protege) == le(2024, 1, 1));
    CHECK(depart(pop, ordinaire) == le(2024, 2, 1));
    CHECK(anticipe(pop, protege));
    CHECK(anticipe(pop, ordinaire));

    const TestLegislation plus_8{duree_requise(8)};
    replanifier(pop, plus_8.context());
    CHECK(depart(pop, protege) == le(2024, 1, 1));
    CHECK(anticipe(pop, protege));
    CHECK_FALSE(depart(pop, ordinaire).has_value());
}

TEST_CASE("carrière longue : un levier ferme en septembre 2023 un droit ouvert avant", "[fast][engine][carriere_longue]") {
    // Durée requise abaissée de 8 trimestres : 168 − 8 = 160 avant septembre 2023.
    // Né le 10/6/1963, débuts à 19 ans le 1/7/1982, une année d'inactivité : 160 trimestres cotisés
    // à la fin de 2022, 162 au 1er juillet 2023. Départ à 60 ans, le 1er juillet ; dès septembre, il en
    // faudrait 170 − 8 = 162, qu'il a.
    // Né le 10/6/1963 aussi, débuts le 1/10/1982 (deux trimestres) : 158, puis 160 au 1er juillet et
    // 161 au 1er octobre 2023. Dès septembre, il en faut 162 ; la clause, qui ignore le levier, en
    // demande 168. Décembre est donc fermé, et ne dit rien des mois d'avant (engine/departure.hpp).
    Population initiale{2023y};
    const PersonId ouvert =
        personne(initiale, le(1963, 6, 10),
                 {{le(1982, 7, 1)}, {le(1990, 1, 1), EpisodeState::Inactivity, Cents{0}}, {le(1991, 1, 1)}});
    const PersonId referme =
        personne(initiale, le(1963, 6, 10),
                 {{le(1982, 10, 1)}, {le(1990, 1, 1), EpisodeState::Inactivity, Cents{0}}, {le(1991, 1, 1)}});
    Population pop = rejouer(std::move(initiale));
    CHECK_FALSE(depart(pop, ouvert).has_value());
    CHECK_FALSE(depart(pop, referme).has_value());
    const TestLegislation moins_8{duree_requise(-8)};
    replanifier(pop, moins_8.context());
    CHECK(depart(pop, ouvert) == le(2023, 7, 1));
    CHECK(depart(pop, referme) == le(2023, 7, 1));
    CHECK(anticipe(pop, referme));
}

TEST_CASE("carrière longue : tout changement de situation avant la date annule le départ",
          "[fast][long][engine][carriere_longue][omp]") {
    // 400 copies d'un départ anticipé, et 400 d'un départ à l'âge légal, tous deux au 1er juillet
    // 2027. Risque de passer au chômage : 1/200 par jour, donc 60 % d'ici là ; d'en sortir : 1/50.
    // Le départ à l'âge légal a lieu quoi qu'il arrive ; le départ anticipé, seulement si rien n'a
    // changé, et la carrière continue alors au-delà du 1er juillet.
    constexpr std::size_t kN = 400;
    Population pop{2027y};
    for (std::size_t i = 0; i < kN; ++i) {
        personne(pop, le(1967, 6, 10), {{le(1984, 7, 1)}});  // 60 ans, débuts à 17 ans
    }
    for (std::size_t i = 0; i < kN; ++i) {
        // 63 ans et 3 mois en juin 2027 (génération 1964 : 62 ans et 9 mois) : la durée l'a retenu.
        personne(pop, le(1964, 3, 10), {{le(1985, 7, 1)}, {le(1986, 1, 1), kChomage, Cents{0}}, {le(1989, 1, 1)}});
    }
    pop = rejouer(std::move(pop));
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (p.value() >= kN) {  // départ fixé à la main, au 1er juillet
            pop.get_mut<persons::PlannedRetirement>()[p] = le(2027, 7, 1);
            pop.get_mut<persons::PlannedEffetRg>()[p] = le(2027, 7, 1);
            pop.get_mut<persons::DepartAnticipe>()[p] = std::nullopt;
        } else {
            REQUIRE(depart(pop, p) == le(2027, 7, 1));
            REQUIRE(anticipe(pop, p));
        }
    }
    EngineParams params = quiet_params();
    params.labour.annual_rates[career_index(kPrive)][career_index(EpisodeState::UnemploymentUncompensated)] =
        hazard::kDaysPerYear / 200.0;
    params.labour.annual_rates[career_index(EpisodeState::UnemploymentUncompensated)][career_index(kPrive)] =
        hazard::kDaysPerYear / 50.0;
    simuler(pop, 2027y, params);

    const auto groupes = group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>());
    std::size_t annules = 0;
    std::size_t partis = 0;
    std::size_t legaux_changes = 0;
    std::size_t apres = 0;  // annulés, avec un nouvel événement après la date prévue
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        INFO("personne " << p.value());
        const auto g = groupes[p];
        const bool parti = pop.get<episodes::State>()[g.back()] == EpisodeState::Retirement;
        // Début du premier épisode ouvert en 2027 : changement de situation, ou départ.
        const auto premier = std::ranges::find_if(
            g, [&](EpisodeId e) { return pop.get<episodes::Start>()[e] > le(2027, 1, 1); });
        const bool change = premier != g.end() && pop.get<episodes::State>()[*premier] != EpisodeState::Retirement;
        if (p.value() >= kN) {
            CHECK(parti);
            CHECK(pop.get<episodes::Start>()[g.back()] == le(2027, 7, 1));
            legaux_changes += change ? 1U : 0U;
        } else if (parti) {
            ++partis;
            CHECK_FALSE(change);
            CHECK(pop.get<episodes::Start>()[g.back()] == le(2027, 7, 1));
            CHECK(anticipe(pop, p));
        } else {
            ++annules;
            REQUIRE(change);
            CHECK(pop.get<episodes::Start>()[*premier] < le(2027, 7, 1));
            CHECK_FALSE(pop.get<episodes::End>()[g.back()].has_value());
            // Réexaminé à la fin de l'année : 2027 validée par l'emploi, il repart dès janvier.
            CHECK(depart(pop, p) >= le(2028, 1, 1));
            CHECK(anticipe(pop, p));
            apres += pop.get<episodes::Start>()[g.back()] > le(2027, 7, 1) ? 1U : 0U;
        }
    }
    INFO(partis << " partis, " << annules << " annulés, " << legaux_changes << " départs légaux après un changement");
    CHECK(partis > kN / 4);
    CHECK(annules > kN / 3);
    CHECK(legaux_changes > kN / 3);
    CHECK(apres > annules / 2);
}

TEST_CASE("carrière longue : effet au régime général après un départ à l'âge de la catégorie active",
          "[fast][engine][effet_rg][carriere_longue]") {
    // Né le 10/3/1968, salarié à 15 ans, puis agent actif dès 2000. Il part le 1er janvier 2027 à
    // l'âge de sa catégorie, sans décote. Le régime général lui est ouvert depuis ses 58 ans pour
    // carrière longue ; l'effet attend pourtant le 1er janvier suivant : la carrière de l'année du
    // départ n'est qu'une projection (engine/departure.hpp).
    Population pop{2027y};
    const PersonId p =
        personne(pop, le(1968, 3, 10), {{le(1983, 7, 1)}, {le(2000, 1, 1), EpisodeState::EmploymentFpActive}});
    pop = rejouer(std::move(pop));
    CHECK(depart(pop, p) == le(2027, 1, 1));
    CHECK_FALSE(anticipe(pop, p));
    CHECK_FALSE(effet_rg(pop, p).has_value());
    simuler(pop, 2027y);
    REQUIRE(effet_rg(pop, p) == le(2028, 1, 1));
    SECTION("la pension prend effet le 1er janvier 2028") {
        simuler(pop, 2028y);
        CHECK(pop.get<pensions::Start>()[pension(pop, p, Regime::Rg)] == le(2028, 1, 1));
        CHECK_FALSE(anticipe(pop, p));  // le départ, lui, n'était pas anticipé
    }
    SECTION("oublié, l'effet est signalé par l'audit") {
        pop.get_mut<persons::PlannedEffetRg>()[p] = std::nullopt;
        const legislation::ContexteRg& ctx = reference_legislation();
        REQUIRE(simulate(pop, make_annual_scheduler(quiet_params(), ctx),
                         SimulationOptions{.seed = kSeed, .last_year = 2028y, .validate = ValidateEachYear::Yes})
                    .has_value());
        CHECK(legislation::audit_legislation(pop, ctx) ==
              std::vector<legislation::AuditFinding>{{legislation::AuditKind::EffetRgMismatch, p, 2028y}});
    }
}

TEST_CASE("carrière longue : la RAFP, plus tardive, ne compte pas dans le plafond du minimum contributif",
          "[fast][engine][carriere_longue]") {
    // Né le 10/6/1969, débuts à 20 ans le 1/7/1989, petit salaire privé, puis agent sédentaire dès
    // 2008 ; une année d'inactivité. 1989 : 6 000 €, trois trimestres de 1 522,50 €. 171 trimestres
    // cotisés à la fin de 2032 (3 + 42 × 4), 172 au 1er mars 2033 (59 jours de services, arrondis à
    // un trimestre) : départ ce jour-là pour carrière longue (63 ans), régime général compris. L'âge
    // légal, 64 ans, vient le 10 juin : RAFP au 1er juillet de la même année.
    // Le salaire public place les pensions juste sous le plafond : le complément servi est moindre
    // que la rente RAFP, qui l'annulerait si elle comptait.
    Population pop{2033y};
    const PersonId p = personne(pop, le(1969, 6, 10),
                                {{le(1989, 7, 1), kPrive, Cents{1'200'000}},
                                 {le(1995, 1, 1), EpisodeState::Inactivity, Cents{0}},
                                 {le(1996, 1, 1), kPrive, Cents{1'200'000}},
                                 {le(2008, 1, 1), EpisodeState::EmploymentFpSedentaire, Cents{3'400'000}}});
    pop = rejouer(std::move(pop));
    REQUIRE(depart(pop, p) == le(2033, 3, 1));
    simuler(pop, 2033y);  // l'audit recalcule le minimum avec les pensions dues au 1er mars
    const PensionId rg = pension(pop, p, Regime::Rg);
    const PensionId rafp = pension(pop, p, Regime::Rafp);
    CHECK(pop.get<pensions::Start>()[rg] == le(2033, 3, 1));
    CHECK(pop.get<pensions::Start>()[rafp] == le(2033, 7, 1));
    CHECK(pop.get<pensions::MinimumAmount>()[rg] > Cents{0});
    CHECK(pop.get<pensions::AmountAtStart>()[rafp] > pop.get<pensions::MinimumAmount>()[rg]);
}

TEST_CASE("validate : marque d'un départ pour carrière longue", "[fast][population][carriere_longue]") {
    Population pop = trois().pop;
    const PersonId sans = PersonId{0};
    REQUIRE(validate(pop).empty());
    const auto violation = [&] {
        const auto v = validate(pop);
        REQUIRE(v.size() == 1);
        CHECK(v.front().invariant == InvariantId::DepartAnticipeInconsistent);
    };
    SECTION("ni parti, ni départ planifié") {
        pop.get_mut<persons::PlannedRetirement>()[sans] = std::nullopt;
        pop.get_mut<persons::PlannedEffetRg>()[sans] = std::nullopt;
        violation();
    }
    SECTION("sans début d'activité") {
        pop.get_mut<persons::DebutActivite>()[sans] = std::nullopt;
        violation();
    }
}

TEST_CASE("ouverture : l'âge abaissé d'une carrière longue, nécessaire et non suffisant", "[fast][engine][carriere_longue]") {
    legislation::LotOuverture lot;
    const Date naissance = le(1967, 3, 10);
    lot.ajouter(PersonId{0}, naissance, le(2027, 4, 1));  // sans début d'activité
    lot.ajouter(PersonId{1}, naissance, le(2027, 4, 1));
    lot.carriere_longue(reference_legislation(), naissance, le(2027, 4, 1), DebutAvant::Ans18);
    lot.ajouter(PersonId{2}, naissance, le(2027, 3, 1));
    lot.carriere_longue(reference_legislation(), naissance, le(2027, 3, 1), DebutAvant::Ans18);
    lot.ajouter(PersonId{3}, naissance, le(2031, 4, 1));  // 64 ans : l'âge légal
    lot.carriere_longue(reference_legislation(), naissance, le(2031, 4, 1), DebutAvant::Ans18);
    REQUIRE(lot.executer(reference_legislation()).has_value());
    CHECK_FALSE(lot.atteint(0));
    CHECK(lot.atteint(1));
    CHECK(lot.carriere_longue_seule(1));
    CHECK_FALSE(lot.atteint(2));
    CHECK(lot.atteint(3));
    CHECK_FALSE(lot.carriere_longue_seule(3));
}

TEST_CASE("ouverture : né avant la première année des barèmes, début d'activité connu", "[fast][engine][carriere_longue]") {
    // Les barèmes commencent en 1901. Un assuré né avant a commencé à travailler après : l'essai de
    // son âge ne doit pas demander le coefficient de revalorisation de son année de naissance.
    for (const int annee : {1890, 1899, 1900, 1901}) {
        CAPTURE(annee);
        const Date naissance = le(annee, 4, 17);
        legislation::LotOuverture lot;
        for (const int age : {55, 59, 60, 65}) {
            lot.ajouter(PersonId{static_cast<PersonId::rep>(age)}, naissance, le(annee + age, 5, 1));
            lot.carriere_longue(reference_legislation(), naissance, le(annee + age, 5, 1), DebutAvant::Ans16);
        }
        REQUIRE(lot.executer(reference_legislation()).has_value());
        CHECK_FALSE(lot.atteint(0));
        CHECK_FALSE(lot.atteint(1));
        CHECK(lot.atteint(2));  // 60 ans : l'âge légal, seul
        CHECK_FALSE(lot.carriere_longue_seule(2));
        CHECK(lot.atteint(3));
    }
}
