// Réversion de la fonction publique et de la RAFP (J4, tâche 9) : la règle par l'adaptateur
// (cas P9 de docs/sources-J4.md, § 9, barèmes publiés), puis le cycle des droits sur des
// familles écrites à la main, rejouées de 2014 à 2019 et simulées. Les mêmes cas types sont
// testés par Clerk (legislation/fonction_publique/tests/test_fp_reversion.catala_fr).
//
// Dans les populations, tous les agents relèvent du SRE sauf mention contraire : 25 % de primes,
// donc 18 000 € de traitement pour 24 000 € de salaire.

#include "support/engine_support.hpp"
#include "support/person_trajectory.hpp"
#include "support/population_gen.hpp"

#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/native_backend.hpp"
#include "microsim/output/paired.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace microsim::legislation;
using namespace std::chrono;

constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

/// Barèmes publiés.
const BaremesRg& publies() {
    static const BaremesRg b = [] {
        auto r = charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
        REQUIRE(r.has_value());
        return *std::move(r);
    }();
    return b;
}

// --- Adaptateur ----------------------------------------------------------------------------

/// Lots d'une seule personne ; mariages de l'exemple P9 : `premier` et `second` disent à qui.
struct MariagesP9 {
    std::vector<std::uint32_t> offsets{0, 0};
    std::vector<Date> debut, fin;
    std::vector<AyantDroit> qui;

    MariagesP9(std::optional<AyantDroit> premier, std::optional<AyantDroit> second) {
        const auto ajouter = [&](Date de, Date a, std::optional<AyantDroit> q) {
            if (q) {
                debut.push_back(de);
                fin.push_back(a);
                qui.push_back(*q);
                ++offsets.back();
            }
        };
        ajouter(ymd(1985, 6, 10), ymd(1997, 4, 20), premier);
        ajouter(ymd(2000, 7, 5), ymd(2026, 11, 12), second);
    }
    [[nodiscard]] MariagesRg vue() const { return {offsets, debut, fin, qui}; }
};
constexpr auto kMoi = AyantDroit::Beneficiaire;
constexpr auto kAutre = AyantDroit::Autre;
constexpr PersonId kP{0};

struct DefuntFp {
    Cents pension;
    Cents majoration{0};
    std::optional<Cents> traitement = std::nullopt;
    Upbringing enfants = Upbringing::Raised;
};

template <class B>
std::pair<Cents, Cents> reversion(const B& backend, const DefuntFp& d, const MariagesP9& m) {
    std::vector<Cents> pension(1);
    std::vector<Cents> majoration(1);
    REQUIRE(backend
                .reversion_fp(ReversionFpIn{std::vector{kP}, std::vector{d.pension}, std::vector{d.majoration},
                                            std::vector{d.traitement}, std::vector{d.enfants}, m.vue()},
                              ReversionFpOut{pension, majoration})
                .has_value());
    return {pension[0], majoration[0]};
}

struct Rafp {
    CentiPoints points;
    Taux majoration;
    Cents rente;
    Cents capital;
    bool operator==(const Rafp&) const = default;
};

struct DefuntRafp {
    Date naissance;
    Date deces;
    CentiPoints points;
    std::optional<Taux> majoration;
};

/// Bénéficiaire né le `naissance`, effet le premier du mois qui suit le décès de P9.
template <class B>
Rafp reversion_rafp(const B& backend, Date naissance, const DefuntRafp& d, const MariagesP9& m) {
    std::vector<CentiPoints> points(1);
    std::vector<Taux> majoration(1);
    std::vector<Cents> rente(1);
    std::vector<Cents> capital(1);
    REQUIRE(backend
                .reversion_rafp(ReversionRafpIn{std::vector{kP}, std::vector{naissance}, std::vector{ymd(2026, 12, 1)},
                                                std::vector{d.naissance}, std::vector{d.deces}, std::vector{d.points},
                                                std::vector{d.majoration}, m.vue()},
                                ReversionRafpOut{points, majoration, rente, capital})
                .has_value());
    return {points[0], majoration[0], rente[0], capital[0]};
}

}  // namespace

