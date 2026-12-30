// Réversion Agirc-Arrco (J3, tâche 8).
//
// 1. Cas types de legislation/agirc_arrco/tests/test_aa_reversion.catala_fr (calculs
//    détaillés à la main dans ce fichier), par l'adaptateur C++. Le backend natif délègue
//    cette famille à Catala.
// 2. Réversions simulées : populations construites à la main puis rejouées. Les points
//    attendus se calculent ici, à partir de ceux du défunt.

#include "support/engine_support.hpp"
#include "support/population_gen.hpp"

#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/native_backend.hpp"
#include "microsim/legislation/reversion_agirc_arrco.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using namespace microsim::testing;
using namespace std::chrono;

constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

const BaremesRg& baremes() {
    static const BaremesRg b = [] {
        auto r = charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
        REQUIRE(r.has_value());
        return *std::move(r);
    }();
    return b;
}

struct MariageCas {
    Date debut;
    Date fin;
    AyantDroit de = AyantDroit::Beneficiaire;
};

constexpr Date kDeces = ymd(2026, 11, 20);

/// Par défaut, le cas 1 : 4 000 points et 400 de majoration, 160 trimestres.
struct Cas {
    std::vector<MariageCas> mariages{{ymd(1985, 6, 1), kDeces}};
    Taux coefficient{100'000};
    std::int32_t duree = 160;
    Date naissance = ymd(1960, 5, 10);
    Date effet = ymd(2026, 12, 1);
    std::optional<Date> remariage = std::nullopt;
};

struct Lot {
    std::vector<PersonId> person;
    std::vector<Date> naissance, deces, effet, debut, fin;
    std::vector<CentiPoints> points, majoration, points_out, majoration_out;
    std::vector<Taux> coefficient;
    std::vector<Trimestres> duree;
    std::vector<std::uint32_t> offsets{0};
    std::vector<AyantDroit> ayant_droit;
    std::vector<std::optional<Date>> remariage, extinction;

    void add(const Cas& c) {
        person.push_back(PersonId{static_cast<std::uint32_t>(person.size() + 100)});
        naissance.push_back(c.naissance);
        deces.push_back(kDeces);
        effet.push_back(c.effet);
        points.emplace_back(400'000);
        majoration.emplace_back(40'000);
        coefficient.push_back(c.coefficient);
        duree.emplace_back(c.duree);
        remariage.push_back(c.remariage);
        for (const MariageCas& m : c.mariages) {
            debut.push_back(m.debut);
            fin.push_back(m.fin);
            ayant_droit.push_back(m.de);
        }
        offsets.push_back(static_cast<std::uint32_t>(debut.size()));
        points_out.emplace_back(-1);
        majoration_out.emplace_back(-1);
        extinction.emplace_back();
    }

    template <class Backend>
    BatchResult run(const Backend& backend) {
        return backend.reversion_agirc_arrco(
            ReversionAgircArrcoIn{person, naissance, deces, effet, points, coefficient, majoration, duree,
                                  MariagesRg{offsets, debut, fin, ayant_droit}, remariage},
            ReversionAgircArrcoOut{points_out, majoration_out, extinction});
    }
};

// --- Populations construites -------------------------------------------------------

struct Vie {
    Date naissance;
    std::optional<Date> deces = std::nullopt;
    std::optional<Date> emploi_du = std::nullopt;
    std::optional<Date> retraite = std::nullopt;
    Sex sexe = Sex::Female;
};

PersonId personne(Population& pop, const Vie& v) {
    const PersonId p = add_person(pop, add_household(pop), v.naissance, v.deces, v.sexe);
    if (v.emploi_du) {
        add_episode(pop, p, *v.emploi_du, v.retraite ? v.retraite : v.deces, EpisodeState::EmploymentPrivate,
                    Cents{2'000'000});
    }
    if (v.retraite) {
        add_episode(pop, p, *v.retraite, v.deces, EpisodeState::Retirement, Cents{0});
    }
    return p;
}

/// Né le 15/6/1945, en emploi privé depuis le 1/7/1965 (172 trimestres), retraité à 63 ans.
PersonId assure(Population& pop, Date deces) {
    return personne(pop, {.naissance = ymd(1945, 6, 15),
                          .deces = deces,
                          .emploi_du = ymd(1965, 7, 1),
                          .retraite = ymd(2008, 7, 1),
                          .sexe = Sex::Male});
}

void divorce(Population& pop, PersonId a, PersonId b, Date mariage, Date fin) {
    add_union(pop, a, b, mariage, fin, UnionEndReason::Separation, mariage);
}
void veuvage(Population& pop, PersonId a, PersonId b, Date mariage) {
    add_union(pop, a, b, mariage, pop.get<persons::DeathDate>()[b], UnionEndReason::Widowhood, mariage);
}
/// Union en cours, mariée si `mariage` est donné ; un seul ménage.
void union_en_cours(Population& pop, PersonId a, PersonId b, Date debut, std::optional<Date> mariage) {
    add_union(pop, a, b, debut, std::nullopt, UnionEndReason::Ongoing, mariage);
    pop.get_mut<persons::Household>()[b] = pop.get<persons::Household>()[a];
}

Population rejouer(Population pop) {
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, reference_legislation(), DepartureParams{},
                            rng::Seed{0}, rng::Replication{0});
    REQUIRE(r.has_value());
    const auto violations = validate(*r);
    INFO(describe(violations));
    REQUIRE(violations.empty());
    REQUIRE(validate_droits(*r).empty());
    REQUIRE(audit_legislation(*r, reference_legislation()).empty());
    return std::move(*r);
}

std::optional<PensionId> ligne(const Population& pop, PersonId p, PersonId origine) {
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Regime>()[r] == Regime::AgircArrco && pop.get<pensions::Person>()[r] == p &&
            pop.get<pensions::Origin>()[r] == origine) {
            return r;
        }
    }
    return std::nullopt;
}

