// Retraite additionnelle de la fonction publique (J4, tâche 7) : la règle par les deux
// backends (cas P2, P4 et P5 de docs/sources-J4.md, § 9, avec les barèmes publiés), le double
// natif, la projection des barèmes, la date d'effet, puis des carrières écrites à la main,
// rejouées et simulées. Les mêmes cas types sont testés par Clerk
// (legislation/fonction_publique/tests/test_fp_rafp.catala_fr).

#include "support/engine_support.hpp"
#include "support/population_gen.hpp"

#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/native_backend.hpp"
#include "microsim/legislation/rafp.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace microsim::legislation;
using namespace std::chrono;

constexpr Date date(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

/// Barèmes publiés.
const BaremesRg& publies() {
    static const BaremesRg b = [] {
        auto r = charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
        REQUIRE(r.has_value());
        return *std::move(r);
    }();
    return b;
}

constexpr PersonId kP{0};

template <class B>
CentiPoints points_de(const B& backend, Year annee, Cents traitement, Cents primes) {
    std::vector<CentiPoints> points(1, CentiPoints{-1});
    REQUIRE(backend
                .acquisition_rafp(annee, AcquisitionRafpIn{std::vector{kP}, std::vector{traitement}, std::vector{primes}},
                                  AcquisitionRafpOut{points})
                .has_value());
    return points.front();
}

struct Liquidation {
    StatutLiquidation statut;
    Date ouverture;
    Taux majoration;
    Cents rente;
    Cents capital;
};

template <class B>
Liquidation liquide(const B& backend, Date naissance, Date admission, Date effet, CentiPoints points) {
    std::vector<StatutLiquidation> statut(1);
    std::vector<Date> ouverture(1);
    std::vector<Taux> majoration(1);
    std::vector<Cents> rente(1);
    std::vector<Cents> capital(1);
    REQUIRE(backend
                .liquidation_rafp(LiquidationRafpIn{std::vector{kP}, std::vector{naissance}, std::vector{admission},
                                                    std::vector{effet}, std::vector{points}},
                                  LiquidationRafpOut{statut, ouverture, majoration, rente, capital})
                .has_value());
    return {statut[0], ouverture[0], majoration[0], rente[0], capital[0]};
}

template <class B>
Cents rente_de(const B& backend, Year annee, CentiPoints points, Taux majoration) {
    std::vector<Cents> rente(1);
    REQUIRE(backend
                .service_rafp(annee, ServiceRafpIn{std::vector{kP}, std::vector{points}, std::vector{majoration}},
                              ServiceRafpOut{rente})
                .has_value());
    return rente.front();
}

constexpr Taux kUn{100'000};

}  // namespace

TEMPLATE_TEST_CASE("RAFP : cas types P2, P4 et P5", "[fast][legislation][fonction_publique][rafp]", CatalaBackend,
                   NativeBackend) {
    const TestType backend{publies()};
    SECTION("P4 : points au plafond de 20 % du traitement") {
        // 33 600 € de traitement, 10 000 € de primes : assiette 6 720 €, cotisation 672 €.
        const auto points = [&](int y) { return points_de(backend, Year{y}, Cents{3'360'000}, Cents{1'000'000}); };
        CHECK(points(2005) == CentiPoints{67'200});
        CHECK(points(2006) == CentiPoints{66'077});
        CHECK(points(2007) == CentiPoints{65'229});
        CHECK(points(2015) == CentiPoints{58'680});
        CHECK(points(2025) == CentiPoints{46'686});
        // Huit mois de 2026.
        CHECK(points_de(backend, Year{2026}, Cents{2'240'000}, Cents{666'667}) == CentiPoints{30'693});
        // Primes sous le plafond : 3 000 € → cotisation 300 €.
        CHECK(points_de(backend, Year{2005}, Cents{3'360'000}, Cents{300'000}) == CentiPoints{30'000});
        CHECK(points_de(backend, Year{2005}, Cents{3'360'000}, Cents{0}) == CentiPoints{0});
    }
    SECTION("P4 : rente à l'âge légal, 62 ans 9 mois") {
        const Date ne = date(1963, 11, 20);
        const Date effet = date(2026, 9, 1);
        const Liquidation l = liquide(backend, ne, effet, effet, CentiPoints{1'257'230});
        CHECK(l.statut == StatutLiquidation::Liquidee);
        CHECK(l.ouverture == effet);  // âge légal le 20/8, admission le 1/9
        CHECK(l.majoration == Taux{103'000});  // 1 + 0,04 × 9 / 12
        CHECK(l.rente == Cents{6'120});         // 12 572,30 × 0,05671 × 1,03 / 12 = 61,197…
        CHECK(l.capital == Cents{0});
        CHECK(rente_de(backend, Year{2026}, CentiPoints{1'257'230}, l.majoration) == l.rente);
        // Un mois plus tôt, l'âge légal n'est pas atteint.
        const Liquidation tot = liquide(backend, ne, date(2026, 8, 1), date(2026, 8, 1), CentiPoints{1'257'230});
        CHECK(tot.statut == StatutLiquidation::DroitNonOuvert);
        CHECK(tot.ouverture == date(2026, 8, 20));
        CHECK(tot.rente == Cents{0});
        CHECK(tot.capital == Cents{0});
    }
    SECTION("P2 : une active attend l'âge légal, 63 ans 9 mois") {
        const Date ne = date(1968, 12, 15);
        const Date depart = date(2026, 10, 1);
        const Liquidation l = liquide(backend, ne, depart, date(2032, 10, 1), CentiPoints{600'000});
        CHECK(l.statut == StatutLiquidation::Liquidee);
        CHECK(l.ouverture == date(2032, 9, 15));
        CHECK(l.majoration == Taux{107'000});  // 1,04 + 0,04 × 9 / 12
        CHECK(liquide(backend, ne, depart, depart, CentiPoints{600'000}).statut == StatutLiquidation::DroitNonOuvert);
        CHECK(liquide(backend, ne, depart, date(2032, 9, 1), CentiPoints{600'000}).statut ==
              StatutLiquidation::DroitNonOuvert);
    }
    SECTION("admission après l'âge légal : elle décide de l'ouverture") {
        const Date ne = date(1963, 11, 20);
        CHECK(liquide(backend, ne, date(2028, 3, 1), date(2028, 2, 1), CentiPoints{600'000}).statut ==
              StatutLiquidation::DroitNonOuvert);
        const Liquidation l = liquide(backend, ne, date(2028, 3, 1), date(2028, 3, 1), CentiPoints{600'000});
        CHECK(l.ouverture == date(2028, 3, 1));
        CHECK(l.majoration == Taux{109'000});  // 64 ans 3 mois : 1,08 + 0,04 × 3 / 12
    }
    SECTION("P5 : capital sous 5 125 points") {
        // 4 000 points à 62 ans 9 mois : 4 000 × 0,05671 × 1,03 × 26,53 = 6 198,61 €.
        const Date effet = date(2026, 9, 1);
        const Liquidation l = liquide(backend, date(1963, 11, 20), effet, effet, CentiPoints{400'000});
        CHECK(l.capital == Cents{619'861});
        CHECK(l.rente == Cents{0});
        // Exemples publiés : 4 853 points à 62 ans 9 mois en 2025 (ERAFP, rapport annuel 2025),
        // 4 448 points à 64 ans (ERAFP), 4 400 à 63 ans (Service-Public).
        const Date juin = date(2025, 6, 1);
        CHECK(liquide(backend, date(1962, 9, 1), juin, juin, CentiPoints{485'300}).capital == Cents{741'702});
        const Liquidation a = liquide(backend, date(1962, 9, 1), effet, effet, CentiPoints{444'800});
        CHECK(a.capital == Cents{696'593});
        const Liquidation b = liquide(backend, date(1963, 9, 1), effet, effet, CentiPoints{440'000});
        CHECK(b.capital == Cents{683'536});
    }
    SECTION("seuil : un centième de point sépare la rente du capital") {
        const Date effet = date(2026, 9, 1);
        // Né en 1964 : l'âge légal n'est pas atteint à 62 ans.
        CHECK(liquide(backend, date(1964, 9, 1), effet, effet, CentiPoints{512'500}).statut == StatutLiquidation::DroitNonOuvert);
        const Date agee = date(1963, 11, 20);
        const Liquidation rente = liquide(backend, agee, effet, effet, CentiPoints{512'500});
        CHECK(rente.rente == Cents{2'495});  // 5 125 × 0,05671 × 1,03 / 12 = 24,946…
        CHECK(rente.capital == Cents{0});
        const Liquidation capital = liquide(backend, agee, effet, effet, CentiPoints{512'499});
        CHECK(capital.rente == Cents{0});
        CHECK(capital.capital == Cents{794'195});  // 5 124,99 × 0,05671 × 1,03 × 26,53
    }
    SECTION("valeurs absentes du barème") {
        std::vector<CentiPoints> points(1);
        const std::vector un{Cents{100'000}};
        const BatchResult r = backend.acquisition_rafp(Year{2004}, AcquisitionRafpIn{std::vector{kP}, un, un},
                                                       AcquisitionRafpOut{points});
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error() == std::vector<LegislationFailure>{{kP, LegislationError::MissingBareme}});
    }
}

TEMPLATE_TEST_CASE("RAFP : les leviers de l'âge légal s'y appliquent", "[fast][legislation][fonction_publique][rafp]",
                   CatalaBackend, NativeBackend) {
    ReformeRg reforme;
    reforme.decalage_age_ouverture_droits = months{12};
    reforme.decalage_aod_nes_a_partir_du = date(1963, 1, 1);
    reforme.decalage_aod_effet_a_partir_du = date(2026, 9, 1);
    const TestType backend{publies(), reforme};
    const auto ouverture = [&](Date naissance, Date effet) {
        return liquide(backend, naissance, date(2020, 1, 1), effet, CentiPoints{600'000}).ouverture;
    };
    CHECK(ouverture(date(1963, 11, 20), date(2026, 9, 1)) == date(2027, 8, 20));
    CHECK(ouverture(date(1963, 11, 20), date(2026, 8, 1)) == date(2026, 8, 20));  // effet antérieur
    CHECK(ouverture(date(1962, 12, 20), date(2026, 9, 1)) == date(2025, 6, 20));  // génération antérieure
}

TEMPLATE_TEST_CASE("RAFP : refus", "[fast][legislation][fonction_publique][rafp]", TestLegislation,
                   NativeTestLegislation) {
    const TestType loi;
    const ContexteRg& ctx = loi.context();
    SECTION("points d'une année avant 2005, même si le barème projeté a une valeur") {
        const std::vector un{Cents{100'000}};
        std::vector<CentiPoints> points(1);
        const BatchResult r = ctx.backend.acquisition_rafp(
            Year{2004}, AcquisitionRafpIn{std::vector{kP}, un, un}, AcquisitionRafpOut{points});
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error() == std::vector<LegislationFailure>{{kP, LegislationError::AssertionFailed}});
    }
    SECTION("lot : une date antérieure à l'ouverture n'est un échec que pour la personne") {
        const Date ne = date(1968, 12, 15);  // âge légal le 15/9/2032
        LotLiquidationRafp lot;
        lot.ajouter(PersonId{3}, ne, date(2026, 10, 1), date(2032, 10, 1), CentiPoints{600'000});
        lot.ajouter(PersonId{4}, ne, date(2026, 10, 1), date(2032, 9, 1), CentiPoints{600'000});
        const BatchResult r = lot.executer(ctx);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error() == std::vector<LegislationFailure>{{PersonId{4}, LegislationError::DroitNonOuvert}});
        CHECK(lot.prestation(0).rente > Cents{0});
    }
}

TEST_CASE("RAFP : double natif = Catala, entrées aléatoires", "[fast][legislation][fonction_publique][rafp]") {
    const CatalaBackend catala{publies()};
    const NativeBackend natif{publies()};
    std::size_t echecs = 0;
    std::size_t lots = 0;
    const auto montant = [] {
        return Cents{*rc::gen::weightedOneOf<std::int64_t>(
            {{30, rc::gen::inRange<std::int64_t>(0, 12'000'000)},
             {1, rc::gen::element<std::int64_t>(-1, 0, 10'000'000'000, 10'000'000'001, 900'000'000'000'000)}})};
    };
    CHECK(rc::check("acquisition_rafp", [&] {
        const Year annee{*rc::gen::inRange(2003, 2029)};
        const auto n = *rc::gen::inRange<std::size_t>(1, 8);
        std::vector<PersonId> person;
        std::vector<Cents> traitement;
        std::vector<Cents> primes;
        for (std::size_t i = 0; i < n; ++i) {
            person.push_back(PersonId{static_cast<PersonId::rep>(i)});
            traitement.push_back(montant());
            primes.push_back(montant());
        }
        std::vector<CentiPoints> c(n);
        std::vector<CentiPoints> m(n);
        const AcquisitionRafpIn in{person, traitement, primes};
        const BatchResult rc_ = catala.acquisition_rafp(annee, in, AcquisitionRafpOut{c});
        const BatchResult rn = natif.acquisition_rafp(annee, in, AcquisitionRafpOut{m});
        RC_ASSERT(rc_.has_value() == rn.has_value());
        ++lots;
        if (!rc_) {
            ++echecs;
            RC_ASSERT(rc_.error() == rn.error());
            return;
        }
        RC_ASSERT(c == m);
    }));
    CHECK(rc::check("service_rafp", [&] {
        const Year annee{*rc::gen::inRange(2003, 2029)};
        const auto n = *rc::gen::inRange<std::size_t>(1, 8);
        std::vector<PersonId> person;
        std::vector<CentiPoints> points;
        std::vector<Taux> majoration;
        for (std::size_t i = 0; i < n; ++i) {
            person.push_back(PersonId{static_cast<PersonId::rep>(i)});
            points.push_back(CentiPoints{*rc::gen::weightedOneOf<std::int64_t>(
                {{30, rc::gen::inRange<std::int64_t>(1, 4'000'000)},
                 {1, rc::gen::element<std::int64_t>(-5, 0, 10'000'000'000'000, 10'000'000'000'001)}})});
            majoration.push_back(Taux{*rc::gen::weightedOneOf<std::int32_t>(
                {{30, rc::gen::inRange<std::int32_t>(100'000, 200'000)},
                 {1, rc::gen::element<std::int32_t>(99'999, 0, 1'000'000, 1'000'001)}})});
        }
        std::vector<Cents> c(n);
        std::vector<Cents> m(n);
        const ServiceRafpIn in{person, points, majoration};
        const BatchResult rc_ = catala.service_rafp(annee, in, ServiceRafpOut{c});
        const BatchResult rn = natif.service_rafp(annee, in, ServiceRafpOut{m});
        RC_ASSERT(rc_.has_value() == rn.has_value());
        ++lots;
        if (!rc_) {
            ++echecs;
            RC_ASSERT(rc_.error() == rn.error());
            return;
        }
        RC_ASSERT(c == m);
    }));
    INFO(echecs << " lots en échec sur " << lots);
    CHECK(echecs > 0);
    CHECK(echecs < lots);
}

TEST_CASE("RAFP : projection des valeurs du point", "[fast][legislation][fonction_publique][rafp]") {
    const macro::IndicesMacro indices{cor_hypotheses(), Year{1990}, Year{2070}};
    const auto b = baremes_depuis_hypotheses(publies(), indices, Year{2000}, Year{2070});
    REQUIRE(b.has_value());
    const auto valeurs = [&](int y) { return valeurs_rafp_en_vigueur(b->rafp.valeurs, date(y, 1, 1)).value(); };
    // De 2005, première année du régime, à 2026 : les valeurs publiées (docs/sources-J4.md, § 7).
    CHECK(valeurs(2005) == ValeursRafpDatees{date(2005, 1, 1), ValeurPointRafp{100'000}, ValeurPointRafp{4'000}});
    CHECK(valeurs(2023) == ValeursRafpDatees{date(2023, 1, 1), ValeurPointRafp{134'660}, ValeurPointRafp{5'036}});
    REQUIRE(publies().rafp.valeurs.size() == 23);  // une par an, deux en 2016
    for (const ValeursRafpDatees& v : publies().rafp.valeurs) {
        CHECK(valeurs_rafp_en_vigueur(b->rafp.valeurs, v.effet) == v);
    }
    CHECK_FALSE(valeurs_rafp_en_vigueur(b->rafp.valeurs, date(2004, 12, 31)).has_value());
    CHECK(valeurs(2026) == ValeursRafpDatees{date(2026, 1, 1), ValeurPointRafp{145'960}, ValeurPointRafp{5'671}});
    CHECK(valeurs_rafp_en_vigueur(b->rafp.valeurs, date(2026, 12, 31))->effet == date(2026, 1, 1));
    // Ensuite, les prix de l'année précédente ; rendement constant de 3,89 %.
    const ValeursRafpDatees v = valeurs(2050);
    const double prix = indices.prix(Year{2049}) / indices.prix(Year{2025});
    CHECK(v.acquisition == ValeurPointRafp{static_cast<ValeurPointRafp::rep>(std::llround(145'960 * prix))});
    CHECK(v.service == ValeurPointRafp{static_cast<ValeurPointRafp::rep>(std::llround(5'671 * prix))});
    CHECK(b->rafp.majoration.size() == publies().rafp.majoration.size());
    CHECK(b->rafp.capital.size() == publies().rafp.capital.size());
    CHECK(b->rafp.capital_conjoint.size() == publies().rafp.capital_conjoint.size());
}

namespace {

/// Date d'effet dans l'année t d'une seule personne.
std::optional<Date> effet_de(const ContexteRg& ctx, Date naissance, std::optional<Date> deces, Date admission, int t) {
    Population pop{Year{2100}};
    const PersonId p = add_person(pop, add_household(pop), naissance, deces);
    std::vector<std::optional<Date>> effet;
    const std::vector<AttenteRafp> attente{{p, admission}};
    REQUIRE(dater_rafp(ctx, pop.get<persons::BirthDate>(), pop.get<persons::DeathDate>(), attente, Year{t}, effet)
                .has_value());
    REQUIRE(effet.size() == 1);
    return effet.front();
}

}  // namespace

TEST_CASE("RAFP : date d'effet", "[fast][legislation][fonction_publique][rafp]") {
    const ContexteRg& ctx = reference_legislation();
    const Date p2 = date(1968, 12, 15);  // âge légal : 63 ans 9 mois, le 15/9/2032
    const Date depart = date(2026, 10, 1);
    const Date due = date(2032, 10, 1);
    SECTION("active partie avant l'âge légal : elle attend") {
        for (int t = 2026; t < 2032; ++t) {
            CHECK_FALSE(effet_de(ctx, p2, std::nullopt, depart, t).has_value());
        }
        CHECK(effet_de(ctx, p2, std::nullopt, depart, 2032) == due);
    }
    SECTION("âge atteint un 1er du mois : ce jour-là") {
        CHECK(effet_de(ctx, date(1968, 12, 1), std::nullopt, depart, 2032) == date(2032, 9, 1));
    }
    SECTION("départ après l'âge légal : le jour du départ") {
        CHECK(effet_de(ctx, p2, std::nullopt, date(2034, 3, 1), 2034) == date(2034, 3, 1));
        CHECK_FALSE(effet_de(ctx, p2, std::nullopt, date(2034, 3, 1), 2033).has_value());
    }
    SECTION("un décès avant l'effet, ou ce jour-là, l'empêche") {
        CHECK_FALSE(effet_de(ctx, p2, date(2031, 5, 2), depart, 2032).has_value());
        CHECK_FALSE(effet_de(ctx, p2, date(2032, 9, 30), depart, 2032).has_value());
        CHECK_FALSE(effet_de(ctx, p2, due, depart, 2032).has_value());
        CHECK(effet_de(ctx, p2, date(2032, 10, 2), depart, 2032) == due);
    }
    SECTION("réforme datée : l'âge relevé en cours d'année ne reprend pas un droit déjà ouvert") {
        ReformeRg r;
        r.decalage_age_ouverture_droits = months{12};
        r.decalage_aod_effet_a_partir_du = date(2032, 11, 1);
        const NativeTestLegislation reforme{r};
        CHECK(effet_de(reforme.context(), p2, std::nullopt, depart, 2032) == due);
        // Deux mois plus jeune : l'âge n'est atteint qu'après la réforme.
        CHECK_FALSE(effet_de(reforme.context(), date(1969, 2, 15), std::nullopt, depart, 2032).has_value());
    }
}

// --- Carrières rejouées puis simulées ----------------------------------------------

namespace {

/// Tous les agents au SRE, 25 % de primes : l'assiette est au plafond.
template <class Legislation>
const ContexteRg& etat() {
    static const Legislation l;
    static const ContexteRg ctx = [] {
        ContexteRg c = l.context();
        c.parts_fp.sre.fill(Taux{100'000});
        return c;
    }();
    return ctx;
}

struct Agent {
    Date naissance;
    Date recrutement;
    Date depart;
    EpisodeState etat;
    Cents salaire;
    std::optional<Date> deces{};
};

PersonId ajouter(Population& pop, const Agent& a) {
    const PersonId p = add_person(pop, add_household(pop), a.naissance, a.deces);
    add_episode(pop, p, a.recrutement, a.depart, a.etat, a.salaire);
    add_episode(pop, p, a.depart, a.deces, EpisodeState::Retirement, Cents{0});
    return p;
}

std::vector<PensionId> prestations(const Population& pop, PersonId p) {
    std::vector<PensionId> out;
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Person>()[r] == p && pop.get<pensions::Regime>()[r] == Regime::Rafp) {
            out.push_back(r);
        }
    }
    return out;
}

CentiPoints total_points(const Population& pop, PersonId p) {
    return totaliser_points_rafp(pop.get<droits_fp::Person>(), pop.get<droits_fp::PointsRafp>(),
                                 pop.size<Persons>())[p.value()];
}

void controler(const Population& pop, const ContexteRg& ctx) {
    CHECK(describe(validate(pop)) == describe(std::vector<Violation>{}));
    CHECK(describe(validate_droits(pop)) == describe(std::vector<Violation>{}));
    CHECK(audit_legislation(pop, ctx).empty());
}

Population rejouer(Population pop, const ContexteRg& ctx) {
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, ctx, DepartureParams{}, rng::Seed{0},
                            rng::Replication{0});
    REQUIRE(r.has_value());
    controler(*r, ctx);
    return std::move(*r);
}

void simuler(Population& pop, const ContexteRg& ctx, Year last_year) {
    const EngineParams params = quiet_params();
    const AnnualScheduler scheduler = make_annual_scheduler(params, ctx);
    const auto r = simulate(pop, scheduler, SimulationOptions{.seed = rng::Seed{20201}, .last_year = last_year});
    INFO((r ? std::string{"ok"} : describe(r.error().violations)));
    REQUIRE(r.has_value());
}

constexpr Cents k24000{2'400'000};
constexpr Cents k48000{4'800'000};
constexpr auto kSedentaire = EpisodeState::EmploymentFpSedentaire;
constexpr auto kActif = EpisodeState::EmploymentFpActive;

}  // namespace

// Valeurs du point des barèmes de test (inflation de 1,5 % à partir de 2021) : acquisition
// 1,4596 / 1,015^5 = 1,35489 jusqu'en 2021 ; service 0,05264 jusqu'en 2021, 0,05343 en 2022,
// 0,05423 en 2023, 0,05505 en 2024, 0,05587 en 2025.
//
// Salaire 24 000 € : traitement 18 000 €, plafond 3 600 €, cotisation 360 €, 265,70 points par
// année pleine. Salaire 48 000 € : 531,41 points.

TEMPLATE_TEST_CASE("RAFP : rejeu, prestations avant T0", "[fast][legislation][fonction_publique][rafp][effet_rg]",
                   TestLegislation, NativeTestLegislation) {
    const ContexteRg& ctx = etat<TestType>();
    Population pop{Year{2020}};
    const Date ne = date(1957, 6, 15);  // 62 ans le 15/6/2019
    const Date juillet = date(2019, 7, 1);
    // Partis à 62 ans : 14 années pleines depuis 2005 et 181 jours de 2019.
    const PersonId petit = ajouter(pop, {ne, date(1990, 1, 1), juillet, kSedentaire, k24000});
    const PersonId grand = ajouter(pop, {ne, date(1990, 1, 1), juillet, kSedentaire, k48000});
    // Partis actifs à 57 ans, le 1/7/2014 ; l'un meurt avant l'âge légal.
    const PersonId actif = ajouter(pop, {ne, date(1985, 1, 1), date(2014, 7, 1), kActif, k48000});
    const PersonId defunt =
        ajouter(pop, {ne, date(1985, 1, 1), date(2014, 7, 1), kActif, k48000, date(2016, 3, 10)});
    // Services antérieurs à 2005 : aucun point.
    const PersonId ancien = add_person(pop, add_household(pop), ne);
    add_episode(pop, ancien, date(1980, 1, 1), date(2004, 12, 31), kSedentaire, k48000);
    add_episode(pop, ancien, date(2004, 12, 31), juillet, EpisodeState::EmploymentPrivate, k24000);
    add_episode(pop, ancien, juillet, std::nullopt, EpisodeState::Retirement, Cents{0});
    // Un an de services seulement : rétabli au régime général, il garde ses points.
    const PersonId retabli = add_person(pop, add_household(pop), ne);
    add_episode(pop, retabli, date(1976, 1, 1), date(2009, 1, 1), EpisodeState::EmploymentPrivate, k24000);
    add_episode(pop, retabli, date(2009, 1, 1), date(2010, 1, 1), kSedentaire, k24000);
    add_episode(pop, retabli, date(2010, 1, 1), juillet, EpisodeState::EmploymentPrivate, k24000);
    add_episode(pop, retabli, juillet, std::nullopt, EpisodeState::Retirement, Cents{0});

    const Population r = rejouer(std::move(pop), ctx);
    const auto ligne = [&](PersonId p) {
        const std::vector<PensionId> l = prestations(r, p);
        REQUIRE(l.size() == 1);
        return l.front();
    };
    {
        // 14 × 265,70 + 131,76 = 3 851,56 points ; × 0,05264 × 27,11 = 5 496,45 €.
        const PensionId q = ligne(petit);
        CHECK(r.get<pensions::Points>()[q] == CentiPoints{385'156});
        CHECK(r.get<pensions::Start>()[q] == juillet);
        CHECK(r.get<pensions::Coefficient>()[q] == kUn);
        CHECK(r.get<pensions::Capital>()[q] == Cents{549'645});
        CHECK(r.get<pensions::MonthlyAmount>()[q] == Cents{0});
        CHECK(r.get<pensions::AmountAtStart>()[q] == Cents{0});
        CHECK(r.get<pensions::Kind>()[q] == PensionKind::DroitPropre);
        CHECK(r.get<pensions::Origin>()[q] == petit);
    }
    {
        // 14 × 531,41 + 263,52 = 7 703,26 points ; × 0,05264 / 12 = 33,79 € par mois.
        const PensionId q = ligne(grand);
        CHECK(r.get<pensions::Points>()[q] == CentiPoints{770'326});
        CHECK(r.get<pensions::Capital>()[q] == Cents{0});
        CHECK(r.get<pensions::AmountAtStart>()[q] == Cents{3'379});
        CHECK(r.get<pensions::MonthlyAmount>()[q] == Cents{3'379});
        CHECK(r.get<pensions::BaseAmount>()[q] == Cents{3'379});
        CHECK(r.get<pensions::BaseAmountTauxPlein>()[q] == Cents{3'379});
    }
    // L'actif attend l'âge légal, cinq ans après son départ. Ses points sont moins nombreux.
    CHECK(r.get<pensions::Start>()[ligne(actif)] == juillet);
    CHECK(r.get<pensions::Points>()[ligne(actif)] == total_points(r, actif));
    CHECK(r.get<pensions::Capital>()[ligne(actif)] > Cents{0});  // 5 046 points
    // Le mort n'a rien liquidé ; ses points restent dans DroitsFp.
    CHECK(prestations(r, defunt).empty());
    CHECK(total_points(r, defunt) == total_points(r, actif));
    CHECK(total_points(r, defunt) > CentiPoints{0});
    CHECK(prestations(r, ancien).empty());
    CHECK(total_points(r, ancien) == CentiPoints{0});
    // 265,70 × 0,05264 × 27,11 = 379,17 €, le jour où sa pension du régime général prend effet.
    CHECK(r.get<pensions::Capital>()[ligne(retabli)] == Cents{37'917});
    CHECK(r.get<pensions::Start>()[ligne(retabli)] == juillet);
    // Aucun point avant 2005.
    for (const DroitsFpId d : r.table<DroitsFp>().row_ids()) {
        CHECK((r.get<droits_fp::PointsRafp>()[d] > CentiPoints{0}) == (r.get<droits_fp::Year>()[d] >= Year{2005}));
    }

    // Service : la rente suit la valeur du point, le capital ne change plus.
    Population suite = r;
    simuler(suite, ctx, Year{2022});
    controler(suite, ctx);
    CHECK(suite.get<pensions::MonthlyAmount>()[ligne(grand)] == Cents{3'481});  // 0,05423 en 2023
    CHECK(suite.get<pensions::BaseAmount>()[ligne(grand)] == Cents{3'481});
    CHECK(suite.get<pensions::BaseAmountTauxPlein>()[ligne(grand)] == Cents{3'481});
    CHECK(suite.get<pensions::AmountAtStart>()[ligne(grand)] == Cents{3'379});
    CHECK(suite.get<pensions::Capital>()[ligne(petit)] == Cents{549'645});
    CHECK(suite.get<pensions::MonthlyAmount>()[ligne(petit)] == Cents{0});
    CHECK(prestations(suite, petit).size() == 1);
    CHECK(prestations(suite, defunt).empty());
}

TEST_CASE("RAFP : le rejeu compte chaque année passée à sa valeur publiée",
          "[fast][legislation][fonction_publique][rafp][historique]") {
    const TestLegislation cor{{}, cor_hypotheses()};
    ContexteRg ctx = cor.context();
    ctx.parts_fp.sre.fill(Taux{100'000});
    Population pop{Year{2020}};
    const PersonId p = ajouter(pop, {date(1956, 6, 15), date(1990, 1, 1), date(2018, 7, 1), kSedentaire, k48000});
    const Population r = rejouer(std::move(pop), ctx);
    // Assiette au plafond : 20 % du traitement, cotisés à 10 %. Valeurs d'acquisition au 1er janvier.
    std::size_t annees = 0;
    for (const DroitsFpId d : r.table<DroitsFp>().row_ids()) {
        const int annee = static_cast<int>(r.get<droits_fp::Year>()[d]);
        const auto points = static_cast<double>(r.get<droits_fp::PointsRafp>()[d].value());
        CAPTURE(annee);
        if (annee < 2005) {
            CHECK(points == 0.0);
            continue;
        }
        ++annees;
        const auto v = valeurs_rafp_en_vigueur(publies().rafp.valeurs, date(annee, 1, 1));
        REQUIRE(v.has_value());
        const auto traitement = static_cast<double>(r.get<droits_fp::Traitement>()[d].value());
        const double attendu = traitement * 0.02 * 100'000.0 / static_cast<double>(v->acquisition.value());
        CHECK(std::abs(points - attendu) <= 2.0);  // cotisation au centime
    }
    CHECK(annees == 14);
    // Rente de 2020, à 0,04656 € le point ; à l'effet, en 2018, 0,04532 €.
    const PensionId q = prestations(r, p).at(0);
    REQUIRE(r.get<pensions::Capital>()[q] == Cents{0});
    const double points = static_cast<double>(r.get<pensions::Points>()[q].value()) *
                          static_cast<double>(r.get<pensions::Coefficient>()[q].value()) / 100'000.0;
    CHECK(std::abs(static_cast<double>(r.get<pensions::AmountAtStart>()[q].value()) - points * 0.04532 / 12.0) <= 1.0);
    CHECK(std::abs(static_cast<double>(r.get<pensions::MonthlyAmount>()[q].value()) - points * 0.04656 / 12.0) <= 1.0);
}

TEMPLATE_TEST_CASE("RAFP : simulation, l'effet vient après le départ",
                   "[fast][legislation][fonction_publique][rafp][effet_rg]", TestLegislation, NativeTestLegislation) {
    // Nés le 15/3/1962 : 57 ans au départ, le 1/4/2019 ; âge légal de 62 ans 6 mois, le
    // 15/9/2024. 14 années pleines depuis 2005 et 90 jours de 2019.
    const ContexteRg& ctx = etat<TestType>();
    Population pop{Year{2020}};
    const Agent a{date(1962, 3, 15), date(1985, 1, 1), date(2019, 4, 1), kActif, k24000};
    const PersonId petit = ajouter(pop, a);
    const PersonId grand = ajouter(pop, {a.naissance, a.recrutement, a.depart, a.etat, k48000});
    Population r = rejouer(std::move(pop), ctx);
    CHECK(prestations(r, petit).empty());
    CHECK(prestations(r, grand).empty());

    simuler(r, ctx, Year{2023});
    CHECK(prestations(r, petit).empty());
    simuler(r, ctx, Year{2025});
    controler(r, ctx);
    const PensionId capital = prestations(r, petit).at(0);
    CHECK(r.get<pensions::Start>()[capital] == date(2024, 10, 1));
    // À 62 ans 6 mois, majoration 1,02 et conversion 26,73 (26,725 arrondi) :
    // 3 785,32 × 0,05505 × 1,02 × 26,73 = 5 681,45 €.
    CHECK(r.get<pensions::Points>()[capital] == CentiPoints{378'532});
    CHECK(r.get<pensions::Capital>()[capital] == Cents{568'145});
    const PensionId rente = prestations(r, grand).at(0);
    CHECK(r.get<pensions::Start>()[rente] == date(2024, 10, 1));
    CHECK(r.get<pensions::AmountAtStart>()[rente] == Cents{3'543});  // 7 570,77 × 0,05505 × 1,02 / 12
    CHECK(r.get<pensions::MonthlyAmount>()[rente] == Cents{3'649});  // 0,05671 en 2026
    CHECK(prestations(r, petit).size() == 1);
    CHECK(prestations(r, grand).size() == 1);
}

namespace {

/// Refuse la RAFP de `kEnPanne` pour un des trois appels.
struct BackendEnPanne : NativeBackend {
    using NativeBackend::NativeBackend;
    static constexpr PersonId kEnPanne{0};
    inline static LegislationCall appel = LegislationCall::LiquidationRafp;

    static BatchResult panne(BatchResult r, std::span<const PersonId> person, LegislationCall c) {
        if (c != appel || !std::ranges::contains(person, kEnPanne)) {
            return r;
        }
        return std::unexpected(std::vector<LegislationFailure>{{kEnPanne, LegislationError::MissingBareme}});
    }
    [[nodiscard]] BatchResult acquisition_rafp(Year annee, const AcquisitionRafpIn& in,
                                               const AcquisitionRafpOut& out) const {
        return panne(NativeBackend::acquisition_rafp(annee, in, out), in.person, LegislationCall::AcquisitionFp);
    }
    [[nodiscard]] BatchResult liquidation_rafp(const LiquidationRafpIn& in, const LiquidationRafpOut& out) const {
        return panne(NativeBackend::liquidation_rafp(in, out), in.person, LegislationCall::LiquidationRafp);
    }
    [[nodiscard]] BatchResult service_rafp(Year annee, const ServiceRafpIn& in, const ServiceRafpOut& out) const {
        return panne(NativeBackend::service_rafp(annee, in, out), in.person, LegislationCall::ServiceRafp);
    }
};

}  // namespace

TEST_CASE("RAFP : un échec n'atteint que la personne", "[fast][legislation][fonction_publique][rafp]") {
    // Deux agents identiques, partis le 1/7/2020 à 62 ans ; le calcul du premier échoue.
    using Call = LegislationCall;
    BackendEnPanne::appel = GENERATE(Call::AcquisitionFp, Call::LiquidationRafp, Call::ServiceRafp);
    const bool servie = BackendEnPanne::appel == Call::ServiceRafp;
    CAPTURE(static_cast<int>(BackendEnPanne::appel));
    Population pop{Year{2020}};
    for (int k = 0; k < 2; ++k) {
        const PersonId p = add_person(pop, add_household(pop), date(1958, 6, 15));
        add_episode(pop, p, date(1990, 1, 1), std::nullopt, kSedentaire, k48000);
    }
    const PersonId sain{1};
    Population r = rejouer(std::move(pop), etat<NativeTestLegislation>());
    for (const PersonId p : {BackendEnPanne::kEnPanne, sain}) {
        r.get_mut<persons::PlannedRetirement>()[p] = date(2020, 7, 1);
        r.get_mut<persons::PlannedEffetRg>()[p] = std::nullopt;
    }
    const BasicTestLegislation<BackendEnPanne> loi;
    const EngineParams params = quiet_params();
    const AnnualScheduler scheduler = make_annual_scheduler(params, loi.context());
    const auto arret = simulate(r, scheduler,
                                SimulationOptions{.seed = rng::Seed{1},
                                                  .last_year = Year{2020},
                                                  .validate = ValidateEachYear::No});
    REQUIRE_FALSE(arret.has_value());  // la simulation s'arrête sur l'échec journalisé
    REQUIRE(r.size<LegislationLog>() == 1);
    CHECK(r.get<legislation_log::Person>()[LegislationLogId{0}] == BackendEnPanne::kEnPanne);
    CHECK(r.get<legislation_log::Call>()[LegislationLogId{0}] == BackendEnPanne::appel);
    CHECK(prestations(r, BackendEnPanne::kEnPanne).size() == (servie ? 1 : 0));
    REQUIRE(prestations(r, sain).size() == 1);
    const PensionId q = prestations(r, sain).front();
    CHECK(r.get<pensions::Start>()[q] == date(2020, 7, 1));
    CHECK(r.get<pensions::MonthlyAmount>()[q] > Cents{0});
}

TEST_CASE("RAFP : l'audit la recalcule", "[fast][legislation][fonction_publique][rafp][audit]") {
    const ContexteRg& ctx = etat<TestLegislation>();
    Population pop{Year{2020}};
    const Date juillet = date(2019, 7, 1);
    const PersonId petit = ajouter(pop, {date(1957, 6, 15), date(1990, 1, 1), juillet, kSedentaire, k24000});
    const PersonId grand = ajouter(pop, {date(1957, 6, 15), date(1990, 1, 1), juillet, kSedentaire, k48000});
    // Encore trop jeune à T0.
    const PersonId jeune = ajouter(pop, {date(1962, 3, 15), date(1985, 1, 1), date(2019, 4, 1), kActif, k48000});
    const Population initiale = rejouer(std::move(pop), ctx);
    const PensionId capital = prestations(initiale, petit).at(0);
    const PensionId rente = prestations(initiale, grand).at(0);
    const auto audit = [&](const Population& q) { return audit_legislation(q, ctx); };
    const auto ecart = [](PersonId p, int annee) {
        return std::vector<AuditFinding>{{AuditKind::PensionRafpMismatch, p, Year{annee}}};
    };
    // La rente compte dans le total de décembre 2019, contrôlé sur la pension publique.
    const auto total = [](PersonId p) { return AuditFinding{AuditKind::PensionMismatch, p, Year{2019}}; };
    Population q = initiale;
    SECTION("montant servi") {
        SECTION("rente") { q.get_mut<pensions::MonthlyAmount>()[rente] += Cents{1}; }
        SECTION("base") { q.get_mut<pensions::BaseAmount>()[rente] += Cents{1}; }
        SECTION("base au taux plein") { q.get_mut<pensions::BaseAmountTauxPlein>()[rente] += Cents{1}; }
        SECTION("à l'effet") { q.get_mut<pensions::AmountAtStart>()[rente] += Cents{1}; }
        SECTION("majoration") { q.get_mut<pensions::Coefficient>()[rente] += Taux{1}; }
        CHECK(audit(q) == ecart(grand, 2019));
        CHECK(audit_legislation(q, ctx, AuditScope::only(Year{2019})) == ecart(grand, 2019));
    }
    SECTION("capital") {
        q.get_mut<pensions::Capital>()[capital] += Cents{1};
        CHECK(audit(q) == ecart(petit, 2019));
    }
    SECTION("date") {
        q.get_mut<pensions::Start>()[capital] = date(2019, 8, 1);
        CHECK(audit(q) == ecart(petit, 2019));
    }
    SECTION("absente, et en trop") {
        // La rente de l'un passe à celui qui n'a pas encore l'âge.
        q.get_mut<pensions::Person>()[rente] = jeune;
        q.get_mut<pensions::Origin>()[rente] = jeune;
        const auto trouves = audit(q);
        CHECK(trouves == std::vector<AuditFinding>{total(grand), ecart(grand, 2019).front(), total(jeune),
                                                    ecart(jeune, 2019).front()});
    }
    SECTION("deux fois") {
        add_pension_publique(q, grand, Regime::Rafp, grand, juillet, Cents{1});
        CHECK(audit(q) == std::vector<AuditFinding>{total(grand), ecart(grand, 2019).front()});
    }
    SECTION("points d'une année") {
        const DroitsFpId d{static_cast<DroitsFpId::rep>(q.size<DroitsFp>() - 1)};
        q.get_mut<droits_fp::PointsRafp>()[d] += CentiPoints{1};
        const auto trouves = audit(q);
        REQUIRE_FALSE(trouves.empty());
        CHECK(std::ranges::contains(trouves, AuditKind::DroitsFpMismatch, &AuditFinding::kind));
    }
    SECTION("portée d'une année sans effet") {
        CHECK(audit_legislation(q, ctx, AuditScope::only(Year{2018})).empty());
    }
}