TEMPLATE_TEST_CASE("réversion publique : cas type P9", "[fast][legislation][fonction_publique][reversion]",
                   CatalaBackend, NativeBackend) {
    const TestType backend{publies()};
    const Cents pension{158'118};
    const MariagesP9 seul{std::nullopt, kMoi};
    SECTION("conjoint unique") {
        CHECK(reversion(backend, {pension}, seul) == std::pair{Cents{79'059}, Cents{0}});
        const std::optional traitement{Cents{280'000}};
        CHECK(reversion(backend, {pension, Cents{15'812}, traitement}, seul) == std::pair{Cents{79'059}, Cents{7'906}});
        CHECK(reversion(backend, {pension, Cents{15'812}, traitement, Upbringing::NotRaised}, seul) ==
              std::pair{Cents{79'059}, Cents{0}});
    }
    SECTION("limite de la CNRACL, 50 % du traitement") {
        const DefuntFp d{Cents{150'000}, Cents{30'000}, Cents{170'000}};
        CHECK(reversion(backend, d, seul) == std::pair{Cents{70'833}, Cents{14'167}});
        CHECK(reversion(backend, {d.pension, d.majoration}, seul) == std::pair{Cents{75'000}, Cents{15'000}});
    }
    SECTION("deux ex-conjoints : 142 et 316 mois") {
        CHECK(reversion(backend, {pension}, {kMoi, kAutre}).first == Cents{24'512});
        CHECK(reversion(backend, {pension}, {kAutre, kMoi}).first == Cents{54'547});
    }
    SECTION("RAFP") {
        // Conjoints de 62 et de 58 ans : conversion de 25,00 et de 27,99.
        const Date premier = ymd(1964, 12, 1);
        const Date second = ymd(1968, 12, 1);
        const DefuntRafp d{ymd(1963, 11, 20), ymd(2026, 11, 12), CentiPoints{1'257'230}, Taux{103'000}};
        const Taux m103{103'000};
        CHECK(reversion_rafp(backend, second, d, seul) == Rafp{CentiPoints{628'615}, m103, Cents{3'060}, Cents{0}});
        CHECK(reversion_rafp(backend, premier, d, {kMoi, kAutre}) ==
              Rafp{CentiPoints{194'898}, m103, Cents{0}, Cents{284'606}});
        CHECK(reversion_rafp(backend, second, d, {kAutre, kMoi}) ==
              Rafp{CentiPoints{433'717}, m103, Cents{0}, Cents{709'098}});
        // Mort à 55 ans sans prestation : âge légal de 64 ans, majoration de 1,08.
        const DefuntRafp jeune{ymd(1971, 5, 10), ymd(2026, 11, 12), CentiPoints{600'000}, std::nullopt};
        CHECK(reversion_rafp(backend, second, jeune, seul) ==
              Rafp{CentiPoints{300'000}, Taux{108'000}, Cents{0}, Cents{514'289}});
    }
    SECTION("les leviers de l'âge légal valent pour la liquidation fictive") {
        // Un an de plus, pour les nés à compter de 1971 et les effets à compter du 1/12/2026.
        ReformeRg reforme;
        reforme.decalage_age_ouverture_droits = months{12};
        reforme.decalage_aod_nes_a_partir_du = ymd(1971, 1, 1);
        reforme.decalage_aod_effet_a_partir_du = ymd(2026, 12, 1);
        const auto majoration = [&](Date naissance) {
            const DefuntRafp d{naissance, ymd(2026, 11, 12), CentiPoints{600'000}, std::nullopt};
            return reversion_rafp(TestType{publies(), reforme}, ymd(1968, 12, 1), d, seul).majoration;
        };
        CHECK(majoration(ymd(1971, 5, 10)) == Taux{112'000});  // 65 ans
        CHECK(majoration(ymd(1970, 5, 10)) == Taux{108'000});  // génération antérieure
        reforme.decalage_aod_effet_a_partir_du = ymd(2027, 1, 1);
        CHECK(majoration(ymd(1971, 5, 10)) == Taux{108'000});  // effet antérieur
    }
    SECTION("aucun mariage : entrée refusée") {
        std::vector<Cents> reversee(1);
        std::vector<Cents> majoration(1);
        const MariagesP9 aucun{std::nullopt, std::nullopt};
        const std::vector un{Cents{100'000}};
        const auto r = backend.reversion_fp(
            ReversionFpIn{std::vector{kP}, un, un, std::vector<std::optional<Cents>>(1), std::vector{Upbringing::Raised},
                          aucun.vue()},
            ReversionFpOut{reversee, majoration});
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error() == std::vector<LegislationFailure>{{kP, LegislationError::InvalidInput}});
    }
    SECTION("condition de mariage : deux ans de services, ou enfant, ou mort en activité, ou quatre ans") {
        const std::size_t n = 5;
        const std::vector<PersonId> p(n, kP);
        const std::vector<Date> debut(n, ymd(2022, 5, 14));
        std::vector<Date> fin(n, ymd(2025, 1, 10));
        fin[4] = ymd(2026, 5, 14);
        const std::vector jours{Jours{729}, Jours{730}, Jours{0}, Jours{0}, Jours{0}};
        const std::vector enfants{NombreEnfants{0}, NombreEnfants{0}, NombreEnfants{1}, NombreEnfants{0},
                                  NombreEnfants{0}};
        std::vector<PositionAuDeces> position(n, PositionAuDeces::Radie);
        position[3] = PositionAuDeces::EnActivite;
        std::vector<DroitPensionFp> droit(n);
        REQUIRE(backend
                    .condition_mariage_fp(ConditionMariageFpIn{p, debut, fin, jours, enfants, position},
                                          ConditionMariageFpOut{droit})
                    .has_value());
        using enum DroitPensionFp;
        CHECK(droit == std::vector{NonOuvert, Ouvert, Ouvert, Ouvert, Ouvert});
    }
}

namespace {

// --- Populations ---------------------------------------------------------------------------

constexpr Cents k24000{2'400'000};
constexpr Cents k48000{4'800'000};
constexpr auto kSedentaire = EpisodeState::EmploymentFpSedentaire;
constexpr auto kActif = EpisodeState::EmploymentFpActive;

/// Législation de test, tous les agents au SRE ou tous à la CNRACL.
const ContexteRg& etat(Regime regime = Regime::Sre) {
    static const auto avec = [](Taux part) {
        ContexteRg c = reference_legislation();
        c.parts_fp.sre.fill(part);
        return c;
    };
    static const ContexteRg sre = avec(Taux{100'000});
    static const ContexteRg cnracl = avec(Taux{0});
    return regime == Regime::Sre ? sre : cnracl;
}

struct Agent {
    Date deces;
    Date depart = ymd(2015, 7, 1);
    Date naissance = ymd(1950, 6, 15);
    Date recrutement = ymd(1980, 1, 1);
    EpisodeState etat = kSedentaire;
    Cents salaire = k24000;
};

/// Agent sorti en retraite, puis mort.
PersonId agent(Population& pop, const Agent& a) {
    const PersonId p = add_person(pop, add_household(pop), a.naissance, a.deces, Sex::Male);
    add_episode(pop, p, a.recrutement, a.depart, a.etat, a.salaire);
    add_episode(pop, p, a.depart, a.deces, EpisodeState::Retirement, Cents{0});
    return p;
}

/// Conjoint sans carrière ; trop jeune, par défaut, pour la réversion du régime général.
PersonId conjoint(Population& pop, Date naissance = ymd(1975, 3, 20), std::optional<Date> deces = std::nullopt) {
    return add_person(pop, add_household(pop), naissance, deces, Sex::Female);
}

/// Mariage dissous par le décès de `b`.
UnionId veuvage(Population& pop, PersonId a, PersonId b, Date mariage) {
    return add_union(pop, a, b, mariage, pop.get<persons::DeathDate>()[b], UnionEndReason::Widowhood, mariage);
}
/// Union avec une personne sans carrière, en cours si `fin` est absent.
UnionId nouvelle_union(Population& pop, PersonId p, Date debut, std::optional<Date> fin, bool mariage = false) {
    const PersonId x = add_person(pop, add_household(pop), ymd(1975, 3, 20), std::nullopt, Sex::Male);
    return add_union(pop, p, x, debut, fin, fin ? UnionEndReason::Separation : UnionEndReason::Ongoing,
                     mariage ? std::optional{debut} : std::nullopt);
}

void controler(const Population& pop, const ContexteRg& ctx) {
    CHECK(describe(validate(pop)) == describe(std::vector<Violation>{}));
    CHECK(describe(validate_droits(pop)) == describe(std::vector<Violation>{}));
    CHECK(audit_legislation(pop, ctx).empty());
}

std::string decrire(const ReplayError& e) {
    std::string s = "rejeu : " + std::to_string(static_cast<int>(e.kind));
    for (const ReplayFailure& f : e.failures) {
        s += "\npersonne " + std::to_string(f.person.value()) + ", appel " + std::to_string(static_cast<int>(f.call)) +
             ", erreur " + std::to_string(static_cast<int>(f.error));
    }
    return s;
}

Population rejouer(Population pop, const ContexteRg& ctx = etat()) {
    const auto menage = pop.get_mut<persons::Household>();
    for (const UnionId u : pop.table<Unions>().row_ids()) {
        if (!pop.get<unions::End>()[u]) {
            menage[pop.get<unions::PartnerB>()[u]] = menage[pop.get<unions::PartnerA>()[u]];
        }
    }
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, ctx, DepartureParams{}, rng::Seed{0},
                            rng::Replication{0});
    INFO((r ? std::string{"ok"} : decrire(r.error())));
    REQUIRE(r.has_value());
    controler(*r, ctx);
    return std::move(*r);
}

void simuler(Population& pop, Year last_year, const ContexteRg& ctx = etat()) {
    const EngineParams params = quiet_params();
    const AnnualScheduler scheduler = make_annual_scheduler(params, ctx);
    const auto r = simulate(pop, scheduler, SimulationOptions{.seed = rng::Seed{1}, .last_year = last_year});
    INFO((r ? std::string{"ok"} : describe(r.error().violations)));
    REQUIRE(r.has_value());
    controler(pop, ctx);
}

std::optional<DroitsReversionId> droit(const Population& pop, PersonId p, PersonId defunt, Regime regime) {
    for (const DroitsReversionId r : pop.table<DroitsReversion>().row_ids()) {
        if (pop.get<droits_reversion::Person>()[r] == p && pop.get<droits_reversion::Origin>()[r] == defunt &&
            pop.get<droits_reversion::Regime>()[r] == regime) {
            return r;
        }
    }
    return std::nullopt;
}

std::optional<PensionId> ligne(const Population& pop, PersonId p, PersonId origine, Regime regime) {
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Person>()[r] == p && pop.get<pensions::Origin>()[r] == origine &&
            pop.get<pensions::Regime>()[r] == regime) {
            return r;
        }
    }
    return std::nullopt;
}

/// Une réversion : sa ligne de droits et sa pension, qui doivent exister.
struct Reversion {
    EtatDroitReversion etat;
    Date effet;
    std::optional<Date> fin;
    Cents a_l_effet;
    Cents mensuel;
    Cents conservee;  ///< droits_reversion::BaseAmount + MajorationAmount
    Cents servi_annee;
    CentiPoints points;
    Taux coefficient;
    Cents capital;
};
Reversion reversion(const Population& pop, PersonId p, PersonId defunt, Regime regime = Regime::Sre) {
    CAPTURE(p.value(), defunt.value(), static_cast<int>(regime));
    const auto d = droit(pop, p, defunt, regime);
    const auto r = ligne(pop, p, defunt, regime);
    REQUIRE(d.has_value());
    REQUIRE(r.has_value());
    CHECK(pop.get<pensions::Kind>()[*r] == PensionKind::Reversion);
    CHECK(pop.get<droits_reversion::DateEffet>()[*d] == pop.get<pensions::Start>()[*r]);
    return {.etat = pop.get<droits_reversion::Etat>()[*d],
            .effet = pop.get<pensions::Start>()[*r],
            .fin = pop.get<pensions::End>()[*r],
            .a_l_effet = pop.get<pensions::AmountAtStart>()[*r],
            .mensuel = pop.get<pensions::MonthlyAmount>()[*r],
            .conservee = pop.get<droits_reversion::BaseAmount>()[*d] + pop.get<droits_reversion::MajorationAmount>()[*d],
            .servi_annee = pop.get<droits_reversion::ServiAnnee>()[*d],
            .points = pop.get<pensions::Points>()[*r],
            .coefficient = pop.get<pensions::Coefficient>()[*r],
            .capital = pop.get<pensions::Capital>()[*r]};
}

/// Ni droit, ni pension.
bool rien(const Population& pop, PersonId p, PersonId defunt, Regime regime = Regime::Sre) {
    return !droit(pop, p, defunt, regime) && !ligne(pop, p, defunt, regime);
}

Cents pension_de(const Population& pop, PersonId p, Regime regime = Regime::Sre) {
    const auto r = ligne(pop, p, p, regime);
    REQUIRE(r.has_value());
    return pop.get<pensions::MonthlyAmount>()[*r];
}

Cents part(Cents x, std::int64_t num, std::int64_t den) { return Cents{(x.value() * num * 2 + den) / (2 * den)}; }
Cents moitie(Cents x) { return part(x, 1, 2); }
bool proches(Cents a, Cents b, std::int64_t tolerance = 1) { return std::abs(a.value() - b.value()) <= tolerance; }

CentiPoints points_acquis(const Population& pop, PersonId p) {
    CentiPoints total{0};
    for (const DroitsFpId r : pop.table<DroitsFp>().row_ids()) {
        if (pop.get<droits_fp::Person>()[r] == p) {
            total += pop.get<droits_fp::PointsRafp>()[r];
        }
    }
    return total;
}

using enum EtatDroitReversion;

}  // namespace

TEST_CASE("réversion publique simulée : conjoint unique", "[fast][legislation][fonction_publique][reversion]") {
    // Mort le 10/5/2019 : effet le 1/6/2019, sept mensualités. La veuve a 44 ans, l'âge
    // n'y fait rien. Le mari n'a jamais cotisé au régime général.
    Population pop{2020y};
    const PersonId mari = agent(pop, {.deces = ymd(2019, 5, 10), .salaire = k48000});
    const PersonId veuve = conjoint(pop);
    veuvage(pop, veuve, mari, ymd(2003, 6, 1));
    // Trois enfants, élevés par les deux : moitié de la majoration de 10 %. Parti à 67 ans.
    const PersonId pere = agent(pop, {.deces = ymd(2019, 5, 10), .depart = ymd(2017, 7, 1)});
    const PersonId mere = conjoint(pop);
    veuvage(pop, mere, pere, ymd(1995, 6, 1));
    for (const int annee : {1996, 1998, 2000}) {
        const PersonId e = add_person(pop, add_household(pop), ymd(annee, 1, 10));
        add_filiation(pop, pere, e);
        add_filiation(pop, mere, e);
    }
    // Trois enfants aussi, mais la mère n'en a élevé que deux : pas de majoration pour elle.
    const PersonId pere2 = agent(pop, {.deces = ymd(2019, 5, 10), .depart = ymd(2017, 7, 1)});
    const PersonId mere2 = conjoint(pop);
    veuvage(pop, mere2, pere2, ymd(1995, 6, 1));
    for (const int annee : {1996, 1998, 2000}) {
        const PersonId e = add_person(pop, add_household(pop), ymd(annee, 1, 10));
        add_filiation(pop, pere2, e);
        add_filiation(pop, mere2, e, annee == 1996 ? Upbringing::NotRaised : Upbringing::Raised);
    }
    pop = rejouer(std::move(pop));

    const Reversion r = reversion(pop, veuve, mari);
    CHECK(r.etat == DefinitiveEntiere);
    CHECK(r.effet == ymd(2019, 6, 1));
    CHECK(r.a_l_effet == moitie(pension_de(pop, mari)));
    CHECK(r.mensuel == r.a_l_effet);  // prix stables jusqu'en 2020
    CHECK(r.conservee == r.mensuel);
    CHECK(r.servi_annee == r.a_l_effet * std::int64_t{7});
    CHECK(rien(pop, veuve, mari, Regime::Rg));

    // La pension du père est portée au minimum garanti : la moitié porte sur ce minimum.
    const PensionId p = *ligne(pop, pere, pere, Regime::Sre);
    const Cents minimum = pop.get<pensions::MinimumAmount>()[p];
    const Cents hors_majoration =
        pop.get<pensions::BaseAmount>()[p] + pop.get<pensions::SurcoteAmount>()[p] + minimum;
    CHECK(minimum > Cents{0});
    const Cents majoration = pension_de(pop, pere) - hors_majoration;
    CHECK(majoration > Cents{0});
    const DroitsReversionId d = *droit(pop, mere, pere, Regime::Sre);
    CHECK(pop.get<droits_reversion::BaseAmount>()[d] == moitie(hors_majoration));
    CHECK(pop.get<droits_reversion::MajorationAmount>()[d] == moitie(majoration));
    const Reversion m = reversion(pop, mere, pere);
    CHECK(m.mensuel == moitie(hors_majoration) + moitie(majoration));
    CHECK(m.a_l_effet == m.mensuel);
    CHECK(m.servi_annee == m.mensuel * std::int64_t{7});
    CHECK(pension_de(pop, pere2) == pension_de(pop, pere));
    CHECK(reversion(pop, mere2, pere2).mensuel == moitie(hors_majoration));

    // RAFP : 531,41 points par an à 48 000 €, de 2005 à la mi-2015, soit moins de 2 800 points
    // reversés, un capital. La majoration est celle de la rente du mari, liquidée à 65 ans.
    const Reversion c = reversion(pop, veuve, mari, Regime::Rafp);
    CHECK(c.capital > Cents{0});
    CHECK(c.coefficient == pop.get<pensions::Coefficient>()[*ligne(pop, mari, mari, Regime::Rafp)]);
    CHECK(c.points == CentiPoints{(points_acquis(pop, mari).value() + 1) / 2});
    CHECK(c.effet == ymd(2019, 6, 1));

    // Quatre ans plus tard : + 1,5 % par an depuis 2021, comme la pension du mari l'aurait été.
    simuler(pop, 2023y);
    const Reversion s = reversion(pop, veuve, mari);
    CHECK(proches(s.mensuel, part(r.mensuel, 1'045'678, 1'000'000), 3));  // 1,015^3
    CHECK(s.a_l_effet == r.a_l_effet);
    CHECK(proches(s.servi_annee * std::int64_t{1015}, s.mensuel * std::int64_t{12'000}, 24'000));
    // La moitié de la majoration suit aussi.
    CHECK(proches(pop.get<droits_reversion::MajorationAmount>()[d], part(moitie(majoration), 1'045'678, 1'000'000), 2));
}

TEST_CASE("réversion publique simulée : veuve morte avant la date d'effet",
          "[fast][legislation][fonction_publique][reversion]") {
    Population pop{2020y};
    const PersonId mari = agent(pop, {.deces = ymd(2019, 5, 10), .salaire = k48000});
    const PersonId veuve = conjoint(pop, ymd(1975, 3, 20), ymd(2019, 5, 25));
    veuvage(pop, veuve, mari, ymd(2003, 6, 1));
    pop = rejouer(std::move(pop));
    CHECK(pop.size<DroitsReversion>() == 0);
    CHECK(rien(pop, veuve, mari));
}

TEST_CASE("réversion publique simulée : ex-conjoints, parts définitives",
          "[fast][legislation][fonction_publique][reversion]") {
    // Mariages du 10/6/1985 au 20/4/1997 (142 mois) et du 5/7/2000 au 10/5/2016 (190 mois).
    // La seconde épouse meurt le 12/4/2018 : la part de la première ne change pas. Une compagne
    // non mariée, et une ex-épouse remariée au jour du décès, n'ont rien, et ne prennent rien.
    Population pop{2020y};
    const PersonId mari = agent(pop, {.deces = ymd(2016, 5, 10), .salaire = k48000});
    const PersonId premiere = conjoint(pop, ymd(1960, 1, 20));
    const PersonId compagne = conjoint(pop, ymd(1960, 1, 20));
    const PersonId remariee = conjoint(pop, ymd(1960, 1, 20));
    const PersonId seconde = conjoint(pop, ymd(1960, 1, 20), ymd(2018, 4, 12));
    // Vie commune avant le premier mariage : elle ne compte pas dans sa durée.
    add_union(pop, premiere, mari, ymd(1983, 1, 1), ymd(1985, 6, 10), UnionEndReason::Separation);
    add_union(pop, premiere, mari, ymd(1985, 6, 10), ymd(1997, 4, 20), UnionEndReason::Separation, ymd(1985, 6, 10));
    add_union(pop, compagne, mari, ymd(1997, 6, 1), ymd(1998, 6, 1), UnionEndReason::Separation);
    add_union(pop, remariee, mari, ymd(1998, 7, 1), ymd(2000, 6, 1), UnionEndReason::Separation, ymd(1998, 7, 1));
    nouvelle_union(pop, remariee, ymd(2010, 6, 1), ymd(2017, 6, 1), true);
    veuvage(pop, seconde, mari, ymd(2000, 7, 5));
    pop = rejouer(std::move(pop));

    const Cents entiere = moitie(pension_de(pop, mari));
    const Reversion a = reversion(pop, premiere, mari);
    const Reversion b = reversion(pop, seconde, mari);
    CHECK(a.effet == ymd(2016, 6, 1));
    CHECK(b.effet == ymd(2016, 6, 1));
    CHECK(a.a_l_effet == part(entiere, 142, 332));
    CHECK(b.a_l_effet == part(entiere, 190, 332));
    CHECK(a.mensuel == a.a_l_effet);
    CHECK(b.servi_annee == b.a_l_effet * std::int64_t{4});  // janvier à avril 2018
    for (const PersonId x : {compagne, remariee}) {
        CHECK(rien(pop, x, mari));
        CHECK(rien(pop, x, mari, Regime::Rafp));
    }
    // Le partage de la RAFP est le même, en points.
    CHECK(proches(Cents{reversion(pop, premiere, mari, Regime::Rafp).points.value()},
                  part(Cents{points_acquis(pop, mari).value()}, 142, 664)));
}

TEST_CASE("réversion publique simulée : suspension puis rétablissement",
          "[fast][legislation][fonction_publique][reversion]") {
    Population pop{2020y};
    const auto veuve_de = [&](Date deces) {
        const PersonId mari = agent(pop, {.deces = deces, .salaire = k48000});
        const PersonId veuve = conjoint(pop);
        veuvage(pop, veuve, mari, ymd(2003, 6, 1));
        return std::pair{veuve, mari};
    };
    // 1. En couple du 15/3/2018 au 20/9/2019, sans mariage : suspendue le 1/4/2018, reprise le
    //    1/10/2019.
    const auto [concubine, mari1] = veuve_de(ymd(2016, 5, 10));
    nouvelle_union(pop, concubine, ymd(2018, 3, 15), ymd(2019, 9, 20));
    // 2. Remariée depuis le 20/12/2019 : suspendue le jour de T0.
    const auto [remariee, mari2] = veuve_de(ymd(2016, 5, 10));
    nouvelle_union(pop, remariee, ymd(2019, 12, 20), std::nullopt, true);
    // 3. Union d'une partie du mois : du 5 au 25/3/2018, sans effet.
    const auto [breve, mari3] = veuve_de(ymd(2016, 5, 10));
    nouvelle_union(pop, breve, ymd(2018, 3, 5), ymd(2018, 3, 25));
    // 5. Union rompue un premier du mois : la réversion reprend ce jour-là.
    const auto [rompue, mari5] = veuve_de(ymd(2016, 5, 10));
    nouvelle_union(pop, rompue, ymd(2018, 3, 15), ymd(2019, 10, 1));
    // 4. Union formée le 1/4/2018 : le mois d'avril est dû.
    const auto [avril, mari4] = veuve_de(ymd(2016, 5, 10));
    nouvelle_union(pop, avril, ymd(2018, 4, 1), std::nullopt);
    pop = rejouer(std::move(pop));

    const Reversion r1 = reversion(pop, concubine, mari1);
    CHECK(r1.etat == DefinitiveEntiere);
    CHECK_FALSE(r1.fin.has_value());
    CHECK(r1.mensuel == r1.a_l_effet);
    CHECK(r1.servi_annee == r1.a_l_effet * std::int64_t{3});  // octobre à décembre
    CHECK(reversion(pop, breve, mari3).servi_annee == reversion(pop, breve, mari3).mensuel * std::int64_t{12});

    CHECK(reversion(pop, rompue, mari5).servi_annee == r1.servi_annee);

    const Reversion r2 = reversion(pop, remariee, mari2);
    CHECK(r2.etat == Suspendue);
    CHECK(r2.fin == ymd(2020, 1, 1));
    CHECK(r2.mensuel == Cents{0});
    CHECK(r2.conservee == r2.a_l_effet);
    CHECK(r2.servi_annee == r2.a_l_effet * std::int64_t{12});
    const Reversion r4 = reversion(pop, avril, mari4);
    CHECK(r4.fin == ymd(2018, 5, 1));
    CHECK(r4.servi_annee == Cents{0});

    // Trois ans plus tard, toujours suspendue ; le montant conservé suit les prix (1,015^2). Sa
    // reprise dans une simulation : test suivant.
    simuler(pop, 2022y);
    const Reversion s = reversion(pop, remariee, mari2);
    CHECK(s.etat == Suspendue);
    CHECK(s.fin == ymd(2020, 1, 1));
    CHECK(s.mensuel == Cents{0});
    CHECK(proches(s.conservee, part(r2.a_l_effet, 1'030'225, 1'000'000), 2));
}

TEST_CASE("réversion publique simulée : rejouer ou simuler donne la même réversion",
          "[fast][legislation][fonction_publique][reversion]") {
    // Une histoire écrite jusqu'en 2026, rejouée d'un coup, ou rejouée à T0 = 2020 puis
    // simulée ; les événements postérieurs à T0 entrent dans la population l'année où ils ont lieu.
    const Date mariage = ymd(2003, 6, 1);
    const Date nouvelle = ymd(2021, 3, 15);
    const Date rupture = ymd(2024, 9, 20);
    const auto ecrire = [&](Year as_of) {
        Population pop{as_of};
        const PersonId mari = agent(pop, {.deces = ymd(2018, 5, 10), .salaire = k48000});
        const PersonId veuve = conjoint(pop);
        const PersonId autre = add_person(pop, add_household(pop), ymd(1975, 3, 20), std::nullopt, Sex::Male);
        veuvage(pop, veuve, mari, mariage);
        return std::tuple{std::move(pop), veuve, mari, autre};
    };
    auto [entiere, veuve, mari, autre] = ecrire(2026y);
    add_union(entiere, veuve, autre, nouvelle, rupture, UnionEndReason::Separation);
    entiere = rejouer(std::move(entiere));

    Population pas_a_pas = rejouer(std::get<0>(ecrire(2020y)));
    simuler(pas_a_pas, 2020y);
    // Union en cours pendant l'année simulée : ses deux dates sont écrites d'avance.
    const UnionId u = add_union(pas_a_pas, veuve, autre, nouvelle, rupture, UnionEndReason::Separation);
    const EngineParams params = quiet_params();
    const AnnualScheduler scheduler = make_annual_scheduler(params, etat());
    const auto r = simulate(pas_a_pas, scheduler,
                            SimulationOptions{.seed = rng::Seed{1}, .last_year = 2025y, .validate = ValidateEachYear::No});
    REQUIRE(r.has_value());
    REQUIRE(pas_a_pas.get<unions::End>()[u] == rupture);
    controler(pas_a_pas, etat());
    for (const Regime regime : {Regime::Sre, Regime::Rafp}) {
        const Reversion a = reversion(entiere, veuve, mari, regime);
        const Reversion b = reversion(pas_a_pas, veuve, mari, regime);
        CHECK(a.etat == DefinitiveEntiere);
        CHECK(a.etat == b.etat);
        CHECK_FALSE(b.fin.has_value());
        CHECK(a.mensuel == b.mensuel);
        CHECK(a.servi_annee == b.servi_annee);
        CHECK(a.capital == b.capital);
    }
    CHECK(person_records(entiere)[veuve.value()].droits_reversion ==
          person_records(pas_a_pas)[veuve.value()].droits_reversion);
}

TEST_CASE("réversion publique simulée : mort en activité, sans pension",
          "[fast][legislation][fonction_publique][reversion]") {
    // Né le 15/6/1960, en poste du 1/1/1980 au 10/5/2019 : 14 374 jours, 157 trimestres liquidables
    // sur 167. À 58 ans, ni l'âge ni la durée n'ouvriraient le minimum garanti. Pension qu'il
    // aurait pu obtenir, sans décote : 18 000 × 75 % × 157 / 167 / 12 = 1 057,63 € ; la moitié,
    // 528,82 €. Marié depuis un mois, il est mort en activité.
    Population pop{2020y};
    const Date deces = ymd(2019, 5, 10);
    const auto carriere = [&](std::optional<Date> demission) {
        const PersonId p = add_person(pop, add_household(pop), ymd(1960, 6, 15), deces, Sex::Male);
        add_episode(pop, p, ymd(1980, 1, 1), demission.value_or(deces), kSedentaire, k24000);
        if (demission) {
            add_episode(pop, p, *demission, deces, EpisodeState::Inactivity, Cents{0});
        }
        const PersonId veuve = conjoint(pop);
        veuvage(pop, veuve, p, ymd(2019, 4, 10));
        return std::pair{p, veuve};
    };
    const auto [actif, veuve] = carriere(std::nullopt);
    // Parti la veille : ni deux ans de services depuis le mariage, ni quatre ans de mariage.
    // Un enfant posthume n'est pas connu à la date d'effet.
    const auto [demissionnaire, sans_droit] = carriere(ymd(2019, 5, 9));
    const PersonId posthume = add_person(pop, pop.get<persons::Household>()[sans_droit], ymd(2019, 10, 1));
    add_filiation(pop, demissionnaire, posthume);
    add_filiation(pop, sans_droit, posthume);
    pop = rejouer(std::move(pop));

    CHECK_FALSE(ligne(pop, actif, actif, Regime::Sre).has_value());
    const Reversion r = reversion(pop, veuve, actif);
    CHECK(r.effet == ymd(2019, 6, 1));
    CHECK(proches(r.a_l_effet, Cents{52'882}));
    CHECK(rien(pop, sans_droit, demissionnaire));
    // RAFP : aucune condition de mariage. Liquidation à l'âge légal, 62 ans : majoration de 1.
    for (const auto& [q, x] : {std::pair{actif, veuve}, std::pair{demissionnaire, sans_droit}}) {
        const Reversion c = reversion(pop, x, q, Regime::Rafp);
        CHECK(c.points == CentiPoints{(points_acquis(pop, q).value() + 1) / 2});
        CHECK(c.coefficient == Taux{100'000});
        CHECK(c.capital > Cents{0});
    }
}

TEST_CASE("réversion publique simulée : décès entre le départ et l'effet des autres pensions",
          "[fast][legislation][fonction_publique][reversion][effet_rg]") {
    // Actif parti à 57 ans le 1/7/2014, avec dix ans de privé ; mort le 10/3/2016, avant l'effet
    // de sa pension du régime général et de sa RAFP.
    Population pop{2020y};
    const Date depart = ymd(2014, 7, 1);
    const Date deces = ymd(2016, 3, 10);
    const PersonId mari = add_person(pop, add_household(pop), ymd(1957, 6, 15), deces, Sex::Male);
    add_episode(pop, mari, ymd(1976, 1, 1), ymd(1986, 1, 1), EpisodeState::EmploymentPrivate, k24000);
    add_episode(pop, mari, ymd(1986, 1, 1), depart, kActif, k24000);
    add_episode(pop, mari, depart, deces, EpisodeState::Retirement, Cents{0});
    const PersonId veuve = conjoint(pop, ymd(1955, 3, 20));
    veuvage(pop, veuve, mari, ymd(1980, 6, 1));
    pop = rejouer(std::move(pop));

    CHECK_FALSE(ligne(pop, mari, mari, Regime::Rg).has_value());
    CHECK_FALSE(ligne(pop, mari, mari, Regime::Rafp).has_value());
    // La décote de la pension obtenue se transmet, elle.
    const PensionId propre = *ligne(pop, mari, mari, Regime::Sre);
    CHECK(pop.get<pensions::BaseAmount>()[propre] < pop.get<pensions::BaseAmountTauxPlein>()[propre]);
    const Date effet = ymd(2016, 4, 1);
    CHECK(reversion(pop, veuve, mari).a_l_effet == moitie(pension_de(pop, mari)));
    const Reversion rafp = reversion(pop, veuve, mari, Regime::Rafp);
    CHECK(rafp.coefficient == Taux{100'000});
    CHECK(rafp.capital > Cents{0});
    for (const Regime regime : {Regime::Sre, Regime::Rafp, Regime::Rg}) {
        CHECK(reversion(pop, veuve, mari, regime).effet == effet);
    }
}

TEST_CASE("réversion publique simulée : moins de deux ans de services, la RAFP seule",
          "[fast][legislation][fonction_publique][reversion]") {
    // 546 jours de services : rétablis au régime général, dont la réversion les compte.
    Population pop{2020y};
    const Date deces = ymd(2016, 3, 10);
    const PersonId mari = add_person(pop, add_household(pop), ymd(1949, 6, 15), deces, Sex::Male);
    add_episode(pop, mari, ymd(1976, 1, 1), ymd(2010, 1, 1), EpisodeState::EmploymentPrivate, k24000);
    add_episode(pop, mari, ymd(2010, 1, 1), ymd(2011, 7, 1), kSedentaire, k24000);
    add_episode(pop, mari, ymd(2011, 7, 1), deces, EpisodeState::Retirement, Cents{0});
    // Mort sans pension, un an de services.
    const PersonId jeune = add_person(pop, add_household(pop), ymd(1980, 6, 15), deces, Sex::Male);
    add_episode(pop, jeune, ymd(2015, 1, 1), deces, kSedentaire, k24000);
    const PersonId veuve = conjoint(pop, ymd(1955, 3, 20));
    veuvage(pop, veuve, mari, ymd(1980, 6, 1));
    const PersonId veuve2 = conjoint(pop, ymd(1980, 3, 20));
    veuvage(pop, veuve2, jeune, ymd(2005, 6, 1));
    pop = rejouer(std::move(pop));

    CHECK(rien(pop, veuve, mari));
    CHECK(rien(pop, veuve2, jeune));
    CHECK(reversion(pop, veuve, mari, Regime::Rg).mensuel > Cents{0});
    CHECK(reversion(pop, veuve2, jeune, Regime::Rafp).capital > Cents{0});
    // Le mari a touché sa prestation en capital : rien ne revient à sa veuve (arrêté, art. 4).
    CHECK(pop.get<pensions::Capital>()[*ligne(pop, mari, mari, Regime::Rafp)] > Cents{0});
    CHECK(rien(pop, veuve, mari, Regime::Rafp));
}

TEST_CASE("réversion publique simulée : défunt radié avant 2011 avec moins de quinze ans",
          "[fast][legislation][fonction_publique][reversion]") {
    // Dix ans de services, finis un jour plus tôt ou plus tard ; retraité en 2012, ou mort sans pension.
    // Radié avant 2011, le défunt n'a aucun droit public : sa veuve n'a que la réversion du régime
    // général, et la RAFP (EAD-076).
    const Date deces = ymd(2016, 3, 10);
    const bool retraite = GENERATE(true, false);
    INFO((retraite ? "retraité" : "mort sans pension"));
    Population pop{2020y};
    const auto defunt = [&](Date radiation) {
        const PersonId mari = add_person(pop, add_household(pop), ymd(1949, 6, 15), deces, Sex::Male);
        const Date fin = retraite ? ymd(2012, 1, 1) : deces;
        add_episode(pop, mari, ymd(1976, 1, 1), ymd(2001, 1, 1), EpisodeState::EmploymentPrivate, k24000);
        add_episode(pop, mari, ymd(2001, 1, 1), radiation, kSedentaire, k24000);
        add_episode(pop, mari, radiation, fin, EpisodeState::EmploymentPrivate, k24000);
        if (retraite) {
            add_episode(pop, mari, fin, deces, EpisodeState::Retirement, Cents{0});
        }
        const PersonId veuve = conjoint(pop, ymd(1955, 3, 20));
        veuvage(pop, veuve, mari, ymd(1980, 6, 1));
        return std::pair{mari, veuve};
    };
    const auto [avant, veuve_avant] = defunt(ymd(2010, 12, 31));
    const auto [apres, veuve_apres] = defunt(ymd(2011, 1, 1));
    pop = rejouer(std::move(pop));

    CHECK_FALSE(ligne(pop, avant, avant, Regime::Sre).has_value());
    CHECK(rien(pop, veuve_avant, avant));
    CHECK(ligne(pop, apres, apres, Regime::Sre).has_value() == retraite);
    CHECK(reversion(pop, veuve_apres, apres).mensuel > Cents{0});
    CHECK(reversion(pop, veuve_avant, avant, Regime::Rg).mensuel >
          reversion(pop, veuve_apres, apres, Regime::Rg).mensuel);
}

TEST_CASE("réversion publique simulée : décès avant le rejeu", "[fast][legislation][fonction_publique][reversion]") {
    // Mort en 2012, réversion servie depuis le 1/1/2014 au plus tôt (EAD-028), même si sa veuve
    // a vécu en couple entre-temps ; encore en couple ce jour-là, elle attend la fin de l'union.
    Population pop{2020y};
    const auto veuve_de = [&] {
        const PersonId mari = agent(pop, {.deces = ymd(2012, 5, 10), .depart = ymd(2011, 1, 1), .naissance = ymd(1948, 6, 15)});
        const PersonId veuve = conjoint(pop);
        veuvage(pop, veuve, mari, ymd(2003, 6, 1));
        return std::pair{veuve, mari};
    };
    const auto [veuve, mari] = veuve_de();
    nouvelle_union(pop, veuve, ymd(2012, 9, 1), ymd(2013, 9, 1));
    const auto [en_couple, mari2] = veuve_de();
    nouvelle_union(pop, en_couple, ymd(2012, 9, 1), ymd(2018, 9, 20));
    pop = rejouer(std::move(pop));
    const Reversion r = reversion(pop, veuve, mari);
    CHECK(r.effet == ymd(2014, 1, 1));
    CHECK(r.a_l_effet == moitie(pension_de(pop, mari)));
    CHECK(reversion(pop, en_couple, mari2).effet == ymd(2018, 10, 1));
}

TEST_CASE("réversion publique simulée : une seule servie, et droit ouvert plus tard",
          "[fast][legislation][fonction_publique][reversion]") {
    Population pop{2020y};
    const Cents eleve{10'000'000};  // assez de points pour une rente de la RAFP, et non un capital
    // 1. Veuve de deux agents, le 10/3/2015 puis le 20/7/2019 (L. 88 CPCMR) : la première
    //    réversion, suspendue au remariage, ne reprend pas ; la seconde est servie. À la RAFP, rien
    //    n'interdit le cumul.
    const PersonId premier = agent(pop, {.deces = ymd(2015, 3, 10), .depart = ymd(2013, 1, 1), .salaire = eleve});
    const PersonId second = agent(pop, {.deces = ymd(2019, 7, 20), .salaire = eleve});
    const PersonId veuve = conjoint(pop);
    veuvage(pop, veuve, premier, ymd(1996, 6, 1));
    veuvage(pop, veuve, second, ymd(2015, 6, 15));
    // 2. Seule ex-épouse, remariée au jour du décès : son droit s'ouvre quand l'union cesse
    //    (L. 44). Dans un autre cas, une seconde ex-épouse vit seule : le droit s'est ouvert à
    //    son profit.
    const auto divorce = [&](PersonId mari, Date de, Date a) {
        const PersonId p = conjoint(pop, ymd(1970, 1, 20));
        add_union(pop, p, mari, de, a, UnionEndReason::Separation, de);
        return p;
    };
    const PersonId mari = agent(pop, {.deces = ymd(2016, 5, 10), .salaire = k48000});
    const PersonId seule = divorce(mari, ymd(1990, 1, 1), ymd(2000, 1, 1));
    nouvelle_union(pop, seule, ymd(2005, 1, 1), ymd(2018, 9, 20), true);
    const PersonId mari2 = agent(pop, {.deces = ymd(2016, 5, 10), .salaire = k48000});
    const PersonId devancee = divorce(mari2, ymd(1990, 1, 1), ymd(2000, 1, 1));
    nouvelle_union(pop, devancee, ymd(2005, 1, 1), ymd(2018, 9, 20), true);
    const PersonId autre = divorce(mari2, ymd(2001, 1, 1), ymd(2009, 1, 1));
    // 3. Encore remariée à T0 : en attente.
    const PersonId mari3 = agent(pop, {.deces = ymd(2016, 5, 10), .salaire = k48000});
    const PersonId attend = divorce(mari3, ymd(1990, 1, 1), ymd(2000, 1, 1));
    nouvelle_union(pop, attend, ymd(2005, 1, 1), std::nullopt, true);
    pop = rejouer(std::move(pop));

    const Reversion a = reversion(pop, veuve, premier);
    const Reversion b = reversion(pop, veuve, second);
    CHECK(a.etat == Suspendue);
    CHECK(a.fin == ymd(2015, 7, 1));
    CHECK(a.mensuel == Cents{0});
    CHECK(a.conservee > Cents{0});
    CHECK(b.etat == DefinitiveEntiere);
    CHECK(b.effet == ymd(2019, 8, 1));
    CHECK(b.mensuel == b.a_l_effet);
    CHECK(reversion(pop, veuve, premier, Regime::Rafp).etat == DefinitiveEntiere);
    CHECK(reversion(pop, veuve, second, Regime::Rafp).etat == DefinitiveEntiere);

    const Reversion s = reversion(pop, seule, mari);
    CHECK(s.effet == ymd(2018, 10, 1));
    CHECK(s.a_l_effet == moitie(pension_de(pop, mari)));
    CHECK(rien(pop, devancee, mari2));
    CHECK(reversion(pop, autre, mari2).a_l_effet == moitie(pension_de(pop, mari2)));
    const auto attente = droit(pop, attend, mari3, Regime::Sre);
    REQUIRE(attente.has_value());
    CHECK(pop.get<droits_reversion::Etat>()[*attente] == EnAttente);
    CHECK_FALSE(pop.get<droits_reversion::DateEffet>()[*attente].has_value());
    CHECK_FALSE(ligne(pop, attend, mari3, Regime::Sre).has_value());
}

TEST_CASE("réversion publique simulée : non-cumul, ordre des ouvertures et des reprises",
          "[fast][legislation][fonction_publique][reversion]") {
    // Veuve du second agent un mois donné, elle attendait aussi, remariée, la réversion du premier,
    // dont elle avait divorcé : la dernière ouverte passe devant, l'autre attend toujours.
    Population pop{2020y};
    const auto agent_mort_le = [&](Date deces) {
        return agent(pop, {.deces = deces, .depart = ymd(2013, 1, 1), .salaire = k48000});
    };
    const PersonId q1 = agent_mort_le(ymd(2015, 3, 10));
    const PersonId q2 = agent_mort_le(ymd(2018, 8, 10));
    const PersonId x = conjoint(pop, ymd(1970, 1, 20));
    add_union(pop, x, q1, ymd(1990, 1, 1), ymd(2000, 1, 1), UnionEndReason::Separation, ymd(1990, 1, 1));
    veuvage(pop, x, q2, ymd(2005, 6, 1));
    // Deux réversions ouvertes, puis une troisième vie en couple : à la rupture, la dernière ouverte
    // reprend, pas la première.
    const PersonId q3 = agent_mort_le(ymd(2014, 6, 10));
    const PersonId q4 = agent_mort_le(ymd(2018, 8, 10));
    const PersonId y = conjoint(pop, ymd(1970, 1, 20));
    veuvage(pop, y, q3, ymd(1995, 6, 1));
    veuvage(pop, y, q4, ymd(2014, 7, 15));
    nouvelle_union(pop, y, ymd(2018, 10, 5), ymd(2019, 3, 10));
    // Deux ex-épouses en couple au décès : la première meurt avant la fin de son union, l'autre a
    // tout à la fin de la sienne.
    const PersonId q5 = agent_mort_le(ymd(2016, 5, 10));
    const PersonId morte = conjoint(pop, ymd(1970, 1, 20), ymd(2018, 5, 10));
    add_union(pop, morte, q5, ymd(1990, 1, 1), ymd(2000, 1, 1), UnionEndReason::Separation, ymd(1990, 1, 1));
    nouvelle_union(pop, morte, ymd(2005, 1, 1), ymd(2018, 5, 10));
    const PersonId separee = conjoint(pop, ymd(1970, 1, 20));
    add_union(pop, separee, q5, ymd(2001, 1, 1), ymd(2009, 1, 1), UnionEndReason::Separation, ymd(2001, 1, 1));
    nouvelle_union(pop, separee, ymd(2010, 1, 1), ymd(2018, 9, 20));
    pop = rejouer(std::move(pop));

    CHECK(reversion(pop, x, q2).effet == ymd(2018, 9, 1));
    CHECK(pop.get<droits_reversion::Etat>()[*droit(pop, x, q1, Regime::Sre)] == EnAttente);
    CHECK_FALSE(ligne(pop, x, q1, Regime::Sre).has_value());

    CHECK(reversion(pop, y, q3).etat == Suspendue);
    CHECK(reversion(pop, y, q3).fin == ymd(2014, 8, 1));
    const Reversion reprise = reversion(pop, y, q4);
    CHECK(reprise.etat == DefinitiveEntiere);
    CHECK(reprise.servi_annee == reprise.a_l_effet * std::int64_t{9});  // d'avril à décembre 2019

    CHECK_FALSE(ligne(pop, morte, q5, Regime::Sre).has_value());
    const Reversion tout = reversion(pop, separee, q5);
    CHECK(tout.effet == ymd(2018, 10, 1));
    CHECK(tout.a_l_effet == moitie(pension_de(pop, q5)));
}

TEST_CASE("réversion publique simulée : niveau des montants quand les prix montent",
          "[fast][legislation][fonction_publique][reversion]") {
    // Prix de test : + 1,5 % par an, revalorisation le 1er janvier depuis 2022.
    Population pop{2026y};
    const auto veuve_de = [&](Date deces_du_mari, std::optional<Date> deces = std::nullopt) {
        const PersonId mari = agent(pop, {.deces = deces_du_mari, .salaire = k48000});
        const PersonId veuve = conjoint(pop, ymd(1975, 3, 20), deces);
        veuvage(pop, veuve, mari, ymd(2003, 6, 1));
        return std::pair{veuve, mari};
    };
    // La réversion part de la pension servie l'année du décès, dix ans après son effet.
    const auto [veuve, mari] = veuve_de(ymd(2025, 5, 10));
    // Morte en 2024 : son montant s'arrête à cette année.
    const auto [morte, mari2] = veuve_de(ymd(2024, 1, 10), ymd(2024, 5, 10));
    // Droit ouvert deux ans après le décès : pension du mari revalorisée jusque-là.
    const PersonId mari3 = agent(pop, {.deces = ymd(2023, 5, 10), .salaire = k48000});
    const PersonId divorcee = conjoint(pop, ymd(1970, 1, 20));
    add_union(pop, divorcee, mari3, ymd(1990, 1, 1), ymd(2000, 1, 1), UnionEndReason::Separation, ymd(1990, 1, 1));
    nouvelle_union(pop, divorcee, ymd(2005, 1, 1), ymd(2025, 9, 20));
    pop = rejouer(std::move(pop));

    CHECK(reversion(pop, veuve, mari).a_l_effet == moitie(pension_de(pop, mari)));
    CHECK(proches(reversion(pop, veuve, mari).mensuel, part(moitie(pension_de(pop, mari)), 1'015, 1'000)));
    CHECK(reversion(pop, morte, mari2).mensuel == moitie(pension_de(pop, mari2)));
    CHECK(reversion(pop, divorcee, mari3).effet == ymd(2025, 10, 1));
    CHECK(proches(reversion(pop, divorcee, mari3).a_l_effet,
                  part(moitie(pension_de(pop, mari3)), 1'030'225, 1'000'000)));
}

TEST_CASE("réversion publique simulée : décès après la revalorisation de juillet 2022",
          "[fast][legislation][fonction_publique][reversion]") {
    // Barèmes publiés. La réversion part de la pension au niveau du 1er janvier 2022 : elle reçoit
    // au 1er janvier 2023 la hausse du 1er juillet 2022 aussi, bien qu'elle ait pris effet en
    // novembre. 1,04 × 1,008 = 1,04832, puis 1,053, 1,022 et 1,009.
    const TestLegislation cor{{}, cor_hypotheses()};
    ContexteRg ctx = cor.context();
    ctx.parts_fp.sre.fill(Taux{100'000});
    Population pop{2026y};
    const PersonId mari = agent(pop, {.deces = ymd(2022, 10, 10), .salaire = k48000});
    const PersonId veuve = conjoint(pop, ymd(1970, 3, 20));
    veuvage(pop, veuve, mari, ymd(2003, 6, 1));
    pop = rejouer(std::move(pop), ctx);
    const Reversion r = reversion(pop, veuve, mari);
    CHECK(r.effet == ymd(2022, 11, 1));
    CHECK(r.a_l_effet == moitie(pension_de(pop, mari)));
    const double attendu = static_cast<double>(r.a_l_effet.value()) * 1.04832 * 1.053 * 1.022 * 1.009;
    CHECK(proches(r.mensuel, Cents{std::llround(attendu)}, 2));  // quatre arrondis au centime
}

TEST_CASE("pensions publiques simulées : revalorisation de janvier 2020 selon la pension totale",
          "[fast][legislation][fonction_publique][reversion][historique]") {
    // Barèmes publiés, veufs depuis mai 2019. Sans autre pension, la réversion reste sous 2 000 € : 1,010.
    // Avec une pension propre, le total dépasse 2 014 € : 1,003 pour les deux (loi n° 2019-1446, article 81).
    const TestLegislation cor{{}, cor_hypotheses()};
    ContexteRg ctx = cor.context();
    ctx.parts_fp.sre.fill(Taux{100'000});
    Population pop{2020y};
    const PersonId mari = agent(pop, {.deces = ymd(2019, 5, 10), .salaire = k48000});
    const PersonId modeste = conjoint(pop);
    veuvage(pop, modeste, mari, ymd(2003, 6, 1));
    const PersonId epouse = agent(pop, {.deces = ymd(2019, 5, 10), .salaire = k48000});
    const PersonId aise = add_person(pop, add_household(pop), ymd(1950, 6, 15), std::nullopt, Sex::Male);
    add_episode(pop, aise, ymd(1980, 1, 1), ymd(2015, 7, 1), kSedentaire, k48000);
    add_episode(pop, aise, ymd(2015, 7, 1), std::nullopt, EpisodeState::Retirement, Cents{0});
    veuvage(pop, aise, epouse, ymd(2003, 6, 1));
    pop = rejouer(std::move(pop), ctx);  // l'audit complet recalcule les totaux
    const auto total = [&](PersonId p, PersonId origine) {
        return pop.get<pensions::TotalEn2019>()[*ligne(pop, p, origine, Regime::Sre)];
    };
    const auto fois = [](Cents x, double c) { return Cents{std::llround(static_cast<double>(x.value()) * c)}; };

    const Reversion seule = reversion(pop, modeste, mari);
    CHECK(total(modeste, mari) == seule.a_l_effet);
    CHECK(seule.a_l_effet < Cents{200'000});
    CHECK(proches(seule.mensuel, fois(seule.a_l_effet, 1.010)));

    const Reversion cumulee = reversion(pop, aise, epouse);
    const Cents a_l_effet = pop.get<pensions::AmountAtStart>()[*ligne(pop, aise, aise, Regime::Sre)];
    const Cents en_decembre = fois(a_l_effet, 1.001 * 1.008 * 1.003);
    CHECK(total(aise, aise) > Cents{201'400});
    // Sa rente RAFP y compte, à la valeur du point de 2019 : 0,04605 €, 0,04656 € en 2020.
    const Cents rafp = fois(pension_de(pop, aise, Regime::Rafp), 4'605.0 / 4'656.0);
    CHECK(rafp > Cents{0});
    CHECK(proches(total(aise, aise), en_decembre + cumulee.a_l_effet + rafp, 4));
    CHECK(total(aise, epouse) == total(aise, aise));
    CHECK(proches(cumulee.mensuel, fois(cumulee.a_l_effet, 1.003)));
    CHECK(cumulee.conservee == cumulee.mensuel);
    CHECK(proches(pension_de(pop, aise), fois(en_decembre, 1.003), 2));
}

TEST_CASE("pensions publiques simulées : point d'indice avant 2004",
          "[fast][legislation][fonction_publique][reversion][historique]") {
    // Barèmes publiés. Partis à 60 ans en juillet 1995 ; l'un vit en 2020, l'autre meurt en 2001 et sa réversion
    // s'ouvre en 2014 (EAD-028).
    const TestLegislation cor{{}, cor_hypotheses()};
    ContexteRg ctx = cor.context();
    ctx.parts_fp.sre.fill(Taux{100'000});
    Population pop{2020y};
    const PersonId ancien = add_person(pop, add_household(pop), ymd(1935, 6, 15), std::nullopt, Sex::Male);
    add_episode(pop, ancien, ymd(1960, 1, 1), ymd(1995, 7, 1), kSedentaire, k24000);
    add_episode(pop, ancien, ymd(1995, 7, 1), std::nullopt, EpisodeState::Retirement, Cents{0});
    const PersonId mari = agent(pop, {.deces = ymd(2001, 5, 10),
                                      .depart = ymd(1995, 7, 1),
                                      .naissance = ymd(1935, 6, 15),
                                      .recrutement = ymd(1960, 1, 1)});
    const PersonId veuve = conjoint(pop, ymd(1940, 3, 20));
    veuvage(pop, veuve, mari, ymd(1965, 6, 1));
    pop = rejouer(std::move(pop), ctx);
    // Valeur annuelle de l'indice 100 : 4847,73 € en juillet 1995, 5249,33 € en décembre 2002. Puis les taux publiés
    // au 1er janvier 2004 et ensuite. Au régime général, la hausse d'avant 2004 dépasse 12 %.
    const double point = 5249.33 / 4847.73;
    const double de_2004_a_2013 = 1.015 * 1.020 * 1.018 * 1.018 * 1.011 * 1.008 * 1.010 * 1.009 * 1.021 * 1.021 * 1.013;
    const double de_2015_a_2019 = 1.001 * 1.008 * 1.003;
    const auto fois = [](Cents x, double c) { return Cents{std::llround(static_cast<double>(x.value()) * c)}; };
    const auto a_l_effet = [&](PersonId p) { return pop.get<pensions::AmountAtStart>()[*ligne(pop, p, p, Regime::Sre)]; };
    CHECK(proches(pension_de(pop, ancien), fois(a_l_effet(ancien), point * de_2004_a_2013 * de_2015_a_2019 * 1.010), 15));
    const Reversion r = reversion(pop, veuve, mari);
    CHECK(r.effet == ymd(2014, 1, 1));
    CHECK(proches(r.a_l_effet, moitie(fois(a_l_effet(mari), point * de_2004_a_2013)), 15));
}

TEST_CASE("réversion publique simulée : RAFP, rente ou capital",
          "[fast][legislation][fonction_publique][reversion][rafp]") {
    // 200 000 € de salaire : plus de 2 000 points par an depuis 2005. La moitié dépasse 5 125
    // points : rente, suspendue comme la réversion publique. Au quart de ce salaire : capital,
    // que le remariage de la veuve, l'année même, ne touche pas.
    Population pop{2020y};
    const auto veuve_de = [&](Cents salaire, std::optional<Date> union_le) {
        const PersonId mari = add_person(pop, add_household(pop), ymd(1965, 6, 15), ymd(2017, 5, 10), Sex::Male);
        add_episode(pop, mari, ymd(1990, 1, 1), ymd(2017, 5, 10), kSedentaire, salaire);
        const PersonId veuve = conjoint(pop);
        veuvage(pop, veuve, mari, ymd(2003, 6, 1));
        if (union_le) {
            nouvelle_union(pop, veuve, *union_le, std::nullopt, true);
        }
        return std::pair{veuve, mari};
    };
    const auto [rentiere, mari1] = veuve_de(Cents{20'000'000}, ymd(2018, 3, 15));
    const auto [capitaliste, mari2] = veuve_de(Cents{5'000'000}, ymd(2017, 8, 15));
    const auto [libre, mari3] = veuve_de(Cents{20'000'000}, std::nullopt);
    pop = rejouer(std::move(pop));

    const Reversion r = reversion(pop, rentiere, mari1, Regime::Rafp);
    CHECK(r.points > CentiPoints{512'500});
    CHECK(r.a_l_effet > Cents{0});
    CHECK(r.capital == Cents{0});
    CHECK(r.etat == Suspendue);
    CHECK(r.fin == ymd(2018, 4, 1));
    CHECK(r.mensuel == Cents{0});
    // Le remariage suspend la réversion publique, pas le capital.
    CHECK(reversion(pop, capitaliste, mari2).fin == ymd(2017, 9, 1));
    const Reversion c = reversion(pop, capitaliste, mari2, Regime::Rafp);
    CHECK(c.etat == DefinitiveEntiere);
    CHECK_FALSE(c.fin.has_value());
    CHECK(c.capital > Cents{0});
    CHECK(c.a_l_effet == Cents{0});
    CHECK(c.servi_annee == Cents{0});

    // La rente suit la valeur du point, servie ou suspendue : 0,05505 € au 1/1/2024. Mort à 51
    // ans, liquidé à l'âge légal, 63 ans 3 mois : majoration de 1,05.
    simuler(pop, 2023y);
    const Reversion l = reversion(pop, libre, mari3, Regime::Rafp);
    CHECK(l.etat == DefinitiveEntiere);
    CHECK(l.coefficient == Taux{105'000});
    CHECK(l.mensuel.value() == (l.points.value() * std::int64_t{5'505 * 105} + 60'000'000) / 120'000'000);
    CHECK(l.mensuel > l.a_l_effet);
    CHECK(reversion(pop, rentiere, mari1, Regime::Rafp).conservee == l.mensuel);
}

TEST_CASE("réversion publique simulée : limite de la CNRACL",
          "[fast][legislation][fonction_publique][reversion]") {
    // 16 000 € de salaire, donc 12 800 € de traitement à 20 % de primes, ou 12 000 € à 25 % : le
    // minimum garanti de 15 219,93 € par an le dépasse. La réversion est de la moitié du
    // traitement à la CNRACL, de la moitié de la pension au SRE.
    for (const Regime regime : {Regime::Sre, Regime::Cnracl}) {
        Population pop{2020y};
        const PersonId mari = agent(pop, {.deces = ymd(2019, 5, 10), .recrutement = ymd(1970, 7, 1), .salaire = Cents{1'600'000}});
        const PersonId veuve = conjoint(pop);
        veuvage(pop, veuve, mari, ymd(2003, 6, 1));
        pop = rejouer(std::move(pop), etat(regime));
        const Cents pension = pension_de(pop, mari, regime);
        const Reversion r = reversion(pop, veuve, mari, regime);
        std::optional<Cents> traitement;
        for (const DroitsFpId k : pop.table<DroitsFp>().row_ids()) {
            if (pop.get<droits_fp::Person>()[k] == mari && pop.get<droits_fp::Year>()[k] == 2014y) {
                traitement = pop.get<droits_fp::Traitement>()[k];
            }
        }
        REQUIRE(traitement.has_value());
        CHECK(pension * std::int64_t{12} > *traitement);
        if (regime == Regime::Sre) {
            CHECK(r.a_l_effet == moitie(pension));
        } else {
            CHECK(proches(r.a_l_effet, part(*traitement, 1, 24), 2));
        }
    }
    // Décès dix ans après le départ : la limite a suivi la pension, + 1,5 % de 2022 à 2025.
    Population pop{2026y};
    const PersonId mari = agent(pop, {.deces = ymd(2025, 5, 10), .recrutement = ymd(1970, 7, 1), .salaire = Cents{1'600'000}});
    const PersonId veuve = conjoint(pop);
    veuvage(pop, veuve, mari, ymd(2003, 6, 1));
    pop = rejouer(std::move(pop), etat(Regime::Cnracl));
    const DroitsFpId derniere = [&] {
        DroitsFpId k = DroitsFpId::invalid();
        for (const DroitsFpId r : pop.table<DroitsFp>().row_ids()) {
            k = pop.get<droits_fp::Year>()[r] == 2014y ? r : k;
        }
        return k;
    }();
    const Cents moitie_du_traitement = part(pop.get<droits_fp::Traitement>()[derniere], 1, 24);
    CHECK(proches(reversion(pop, veuve, mari, Regime::Cnracl).a_l_effet,
                  part(moitie_du_traitement, 1'061'364, 1'000'000), 4));
}

TEST_CASE("réversion publique simulée : traitement moyen de 25 ans, mort sans pension et limite de la CNRACL",
          "[fast][legislation][fonction_publique][reversion]") {
    // Réforme en vigueur dès 2010 pour ce test : le rejeu l'applique, en euros constants.
    const TestLegislation loi{legislation::ReformeRg{}, test_hypotheses(), legislation::ReformeAgircArrco{},
                              legislation::ReformeAspa{},
                              legislation::ReformeFp{.effet_a_partir_du = ymd(2010, 1, 1),
                                                     .annees_traitement_reference = years{25}}};
    const auto reforme = [&](Taux sre) {
        ContexteRg c = loi.context();
        c.parts_fp.sre.fill(sre);
        return c;
    };
    // Agent en poste sans interruption, dont le salaire change le 1er janvier `hausse`.
    const auto veuve_de = [](Population& pop, Date naissance, Date recrutement, Date hausse, Cents avant, Cents apres,
                             std::optional<Date> depart, Date deces) {
        const PersonId p = add_person(pop, add_household(pop), naissance, deces, Sex::Male);
        add_episode(pop, p, recrutement, hausse, kSedentaire, avant);
        add_episode(pop, p, hausse, depart.value_or(deces), kSedentaire, apres);
        if (depart) {
            add_episode(pop, p, *depart, deces, EpisodeState::Retirement, Cents{0});
        }
        const PersonId veuve = conjoint(pop);
        veuvage(pop, veuve, p, ymd(2003, 6, 1));
        return std::pair{veuve, p};
    };
    SECTION("mort en activité, sans pension") {
        // En poste du 1/1/1980 au 10/5/2019 : 157 trimestres sur 167. Traitement de 18 000 €,
        // puis de 27 000 € à partir de 2000 : 20 années, dont 2019 ramenée à une année pleine.
        //   droit : 27 000 × 75 % × 157 / 167 / 12 = 1 586,45 ; la moitié, 793,23 €
        //   réforme : (20 × 27 000 + 5 × 18 000) / 25 = 25 200 ; 1 480,69 ; la moitié, 740,34 €
        for (const bool reformee : {false, true}) {
            CAPTURE(reformee);
            Population pop{2020y};
            const auto [veuve, mari] = veuve_de(pop, ymd(1960, 6, 15), ymd(1980, 1, 1), ymd(2000, 1, 1), k24000,
                                                Cents{3'600'000}, std::nullopt, ymd(2019, 5, 10));
            pop = rejouer(std::move(pop), reformee ? reforme(Taux{100'000}) : etat());
            CHECK_FALSE(ligne(pop, mari, mari, Regime::Sre).has_value());
            CHECK(proches(reversion(pop, veuve, mari).a_l_effet, Cents{reformee ? 74'034 : 79'323}));
        }
    }
    SECTION("limite de la CNRACL") {
        // Pension portée au minimum garanti, au-dessus du traitement : la réversion est la moitié
        // du traitement de référence. 20 % de primes : 9 600 € de traitement, puis 12 800 € de
        // 1996 à 2015, 20 années.
        //   droit : 12 800 / 24 = 533,33 €
        //   réforme : (20 × 12 800 + 5 × 9 600) / 25 = 12 160 ; 506,67 €
        for (const bool reformee : {false, true}) {
            CAPTURE(reformee);
            Population pop{2020y};
            const auto [veuve, mari] = veuve_de(pop, ymd(1950, 6, 15), ymd(1970, 7, 1), ymd(1996, 1, 1),
                                                Cents{1'200'000}, Cents{1'600'000}, ymd(2015, 7, 1), ymd(2019, 5, 10));
            pop = rejouer(std::move(pop), reformee ? reforme(Taux{0}) : etat(Regime::Cnracl));
            CHECK(pension_de(pop, mari, Regime::Cnracl) > Cents{110'000});
            CHECK(proches(reversion(pop, veuve, mari, Regime::Cnracl).a_l_effet, Cents{reformee ? 50'667 : 53'333}, 2));
        }
    }
}

TEST_CASE("réversion publique simulée : l'audit et les invariants détectent une ligne altérée",
          "[fast][legislation][fonction_publique][reversion][audit]") {
    Population pop{2020y};
    const auto veuve_de = [&](Date deces) {
        const PersonId mari = agent(pop, {.deces = deces, .salaire = k48000});
        const PersonId veuve = conjoint(pop);
        veuvage(pop, veuve, mari, ymd(2003, 6, 1));
        return std::pair{veuve, mari};
    };
    const auto [servie, mari1] = veuve_de(ymd(2016, 5, 10));
    const auto [suspendue, mari2] = veuve_de(ymd(2016, 5, 10));
    nouvelle_union(pop, suspendue, ymd(2018, 3, 15), std::nullopt);
    // Deux fois veuve (L. 88) : la première réversion reste suspendue.
    const PersonId premier = agent(pop, {.deces = ymd(2015, 3, 10), .depart = ymd(2013, 1, 1), .salaire = k48000});
    const PersonId second = agent(pop, {.deces = ymd(2019, 7, 20), .salaire = k48000});
    const PersonId veuve = conjoint(pop);
    veuvage(pop, veuve, premier, ymd(1996, 6, 1));
    veuvage(pop, veuve, second, ymd(2015, 6, 15));
    // Droit au régime général, d'un assuré qui n'a pas de service public.
    const PersonId salarie = add_person(pop, add_household(pop), ymd(1950, 6, 15), ymd(2016, 5, 10), Sex::Male);
    add_episode(pop, salarie, ymd(1970, 1, 1), ymd(2015, 7, 1), EpisodeState::EmploymentPrivate, k24000);
    add_episode(pop, salarie, ymd(2015, 7, 1), ymd(2016, 5, 10), EpisodeState::Retirement, Cents{0});
    const PersonId veuve_rg = conjoint(pop, ymd(1955, 3, 20));
    veuvage(pop, veuve_rg, salarie, ymd(1980, 6, 1));
    pop = rejouer(std::move(pop));
    const auto invariants = [&](InvariantId id) {
        const auto v = validate(pop);
        const auto w = validate_droits(pop);
        const auto de = [&](const Violation& x) { return x.invariant == id; };
        return std::ranges::any_of(v, de) || std::ranges::any_of(w, de);
    };
    const DroitsReversionId d = *droit(pop, servie, mari1, Regime::Sre);
    const PensionId p = *ligne(pop, servie, mari1, Regime::Sre);
    const PensionId rafp = *ligne(pop, servie, mari1, Regime::Rafp);
    const std::vector<AuditFinding> publique{{AuditKind::ReversionPubliqueMismatch, servie, 2016y}};
    const auto audit = [&] { return audit_legislation(pop, etat()); };

    SECTION("montant servi") {
        pop.get_mut<pensions::MonthlyAmount>()[p] += Cents{1};
        CHECK(audit() == publique);
        CHECK(audit_legislation(pop, etat(), AuditScope::only(2019y)) == publique);
        CHECK(validate_droits(pop) == std::vector<Violation>{{InvariantId::ReversionPubliqueMismatch, d}});
    }
    SECTION("montant conservé") {
        pop.get_mut<droits_reversion::BaseAmount>()[d] += Cents{1};
        CHECK(audit() == publique);
        CHECK(validate_droits(pop) == std::vector<Violation>{{InvariantId::ReversionPubliqueMismatch, d}});
    }
    SECTION("mensualités") {
        pop.get_mut<droits_reversion::ServiAnnee>()[d] += Cents{1};
        CHECK(audit() == publique);
    }
    SECTION("prestation RAFP") {
        pop.get_mut<pensions::Capital>()[rafp] += Cents{1};
        CHECK(audit() == std::vector<AuditFinding>{{AuditKind::ReversionRafpMismatch, servie, 2016y}});
    }
    SECTION("composantes de la pension servie") {
        SECTION("base") {
            pop.get_mut<pensions::BaseAmount>()[p] -= Cents{1};
        }
        SECTION("date de fin") {
            pop.get_mut<pensions::End>()[p] = ymd(2018, 5, 1);
        }
        CHECK(validate_droits(pop) == std::vector<Violation>{{InvariantId::ReversionPubliqueMismatch, d}});
        CHECK(audit() == publique);
    }
    SECTION("contenu d'une ligne de droits") {
        const DroitsReversionId rg = *droit(pop, veuve_rg, salarie, Regime::Rg);
        SECTION("date définitive") {
            pop.get_mut<droits_reversion::DateDefinitive>()[d] = ymd(2016, 7, 1);
        }
        SECTION("majoration pour enfants à la RAFP") {
            const DroitsReversionId r = *droit(pop, servie, mari1, Regime::Rafp);
            pop.get_mut<droits_reversion::MajorationAmount>()[r] = Cents{1};
        }
        SECTION("montant d'un droit en attente") {
            const DroitsReversionId r = add_droits_reversion(pop, veuve_rg, mari1, std::nullopt, Regime::Sre);
            pop.get_mut<droits_reversion::BaseAmount>()[r] = Cents{1};
        }
        SECTION("droit du régime général suspendu") {
            pop.get_mut<droits_reversion::Etat>()[rg] = Suspendue;
        }
        SECTION("majoration au régime général") {
            pop.get_mut<droits_reversion::MajorationAmount>()[rg] = Cents{1};
        }
        CHECK(invariants(InvariantId::DroitsReversionInconsistent));
    }
    SECTION("régime du droit") {
        pop.get_mut<droits_reversion::Regime>()[d] = Regime::Cnracl;
        CHECK(invariants(InvariantId::ReversionWithoutDroit));
        CHECK(invariants(InvariantId::DroitsReversionWithoutPension));
        CHECK(invariants(InvariantId::ReversionPubliqueMismatch));  // ce n'est pas le versant du défunt
        CHECK(std::ranges::find(publique, audit().front()) != publique.end());
    }
    SECTION("un capital ne se suspend pas") {
        pop.get_mut<pensions::End>()[rafp] = ymd(2018, 5, 1);
        CHECK(invariants(InvariantId::PensionEndInconsistent));
    }
    SECTION("deux réversions publiques servies") {
        const DroitsReversionId un = *droit(pop, veuve, premier, Regime::Sre);
        const PensionId pn = *ligne(pop, veuve, premier, Regime::Sre);
        const Cents montant = pop.get<droits_reversion::BaseAmount>()[un];
        pop.get_mut<droits_reversion::Etat>()[un] = DefinitiveEntiere;
        pop.get_mut<pensions::End>()[pn] = std::nullopt;
        pop.get_mut<pensions::MonthlyAmount>()[pn] = montant;
        pop.get_mut<pensions::BaseAmount>()[pn] = montant;
        pop.get_mut<pensions::BaseAmountTauxPlein>()[pn] = montant;
        CHECK(invariants(InvariantId::ReversionPubliqueNonSuspendue));
        CHECK_FALSE(invariants(InvariantId::ReversionPubliqueMismatch));
        CHECK(audit() == std::vector<AuditFinding>{{AuditKind::ReversionPubliqueMismatch, veuve, 2015y}});
    }
    SECTION("lignes en trop") {
        // Droit en attente d'une personne qui n'a pas épousé l'agent.
        SECTION("droit") {
            add_droits_reversion(pop, veuve_rg, mari1, std::nullopt, Regime::Sre);
            CHECK(audit() == std::vector<AuditFinding>{{AuditKind::ReversionPubliqueMismatch, veuve_rg, 2016y}});
        }
        SECTION("pension") {
            // Il lui manque aussi le total de décembre 2019.
            add_pension_publique(pop, veuve_rg, Regime::Sre, mari1, ymd(2016, 6, 1), Cents{10'000});
            CHECK(audit() == std::vector<AuditFinding>{{AuditKind::PensionMismatch, veuve_rg, 2019y},
                                                       {AuditKind::ReversionPubliqueMismatch, veuve_rg, 2016y}});
        }
        SECTION("pension en double") {
            add_pension_publique(pop, servie, Regime::Sre, mari1, ymd(2016, 6, 1), Cents{10'000});
            CHECK(audit() == std::vector<AuditFinding>{{AuditKind::PensionMismatch, servie, 2019y}, publique.front()});
        }
    }
    SECTION("servie à qui vit en couple") {
        const DroitsReversionId ds = *droit(pop, suspendue, mari2, Regime::Sre);
        const PensionId ps = *ligne(pop, suspendue, mari2, Regime::Sre);
        const Cents montant = pop.get<droits_reversion::BaseAmount>()[ds];
        pop.get_mut<droits_reversion::Etat>()[ds] = DefinitiveEntiere;
        pop.get_mut<pensions::End>()[ps] = std::nullopt;
        pop.get_mut<pensions::MonthlyAmount>()[ps] = montant;
        pop.get_mut<pensions::BaseAmount>()[ps] = montant;
        pop.get_mut<pensions::BaseAmountTauxPlein>()[ps] = montant;
        CHECK(audit() == std::vector<AuditFinding>{{AuditKind::ReversionPubliqueMismatch, suspendue, 2016y}});
        CHECK(describe(validate(pop)) == describe(std::vector<Violation>{}));
        CHECK(validate_droits(pop) == std::vector<Violation>{{InvariantId::ReversionPubliqueNonSuspendue, ds}});
    }
}

namespace {

/// Refuse les réversions publiques.
struct ReversionEnPanne : CatalaBackend {
    using CatalaBackend::CatalaBackend;
    [[nodiscard]] BatchResult reversion_fp(const ReversionFpIn& in, const ReversionFpOut&) const {
        return std::unexpected{std::vector<LegislationFailure>{{in.person.front(), LegislationError::AssertionFailed}}};
    }
};

}  // namespace

TEST_CASE("réversion publique simulée : un échec est journalisé et arrête la simulation",
          "[fast][legislation][fonction_publique][reversion]") {
    // Mort le 10/12/2019 : la réversion prend effet le 1/1/2020, première année simulée.
    Population pop{2020y};
    const PersonId mari = agent(pop, {.deces = ymd(2019, 12, 10)});
    const PersonId veuve = conjoint(pop);
    veuvage(pop, veuve, mari, ymd(2003, 6, 1));
    pop = rejouer(std::move(pop));
    CHECK(rien(pop, veuve, mari));
    Population saine = pop;
    simuler(saine, 2020y);
    CHECK(reversion(saine, veuve, mari).effet == ymd(2020, 1, 1));

    const BasicTestLegislation<ReversionEnPanne> loi;
    const EngineParams params = quiet_params();
    const AnnualScheduler scheduler = make_annual_scheduler(params, loi.context());
    const auto arret = simulate(pop, scheduler,
                                SimulationOptions{.seed = rng::Seed{1}, .last_year = 2020y, .validate = ValidateEachYear::No});
    REQUIRE_FALSE(arret.has_value());
    REQUIRE(pop.size<LegislationLog>() == 1);
    CHECK(pop.get<legislation_log::Person>()[LegislationLogId{0}] == veuve);
    CHECK(pop.get<legislation_log::Call>()[LegislationLogId{0}] == LegislationCall::ReversionFp);
    CHECK(rien(pop, veuve, mari));
}

TEST_CASE("réversion publique simulée : une réforme du défunt lie son conjoint",
          "[fast][legislation][fonction_publique][reversion][paired]") {
    // Âge d'ouverture relevé d'un an pour les générations 1965 et suivantes : l'agent, parti à
    // 65 ans, perd de la surcote. Il n'a cotisé qu'au public : sa veuve n'a pas d'autre
    // réversion. Une compagne non mariée n'est pas liée.
    ReformeRg reforme;
    reforme.decalage_age_ouverture_droits = months{12};
    reforme.decalage_aod_nes_a_partir_du = ymd(1965, 1, 1);
    reforme.decalage_aod_effet_a_partir_du = ymd(2028, 1, 1);
    Population pop{2036y};
    const auto agent_ne_en = [&](int annee) {
        return agent(pop, {.deces = ymd(2033, 5, 10),
                           .depart = ymd(2031, 1, 1),
                           .naissance = ymd(annee, 2, 3),
                           .recrutement = ymd(1985, 1, 1),
                           .salaire = k48000});
    };
    const PersonId vise = agent_ne_en(1965);
    const PersonId veuve = conjoint(pop, ymd(1960, 3, 20));
    veuvage(pop, veuve, vise, ymd(2010, 6, 1));
    const PersonId compagne = conjoint(pop, ymd(1960, 3, 20));
    add_union(pop, compagne, vise, ymd(2005, 6, 1), ymd(2009, 6, 1), UnionEndReason::Separation);
    // Morte avant la date d'effet : rien ne peut changer pour elle.
    const PersonId vise2 = agent_ne_en(1965);
    const PersonId morte = conjoint(pop, ymd(1960, 3, 20), ymd(2033, 5, 25));
    veuvage(pop, morte, vise2, ymd(2010, 6, 1));
    // Morte le mois de la date d'effet : une mensualité.
    const PersonId vise3 = agent_ne_en(1965);
    const PersonId un_mois = conjoint(pop, ymd(1960, 3, 20), ymd(2033, 6, 20));
    veuvage(pop, un_mois, vise3, ymd(2010, 6, 1));
    const PersonId non_vise = agent_ne_en(1964);
    const PersonId veuve2 = conjoint(pop, ymd(1960, 3, 20));
    veuvage(pop, veuve2, non_vise, ymd(2010, 6, 1));

    BasicTestLegislation<CatalaBackend> loi{reforme};
    ContexteRg ctx = loi.context();
    ctx.parts_fp.sre.fill(Taux{100'000});
    const Population ref = rejouer(pop);
    const Population var = rejouer(pop, ctx);
    const output::PairingSpec spec{2036y, 2036y, output::reform_scope({}, {.rg = reforme}), etat().indices};
    const output::PensionCumul cumul{*etat().indices};
    const auto ecarts = output::pair_individuals(ref, var, cumul, cumul, {}, spec);
    REQUIRE(ecarts.has_value());
    const auto a = person_records(ref);
    const auto b = person_records(var);
    const auto lien = [&](PersonId p) {
        const auto it = std::ranges::find(*ecarts, p, &output::PairedPerson::person);
        REQUIRE(it != ecarts->end());
        CHECK_FALSE(it->concerned);
        return std::pair{it->link, a[p.value()] != b[p.value()]};
    };
    CHECK(reversion(ref, veuve, vise).mensuel > reversion(var, veuve, vise).mensuel);
    CHECK(lien(veuve) == std::pair{output::Link::Reversion, true});
    CHECK(lien(compagne) == std::pair{output::Link::None, false});
    CHECK(lien(veuve2) == std::pair{output::Link::None, false});
    // Observée depuis 2030, pour y trouver aussi les morts de 2033.
    const output::PairingSpec depuis_2030{2030y, 2036y, output::reform_scope({}, {.rg = reforme}), etat().indices};
    const auto champ = output::pair_individuals(ref, var, cumul, cumul, {}, depuis_2030);
    REQUIRE(champ.has_value());
    const auto place = [&](PersonId p) {
        const auto it = std::ranges::find(*champ, p, &output::PairedPerson::person);
        REQUIRE(it != champ->end());
        return it->link;
    };
    CHECK(place(morte) == output::Link::Aspa);  // par la pension de son mari, avant 2033
    CHECK(place(un_mois) == output::Link::Reversion);
    CHECK(a[un_mois.value()] != b[un_mois.value()]);
    CHECK(a[morte.value()] == b[morte.value()]);
}