CentiPoints points(const Population& pop, PensionId r) { return pop.get<pensions::Points>()[r]; }

PointsAcquis points_par_periode(const Population& pop, PersonId p) {
    PointsAcquis acquis;
    for (const DroitsAgircArrcoId r : pop.table<DroitsAgircArrco>().row_ids()) {
        if (pop.get<droits_agirc_arrco::Person>()[r] == p) {
            acquis.ajouter(pop.get<droits_agirc_arrco::Year>()[r], pop.get<droits_agirc_arrco::PointsTranche1>()[r],
                           pop.get<droits_agirc_arrco::PointsTranche2>()[r]);
        }
    }
    return acquis;
}

CentiPoints points_acquis_par(const Population& pop, PersonId p) { return points_par_periode(pop, p).total(); }

/// 60 % des points, à la part num / den, au centième le plus proche.
CentiPoints reverses(CentiPoints p, std::int64_t num = 1, std::int64_t den = 1) {
    return CentiPoints{(2 * p.value() * 60 * num + 100 * den) / (200 * den)};
}

}  // namespace

TEMPLATE_TEST_CASE("réversion Agirc-Arrco : cas types", "[fast][legislation][reversion]", CatalaBackend,
                   NativeBackend) {
    const TestType backend{baremes()};
    constexpr auto kAutre = AyantDroit::Autre;
    const MariageCas ex{ymd(1980, 5, 1), ymd(1995, 5, 1)};
    const MariageCas ex_autre{ymd(1980, 5, 1), ymd(1995, 5, 1), kAutre};
    Lot lot;
    lot.add({});                                                                            // 1 : conjoint seul
    lot.add({.naissance = ymd(1972, 3, 15), .effet = ymd(2027, 4, 1)});                      // 2 : 55 ans
    lot.add({.mariages = {{ymd(1959, 6, 3), ymd(1970, 4, 25)}}});                            // 3 : ex-conjoint seul
    lot.add({.mariages = {{ymd(1980, 6, 15), ymd(2010, 6, 15)}}, .duree = 180});             // 4 : durée plafonnée
    lot.add({.mariages = {{ymd(1980, 5, 1), ymd(1990, 5, 1)}, {ymd(1995, 1, 1), ymd(2010, 1, 1), kAutre}}});  // 5
    lot.add({.mariages = {{ymd(1980, 5, 1), ymd(1990, 5, 1)}, {ymd(1995, 1, 1), ymd(2010, 1, 1), kAutre}},
             .duree = 80});                                                                 // 5 : au prorata
    lot.add({.mariages = {ex_autre, {ymd(2000, 9, 10), kDeces}}});                           // 6 : conjoint
    lot.add({.mariages = {ex, {ymd(2000, 9, 10), kDeces, kAutre}}});                         // 6 : ex-conjoint
    lot.add({.remariage = ymd(2028, 7, 14)});                                                // 8 : remariage après
    lot.add({.coefficient = Taux{92'000}});                                                  // 9 : minoration
    lot.add({.coefficient = Taux{43'000}});                                                  // 9 : limite
    lot.add({.mariages = {{ymd(1980, 1, 10), ymd(1985, 1, 10)},
                          {ymd(1986, 2, 1), ymd(1989, 8, 1), kAutre},
                          {ymd(1990, 3, 5), kDeces}}});                                      // 10
    REQUIRE(lot.run(backend).has_value());
    const std::vector<std::int64_t> attendus{240'000, 240'000, 65'000,  167'442, 60'000,  96'000,
                                             152'551, 87'449,  240'000, 240'000, 172'000, 221'402};
    REQUIRE(lot.points_out.size() == attendus.size());
    for (std::size_t i = 0; i < attendus.size(); ++i) {
        CAPTURE(i);
        CHECK(lot.points_out[i].value() == attendus[i]);
        CHECK(lot.extinction[i] == (i == 8 ? std::optional<Date>{ymd(2028, 8, 1)} : std::nullopt));
    }
    CHECK(lot.majoration_out[0] == CentiPoints{40'000});
    CHECK(lot.majoration_out[2] == CentiPoints{10'833});
    CHECK(lot.majoration_out[10] == CentiPoints{40'000});
}

TEMPLATE_TEST_CASE("réversion Agirc-Arrco : droit non ouvert et entrées invalides", "[fast][legislation][reversion]",
                   CatalaBackend, NativeBackend) {
    const TestType backend{baremes()};
    Lot lot;
    lot.add({.naissance = ymd(1972, 3, 15)});       // 54 ans
    lot.add({.remariage = ymd(2026, 11, 30)});      // remariage la veille de l'effet
    lot.add({});                                    // correct : les erreurs voisines ne l'atteignent pas
    lot.add({.mariages = {}});                      // aucun ayant droit
    lot.add({.mariages = {{ymd(1980, 5, 1), ymd(1995, 5, 1), AyantDroit::Autre}}});  // pas le bénéficiaire
    const BatchResult r = lot.run(backend);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error() == std::vector<LegislationFailure>{{PersonId{100}, LegislationError::DroitNonOuvert},
                                                       {PersonId{101}, LegislationError::DroitNonOuvert},
                                                       {PersonId{103}, LegislationError::InvalidInput},
                                                       {PersonId{104}, LegislationError::AssertionFailed}});
    CHECK(lot.points_out[2] == CentiPoints{240'000});

    lot.duree.pop_back();
    const BatchResult taille = lot.run(backend);
    REQUIRE_FALSE(taille.has_value());
    CHECK(taille.error() == std::vector<LegislationFailure>{{PersonId::invalid(), LegislationError::SizeMismatch}});
}

TEST_CASE("réversion Agirc-Arrco simulée : ouverture et montant", "[fast][legislation][reversion]") {
    Population pop{2020y};
    // 64 ans au décès : effet le mois suivant. 47 ans : à 55 ans, le 20/7/2017. 45 ans : pas encore.
    const PersonId mari = assure(pop, ymd(2019, 5, 10));
    const PersonId veuve = personne(pop, {.naissance = ymd(1955, 3, 20)});
    veuvage(pop, veuve, mari, ymd(1975, 6, 1));
    const PersonId mari2 = assure(pop, ymd(2010, 5, 5));
    const PersonId a_55_ans = personne(pop, {.naissance = ymd(1962, 7, 20)});
    veuvage(pop, a_55_ans, mari2, ymd(1985, 6, 1));
    const PersonId mari3 = assure(pop, ymd(2014, 5, 5));
    const PersonId jeune = personne(pop, {.naissance = ymd(1970, 7, 20)});
    veuvage(pop, jeune, mari3, ymd(1995, 6, 1));
    // Un compagnon non marié n'ouvre aucun droit.
    const PersonId mari4 = assure(pop, ymd(2014, 5, 5));
    const PersonId compagne = personne(pop, {.naissance = ymd(1950, 7, 20)});
    add_union(pop, compagne, mari4, ymd(1980, 1, 1), ymd(2014, 5, 5), UnionEndReason::Widowhood, std::nullopt);
    pop = rejouer(std::move(pop));

    const auto r = ligne(pop, veuve, mari);
    const auto propre = ligne(pop, mari, mari);
    REQUIRE(r.has_value());
    REQUIRE(propre.has_value());
    REQUIRE(points(pop, *propre) > CentiPoints{0});
    CHECK(pop.get<pensions::Kind>()[*r] == PensionKind::Reversion);
    CHECK(pop.get<pensions::Start>()[*r] == ymd(2019, 6, 1));
    CHECK(points(pop, *r) == reverses(points(pop, *propre)));
    CHECK(pop.get<pensions::Coefficient>()[*r] == Taux{100'000});
    CHECK_FALSE(pop.get<pensions::End>()[*r].has_value());
    CHECK(pop.get<pensions::MonthlyAmount>()[*r] > Cents{0});
    CHECK(pop.get<pensions::BaseAmount>()[*r] == pop.get<pensions::MonthlyAmount>()[*r]);

    const auto r2 = ligne(pop, a_55_ans, mari2);
    REQUIRE(r2.has_value());
    CHECK(pop.get<pensions::Start>()[*r2] == ymd(2017, 8, 1));
    CHECK_FALSE(ligne(pop, jeune, mari3).has_value());
    CHECK_FALSE(ligne(pop, compagne, mari4).has_value());
}

TEST_CASE("réversion Agirc-Arrco simulée : parts fixées à la première liquidation", "[fast][legislation][reversion]") {
    Population pop{2020y};
    // 1. Ex-épouse du 1/1/1972 au 1/1/1987 (180 mois), veuve du 1/1/1990 au 15/12/2015
    //    (311 mois). La veuve meurt en 2018 : aucun report, contrairement au régime général.
    const PersonId d1 = assure(pop, ymd(2015, 12, 15));
    const PersonId ex1 = personne(pop, {.naissance = ymd(1951, 12, 20)});
    const PersonId veuve1 = personne(pop, {.naissance = ymd(1955, 1, 20), .deces = ymd(2018, 4, 12)});
    divorce(pop, ex1, d1, ymd(1972, 1, 1), ymd(1987, 1, 1));
    veuvage(pop, veuve1, d1, ymd(1990, 1, 1));
    // 2. Ex-épouse seule : 180 mois sur les 516 de 172 trimestres.
    const PersonId d2 = assure(pop, ymd(2015, 12, 15));
    const PersonId ex2 = personne(pop, {.naissance = ymd(1951, 12, 20)});
    divorce(pop, ex2, d2, ymd(1972, 1, 1), ymd(1987, 1, 1));
    // 3. La veuve a 50 ans au décès : elle compte déjà dans le partage de l'ex-épouse, puis
    //    reçoit sa part à 55 ans, le 1/2/2020 au plus tôt : pas encore à T0.
    const PersonId d3 = assure(pop, ymd(2015, 12, 15));
    const PersonId ex3 = personne(pop, {.naissance = ymd(1951, 12, 20)});
    const PersonId veuve3 = personne(pop, {.naissance = ymd(1965, 1, 20)});
    divorce(pop, ex3, d3, ymd(1972, 1, 1), ymd(1987, 1, 1));
    veuvage(pop, veuve3, d3, ymd(1990, 1, 1));
    // 4. L'autre ex-épouse, remariée avant le décès, ne compte pas : comme le cas 2.
    const PersonId d4 = assure(pop, ymd(2015, 12, 15));
    const PersonId ex4 = personne(pop, {.naissance = ymd(1951, 12, 20)});
    const PersonId remariee4 = personne(pop, {.naissance = ymd(1955, 1, 20)});
    const PersonId tiers = personne(pop, {.naissance = ymd(1950, 1, 20), .sexe = Sex::Male});
    divorce(pop, ex4, d4, ymd(1972, 1, 1), ymd(1987, 1, 1));
    divorce(pop, remariee4, d4, ymd(1990, 1, 1), ymd(2000, 1, 1));
    union_en_cours(pop, remariee4, tiers, ymd(2002, 1, 1), ymd(2002, 6, 1));
    pop = rejouer(std::move(pop));

    const CentiPoints p = points(pop, *ligne(pop, d1, d1));
    REQUIRE(points(pop, *ligne(pop, d2, d2)) == p);
    CHECK(points(pop, ligne(pop, ex1, d1).value()) == reverses(p, 180, 491));
    CHECK(points(pop, ligne(pop, veuve1, d1).value()) == reverses(p, 311, 491));
    CHECK(points(pop, ligne(pop, ex2, d2).value()) == reverses(p, 180, 516));
    CHECK(points(pop, ligne(pop, ex3, d3).value()) == reverses(p, 180, 491));
    CHECK_FALSE(ligne(pop, veuve3, d3).has_value());
    CHECK(points(pop, ligne(pop, ex4, d4).value()) == reverses(p, 180, 516));
    CHECK_FALSE(ligne(pop, remariee4, d4).has_value());

    // En 2020, la veuve du cas 3 a 55 ans : elle reçoit la part fixée en 2016.
    const EngineParams params = quiet_params();
    REQUIRE(simulate(pop, make_annual_scheduler(params, reference_legislation()),
                     SimulationOptions{.seed = rng::Seed{1}, .last_year = 2020y})
                .has_value());
    REQUIRE(audit_legislation(pop, reference_legislation()).empty());
    const auto r3 = ligne(pop, veuve3, d3);
    REQUIRE(r3.has_value());
    CHECK(pop.get<pensions::Start>()[*r3] == ymd(2020, 2, 1));
    CHECK(points(pop, *r3) == reverses(p, 311, 491));
}

TEST_CASE("réversion Agirc-Arrco simulée : remariage", "[fast][legislation][reversion]") {
    Population pop{2020y};
    const auto veuve_de = [&](Date deces) {
        const PersonId mari = assure(pop, deces);
        const PersonId p = personne(pop, {.naissance = ymd(1952, 3, 20)});
        veuvage(pop, p, mari, ymd(1975, 6, 1));
        return std::pair{p, mari};
    };
    const auto nouveau = [&] { return personne(pop, {.naissance = ymd(1950, 1, 20), .sexe = Sex::Male}); };
    // Après l'ouverture (1/6/2012) : remariage le 14/7/2017, fin le 1/8/2017.
    const auto [apres, d1] = veuve_de(ymd(2012, 5, 10));
    union_en_cours(pop, apres, nouveau(), ymd(2016, 1, 1), ymd(2017, 7, 14));
    // Puis divorce : le droit n'est pas rétabli.
    const auto [divorcee, d2] = veuve_de(ymd(2012, 5, 10));
    divorce(pop, divorcee, nouveau(), ymd(2014, 3, 1), ymd(2016, 3, 1));
    // Simple vie en couple : sans effet.
    const auto [en_couple, d3] = veuve_de(ymd(2012, 5, 10));
    union_en_cours(pop, en_couple, nouveau(), ymd(2014, 3, 1), std::nullopt);
    // Remariage l'année de l'ouverture : la ligne est créée, déjà éteinte.
    const auto [meme_annee, d4] = veuve_de(ymd(2012, 5, 10));
    union_en_cours(pop, meme_annee, nouveau(), ymd(2012, 9, 5), ymd(2012, 9, 5));
    // Remariée avant 55 ans : aucun droit, alors qu'elle garde celui du régime général.
    const PersonId d5 = assure(pop, ymd(2010, 5, 10));
    const PersonId avant = personne(pop, {.naissance = ymd(1960, 3, 20)});
    veuvage(pop, avant, d5, ymd(1982, 6, 1));
    union_en_cours(pop, avant, nouveau(), ymd(2013, 9, 5), ymd(2013, 9, 5));
    // Mort avant la date de fin : la pension s'arrête au décès, sans extinction.
    const PersonId d6 = assure(pop, ymd(2012, 5, 10));
    const PersonId morte = personne(pop, {.naissance = ymd(1952, 3, 20), .deces = ymd(2017, 7, 20)});
    veuvage(pop, morte, d6, ymd(1975, 6, 1));
    add_union(pop, morte, nouveau(), ymd(2017, 7, 14), ymd(2017, 7, 20), UnionEndReason::Widowhood, ymd(2017, 7, 14));
    pop = rejouer(std::move(pop));

    const auto eteinte = [&](PersonId p, PersonId d, Date fin) {
        const auto r = ligne(pop, p, d);
        REQUIRE(r.has_value());
        CHECK(pop.get<pensions::Start>()[*r] == ymd(2012, 6, 1));
        CHECK(pop.get<pensions::End>()[*r] == fin);
        CHECK(pop.get<pensions::MonthlyAmount>()[*r] == Cents{0});
        CHECK(pop.get<pensions::BaseAmount>()[*r] == Cents{0});
        CHECK(pop.get<pensions::BaseAmountTauxPlein>()[*r] == Cents{0});
        CHECK(pop.get<pensions::AmountAtStart>()[*r] > Cents{0});
        CHECK(points(pop, *r) > CentiPoints{0});
    };
    eteinte(apres, d1, ymd(2017, 8, 1));
    eteinte(divorcee, d2, ymd(2014, 4, 1));
    eteinte(meme_annee, d4, ymd(2012, 10, 1));
    CHECK_FALSE(ligne(pop, avant, d5).has_value());
    for (const auto& [p, d] : {std::pair{en_couple, d3}, std::pair{morte, d6}}) {
        const auto r = ligne(pop, p, d);
        REQUIRE(r.has_value());
        CHECK_FALSE(pop.get<pensions::End>()[*r].has_value());
        CHECK(pop.get<pensions::MonthlyAmount>()[*r] > Cents{0});
    }
    // Réversions du régime général : le remariage n'éteint aucun droit.
    std::size_t droits = 0;
    for (const PersonId p : pop.get<droits_reversion::Person>()) {
        droits += p == avant || p == apres ? 1U : 0U;
    }
    CHECK(droits == 2);

    // Une réversion éteinte le reste : la valeur du point n'y touche plus.
    const EngineParams params = quiet_params();
    REQUIRE(simulate(pop, make_annual_scheduler(params, reference_legislation()),
                     SimulationOptions{.seed = rng::Seed{1}, .last_year = 2021y})
                .has_value());
    REQUIRE(audit_legislation(pop, reference_legislation()).empty());
    eteinte(apres, d1, ymd(2017, 8, 1));
}

TEST_CASE("réversion Agirc-Arrco simulée : ouvertures et extinctions la même année", "[fast][legislation][reversion]") {
    // Des pensions s'éteignent en 2017, l'année où d'autres s'ouvrent. Avec 34 couples, la
    // table a 119 lignes avant ces ouvertures et 136 après : elle dépasse 128 lignes et
    // change de place en mémoire entre deux extinctions.
    Population pop{2020y};
    struct Couple {
        PersonId veuve, mari;
        bool remariee;
    };
    std::vector<Couple> couples;
    for (int i = 0; i < 34; ++i) {
        const bool remariee = i % 2 == 1;
        const PersonId mari = assure(pop, remariee ? ymd(2012, 5, 10) : ymd(2017, 5, 10));
        const PersonId veuve = personne(pop, {.naissance = ymd(1952, 3, 20)});
        veuvage(pop, veuve, mari, ymd(1975, 6, 1));
        if (remariee) {
            const PersonId nouveau = personne(pop, {.naissance = ymd(1950, 1, 20), .sexe = Sex::Male});
            union_en_cours(pop, veuve, nouveau, ymd(2017, 7, 14), ymd(2017, 7, 14));
        }
        couples.push_back({veuve, mari, remariee});
    }
    pop = rejouer(std::move(pop));  // audit compris
    for (const Couple& c : couples) {
        const auto r = ligne(pop, c.veuve, c.mari);
        REQUIRE(r.has_value());
        CHECK(pop.get<pensions::Start>()[*r] == (c.remariee ? ymd(2012, 6, 1) : ymd(2017, 6, 1)));
        CHECK(pop.get<pensions::End>()[*r] == (c.remariee ? std::optional<Date>{ymd(2017, 8, 1)} : std::nullopt));
    }
}

TEST_CASE("réversion Agirc-Arrco simulée : remariage avec le défunt", "[fast][legislation][reversion]") {
    // Mariés du 1/1/1972 au 1/1/1982 (120 mois), puis du 1/1/1990 au décès, le 15/12/2015
    // (311 mois). Une autre ex-épouse a été mariée du 1/1/1984 au 1/1/1989 (60 mois).
    Population pop{2020y};
    const auto cas = [&](bool autre_mariage) {
        const PersonId d = assure(pop, ymd(2015, 12, 15));
        const PersonId p = personne(pop, {.naissance = ymd(1951, 12, 20)});
        const PersonId ex = personne(pop, {.naissance = ymd(1951, 12, 20)});
        divorce(pop, p, d, ymd(1972, 1, 1), ymd(1982, 1, 1));
        divorce(pop, ex, d, ymd(1984, 1, 1), ymd(1989, 1, 1));
        if (autre_mariage) {
            const PersonId tiers = personne(pop, {.naissance = ymd(1950, 1, 20), .sexe = Sex::Male});
            divorce(pop, p, tiers, ymd(1983, 1, 1), ymd(1988, 1, 1));
        }
        veuvage(pop, p, d, ymd(1990, 1, 1));
        return std::pair{p, d};
    };
    const auto [sans, d1] = cas(false);  // les deux mariages s'ajoutent
    const auto [avec, d2] = cas(true);   // le premier est perdu
    pop = rejouer(std::move(pop));
    const CentiPoints p = points(pop, *ligne(pop, d1, d1));
    CHECK(points(pop, ligne(pop, sans, d1).value()) == reverses(p, 431, 491));
    CHECK(points(pop, ligne(pop, avec, d2).value()) == reverses(p, 311, 371));
    std::size_t lignes = 0;
    for (const PersonId x : pop.get<pensions::Person>()) {
        lignes += x == sans ? 1U : 0U;
    }
    CHECK(lignes == 2);  // une réversion par régime, malgré deux mariages
}

TEST_CASE("réversion Agirc-Arrco simulée : droits du défunt", "[fast][legislation][reversion]") {
    Population pop{2020y};
    // 1. Mort en emploi à 51 ans : points acquis jusqu'au décès, sans minoration. Trois
    //    enfants : majoration entièrement réversible, au taux de chaque période de points Arrco.
    const PersonId actif = personne(pop, {.naissance = ymd(1965, 2, 3),
                                          .deces = ymd(2016, 8, 20),
                                          .emploi_du = ymd(1985, 1, 1),
                                          .sexe = Sex::Male});
    const PersonId veuve = personne(pop, {.naissance = ymd(1958, 2, 10)});
    veuvage(pop, veuve, actif, ymd(1990, 6, 1));
    for (int annee : {1991, 1993, 1995}) {
        const PersonId enfant = add_person(pop, pop.get<persons::Household>()[veuve], ymd(annee, 4, 1));
        add_filiation(pop, actif, enfant);
        add_filiation(pop, veuve, enfant);
    }
    // 2. Parti à 62 ans avec une décote : la réversion ignore la minoration.
    const PersonId minore = personne(pop, {.naissance = ymd(1955, 2, 3),
                                           .deces = ymd(2018, 8, 20),
                                           .emploi_du = ymd(1980, 1, 1),
                                           .retraite = ymd(2017, 3, 1),
                                           .sexe = Sex::Male});
    const PersonId veuve2 = personne(pop, {.naissance = ymd(1956, 2, 10)});
    veuvage(pop, veuve2, minore, ymd(1990, 6, 1));
    // 3. Aucun point : aucune réversion.
    const PersonId sans_points =
        personne(pop, {.naissance = ymd(1950, 2, 3), .deces = ymd(2016, 8, 20), .sexe = Sex::Male});
    const PersonId veuve3 = personne(pop, {.naissance = ymd(1958, 2, 10)});
    veuvage(pop, veuve3, sans_points, ymd(1990, 6, 1));
    pop = rejouer(std::move(pop));

    CHECK_FALSE(ligne(pop, actif, actif).has_value());
    const auto r = ligne(pop, veuve, actif);
    REQUIRE(r.has_value());
    const CentiPoints acquis = points_acquis_par(pop, actif);
    CHECK(pop.get<pensions::Start>()[*r] == ymd(2016, 9, 1));
    CHECK(points(pop, *r) == reverses(acquis));
    const PointsAcquis x = points_par_periode(pop, actif);
    REQUIRE((x.agirc_avant_2012 + x.agirc_2012_2018 + x.depuis_2019) == CentiPoints{0});
    REQUIRE(x.arrco_1999_2011 > CentiPoints{0});
    const std::int64_t centiemes =
        10 * x.arrco_avant_1999.value() + 5 * x.arrco_1999_2011.value() + 10 * x.arrco_2012_2018.value();
    CHECK(pop.get<pensions::PointsMajoration>()[*r] == CentiPoints{(centiemes + 50) / 100});
    CHECK(pop.get<pensions::MonthlyAmount>()[*r] > pop.get<pensions::BaseAmount>()[*r]);

    const auto propre = ligne(pop, minore, minore);
    const auto r2 = ligne(pop, veuve2, minore);
    REQUIRE(propre.has_value());
    REQUIRE(r2.has_value());
    CHECK(pop.get<pensions::Coefficient>()[*propre] < Taux{100'000});
    CHECK(points(pop, *r2) == reverses(points(pop, *propre)));
    CHECK_FALSE(ligne(pop, veuve3, sans_points).has_value());
}

TEST_CASE("réversion Agirc-Arrco : la réversion du régime général n'en dépend pas", "[fast][legislation][reversion]") {
    // Réversions Agirc-Arrco multipliées par cent dans une copie : cinq ans plus tard, les
    // pensions du régime général et les droits à réversion sont identiques.
    Population pop{2020y};
    const PersonId mari = assure(pop, ymd(2019, 5, 10));
    const PersonId veuve = personne(
        pop, {.naissance = ymd(1954, 3, 20), .emploi_du = ymd(1990, 1, 1), .retraite = ymd(2018, 4, 1)});
    veuvage(pop, veuve, mari, ymd(1975, 6, 1));
    pop = rejouer(std::move(pop));
    Population gonflee = pop;
    const PensionId r = ligne(pop, veuve, mari).value();
    gonflee.get_mut<pensions::Points>()[r] = CentiPoints{points(pop, r).value() * 100};
    const EngineParams params = quiet_params();
    const AnnualScheduler scheduler = make_annual_scheduler(params, reference_legislation());
    const SimulationOptions options{.seed = rng::Seed{1}, .last_year = 2024y};
    REQUIRE(simulate(pop, scheduler, options).has_value());
    REQUIRE(simulate(gonflee, scheduler, options).has_value());
    CHECK(gonflee.get<pensions::MonthlyAmount>()[r] > pop.get<pensions::MonthlyAmount>()[r] * std::int64_t{50});
    REQUIRE(pop.size<Pensions>() == gonflee.size<Pensions>());
    std::size_t reversions = 0;
    for (const PensionId q : pop.table<Pensions>().row_ids()) {
        if (q != r) {
            CHECK(pop.get<pensions::MonthlyAmount>()[q] == gonflee.get<pensions::MonthlyAmount>()[q]);
            reversions += pop.get<pensions::Kind>()[q] == PensionKind::Reversion &&
                                  pop.get<pensions::MonthlyAmount>()[q] > Cents{0}
                              ? 1U
                              : 0U;
        }
    }
    CHECK(reversions == 1);
    for (const DroitsReversionId d : pop.table<DroitsReversion>().row_ids()) {
        CHECK(pop.get<droits_reversion::Etat>()[d] == gonflee.get<droits_reversion::Etat>()[d]);
        CHECK(pop.get<droits_reversion::ServiAnnee>()[d] == gonflee.get<droits_reversion::ServiAnnee>()[d]);
    }
}

TEST_CASE("réversion Agirc-Arrco : audit et invariants", "[fast][legislation][reversion]") {
    Population pop{2020y};
    const PersonId mari = assure(pop, ymd(2012, 5, 10));
    const PersonId veuve = personne(pop, {.naissance = ymd(1952, 3, 20)});
    veuvage(pop, veuve, mari, ymd(1975, 6, 1));
    const PersonId mari2 = assure(pop, ymd(2012, 5, 10));
    const PersonId remariee = personne(pop, {.naissance = ymd(1952, 3, 20)});
    const PersonId tiers = personne(pop, {.naissance = ymd(1950, 1, 20), .sexe = Sex::Male});
    veuvage(pop, remariee, mari2, ymd(1975, 6, 1));
    union_en_cours(pop, remariee, tiers, ymd(2016, 1, 1), ymd(2017, 7, 14));
    pop = rejouer(std::move(pop));
    const PensionId servie = ligne(pop, veuve, mari).value();
    const PensionId eteinte = ligne(pop, remariee, mari2).value();
    // L'audit recalcule l'ASPA sur les pensions stockées : une pension faussée y ajoute un
    // écart d'ASPA, vérifié une fois ci-dessous et mis à part ensuite.
    const auto audit = [&](AuditScope scope = AuditScope{}) {
        auto ecarts = audit_legislation(pop, reference_legislation(), scope);
        std::erase_if(ecarts, [](const AuditFinding& f) { return f.kind == AuditKind::AllocationMismatch; });
        return ecarts;
    };
    using Ecarts = std::vector<AuditFinding>;
    const Ecarts ecart{{AuditKind::ReversionAgircArrcoMismatch, veuve, 2012y}};
    const Ecarts ecart_eteinte{{AuditKind::ReversionAgircArrcoMismatch, remariee, 2012y}};

    SECTION("montant en cours") {
        pop.get_mut<pensions::MonthlyAmount>()[servie] += Cents{1};
        CHECK(audit() == ecart);
        CHECK(audit_legislation(pop, reference_legislation()) ==
              Ecarts{ecart.front(), {AuditKind::AllocationMismatch, veuve, 2020y}});
        CHECK(audit(AuditScope::only(2012y)) == ecart);
        CHECK(audit(AuditScope::only(2013y)).empty());
    }
    SECTION("montant sans majoration") {
        pop.get_mut<pensions::BaseAmount>()[servie] += Cents{1};
        CHECK(audit() == ecart);
    }
    SECTION("montant à la date d'effet") {
        pop.get_mut<pensions::AmountAtStart>()[servie] += Cents{1};
        CHECK(audit() == ecart);
    }
    SECTION("points") {
        pop.get_mut<pensions::Points>()[servie] += CentiPoints{1};
        CHECK(audit() == ecart);
    }
    SECTION("majoration") {
        pop.get_mut<pensions::PointsMajoration>()[servie] += CentiPoints{1};
        CHECK(audit() == ecart);
    }
    SECTION("date d'effet") {
        pop.get_mut<pensions::Start>()[servie] = ymd(2012, 7, 1);
        CHECK(audit() == ecart);
    }
    SECTION("date de fin oubliée, puis fausse") {
        pop.get_mut<pensions::End>()[eteinte] = std::nullopt;
        CHECK(audit() == ecart_eteinte);
        pop.get_mut<pensions::End>()[eteinte] = ymd(2017, 9, 1);
        CHECK(audit() == ecart_eteinte);
    }
    SECTION("pension servie après sa fin") {
        pop.get_mut<pensions::MonthlyAmount>()[eteinte] = Cents{100};
        CHECK(audit() == ecart_eteinte);
        CHECK(validate(pop) == std::vector<Violation>{{InvariantId::PensionEndInconsistent, eteinte}});
    }
    SECTION("ligne absente") {
        // Une réversion attribuée à une autre personne : une ligne en trop, une ligne absente.
        pop.get_mut<pensions::Person>()[servie] = tiers;
        CHECK(audit() == Ecarts{{AuditKind::ReversionAgircArrcoMismatch, veuve, 2012y},  // triés par personne
                                {AuditKind::ReversionAgircArrcoMismatch, tiers, 2012y}});
        CHECK(validate_droits(pop) ==
              std::vector<Violation>{{InvariantId::ReversionAgircArrcoWithoutMarriage, servie}});
    }
    SECTION("date de fin contraire aux autres dates") {
        const auto violations = std::vector<Violation>{{InvariantId::PensionEndInconsistent, eteinte}};
        pop.get_mut<pensions::End>()[eteinte] = pop.get<pensions::Start>()[eteinte];
        CHECK(validate(pop) == violations);
        pop.get_mut<pensions::End>()[eteinte] = ymd(2020, 1, 2);  // après la date d'observation
        CHECK(validate(pop) == violations);
        pop.get_mut<pensions::End>()[eteinte] = ymd(2020, 1, 1);
        CHECK(validate(pop).empty());
    }
}
