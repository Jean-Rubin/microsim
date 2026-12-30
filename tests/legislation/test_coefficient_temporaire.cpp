// Coefficients de solidarité et majorants de l'Agirc-Arrco (J5, tâche 5) : règle, service, puis recherche
// de la date du taux plein et du revenu fiscal dans une population.
//
// Les cas types sont ceux de legislation/agirc_arrco/tests/test_aa_coefficients_temporaires.catala_fr.

#include "support/engine_support.hpp"
#include "support/faits_population.hpp"
#include "support/population_gen.hpp"
#include "support/test_scale.hpp"

#include "microsim/legislation/agirc_arrco.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/coefficient_temporaire.hpp"
#include "microsim/legislation/droits_arretes.hpp"
#include "microsim/legislation/native_backend.hpp"
#include "microsim/population/population.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using namespace microsim::testing;
using namespace std::chrono_literals;

constexpr Date le(int annee, unsigned mois, unsigned jour) {
    return std::chrono::sys_days{std::chrono::year{annee} / std::chrono::month{mois} / std::chrono::day{jour}};
}

const BaremesRg& baremes() {
    static const BaremesRg b = [] {
        auto r = charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
        REQUIRE(r.has_value());
        return *std::move(r);
    }();
    return b;
}

struct Demande {
    Date naissance;
    Date effet;
    std::chrono::years report{0};
    TauxPleinRempli rempli = TauxPleinRempli::Ensuite;
    Cents dernier{3'000'000};
    Cents avant_dernier{3'000'000};
    DemiParts demi_parts{0};
    Taux anticipation{100'000};
};

template <class B>
std::pair<Taux, Date> coefficient(const B& backend, const Demande& d) {
    const std::array person{PersonId{0}};
    std::array valeur{Taux{0}};
    std::array fin{Date{}};
    REQUIRE(backend
                .coefficient_temporaire(
                    CoefficientTemporaireIn{person, std::array{d.naissance}, std::array{d.effet},
                                            std::array{d.anticipation}, std::array{d.report}, std::array{d.rempli},
                                            std::array{d.dernier}, std::array{d.avant_dernier}, std::array{d.demi_parts}},
                    CoefficientTemporaireOut{valeur, fin})
                .has_value());
    return {valeur[0], fin[0]};
}

using Attendu = std::pair<Taux, Date>;

}  // namespace

TEMPLATE_TEST_CASE("Coefficient temporaire : cas types", "[fast][legislation][solidarite]", CatalaBackend,
                   NativeBackend) {
    const TestType b{baremes()};
    const Date ne = le(1957, 3, 20);
    // Solidarité : 36 mois, avril 2024 ou 67 ans.
    CHECK((coefficient(b, {ne, le(2019, 4, 1)}) == Attendu{Taux{90'000}, le(2022, 4, 1)}));
    CHECK((coefficient(b, {le(1959, 6, 15), le(2021, 7, 1)}) == Attendu{Taux{90'000}, le(2024, 4, 1)}));
    CHECK((coefficient(b, {le(1957, 1, 20), le(2022, 6, 1)}) == Attendu{Taux{90'000}, le(2024, 2, 1)}));
    CHECK((coefficient(b, {le(1957, 1, 1), le(2022, 6, 1)}) == Attendu{Taux{90'000}, le(2024, 1, 1)}));
    // Exonérations, avec les seuils de 2021 pour le dernier avis et de 2020 pour l'autre.
    const auto en_2021 = [&](int dernier, int avant_dernier, int demi_parts) {
        return coefficient(b, {.naissance = le(1959, 6, 15),
                               .effet = le(2021, 7, 1),
                               .dernier = Cents{100 * std::int64_t{dernier}},
                               .avant_dernier = Cents{100 * std::int64_t{avant_dernier}},
                               .demi_parts = DemiParts{demi_parts}})
            .first;
    };
    CHECK(en_2021(11'408, 99'999, 0) == Taux{100'000});
    CHECK(en_2021(11'409, 99'999, 0) == Taux{95'000});
    CHECK(en_2021(14'914, 99'999, 0) == Taux{90'000});
    CHECK(en_2021(17'500, 99'999, 2) == Taux{100'000});
    CHECK(en_2021(17'501, 99'999, 2) == Taux{95'000});
    CHECK(en_2021(30'000, 14'780, 0) == Taux{95'000});
    CHECK(en_2021(30'000, 14'781, 0) == Taux{90'000});
    CHECK(en_2021(30'000, 5'000, 0) == Taux{95'000});
    // Hors du champ.
    const auto aucun = [&](Demande d) { return coefficient(b, d) == Attendu{Taux{100'000}, d.effet}; };
    CHECK(aucun({le(1956, 12, 31), le(2019, 4, 1)}));
    CHECK(aucun({.naissance = ne, .effet = le(2019, 4, 1), .anticipation = Taux{96'000}}));
    CHECK(aucun({ne, le(2020, 4, 1), std::chrono::years{1}}));
    CHECK(aucun({le(1958, 9, 15), le(2019, 6, 1), std::chrono::years{0}, TauxPleinRempli::AvantJanvier2019}));
    CHECK(aucun({le(1957, 1, 1), le(2019, 1, 1)}));
    CHECK(aucun({le(1961, 8, 20), le(2023, 12, 1)}));
    CHECK((coefficient(b, {le(1961, 8, 20), le(2023, 11, 1)}) == Attendu{Taux{90'000}, le(2024, 4, 1)}));
    // Majorants.
    const auto avant = TauxPleinRempli::AvantDecembre2023;
    CHECK((coefficient(b, {ne, le(2021, 4, 1), std::chrono::years{2}, avant}) == Attendu{Taux{110'000}, le(2022, 4, 1)}));
    CHECK((coefficient(b, {ne, le(2022, 4, 1), std::chrono::years{3}, avant}) == Attendu{Taux{120'000}, le(2023, 4, 1)}));
    CHECK((coefficient(b, {ne, le(2023, 4, 1), std::chrono::years{4}, avant}) == Attendu{Taux{130'000}, le(2024, 4, 1)}));
    CHECK((coefficient(b, {le(1961, 8, 31), le(2026, 1, 1), std::chrono::years{2}}) ==
           Attendu{Taux{110'000}, le(2027, 1, 1)}));
    CHECK(aucun({le(1961, 9, 1), le(2026, 1, 1), std::chrono::years{2}}));
    CHECK((coefficient(b, {le(1961, 9, 1), le(2026, 1, 1), std::chrono::years{2}, avant}) ==
           Attendu{Taux{110'000}, le(2027, 1, 1)}));
}

TEST_CASE("Coefficient temporaire : seuil de CSG absent", "[fast][legislation][solidarite]") {
    // Effet de 2017 : le seuil de 2016 manque.
    const std::array person{PersonId{7}};
    std::array valeur{Taux{0}};
    std::array fin{Date{}};
    const auto r = CatalaBackend{baremes()}.coefficient_temporaire(
        CoefficientTemporaireIn{person, std::array{le(1957, 1, 1)}, std::array{le(2017, 4, 1)}, std::array{Taux{100'000}},
                                std::array{std::chrono::years{0}}, std::array{TauxPleinRempli::Ensuite},
                                std::array{Cents{0}}, std::array{Cents{0}}, std::array{DemiParts{0}}},
        CoefficientTemporaireOut{valeur, fin});
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error() == std::vector<LegislationFailure>{{PersonId{7}, LegislationError::MissingBareme}});
}

TEST_CASE("Coefficient temporaire : montant de chaque année", "[fast][legislation][solidarite]") {
    const ContexteRg& ctx = reference_legislation();
    const PensionAgircArrco pension{CentiPoints{400'000}, Taux{100'000}, CentiPoints{20'000},
                                    {.valeur = Taux{90'000}, .debut = le(2019, 4, 1), .fin = le(2022, 4, 1)}};
    CHECK((pension.temporaire.en(2019y) ==
           CoefficientDeLAnnee{Taux{90'000}, std::chrono::months{9}, std::chrono::months{9}}));
    CHECK((pension.temporaire.en(2021y) ==
           CoefficientDeLAnnee{Taux{90'000}, std::chrono::months{12}, std::chrono::months{12}}));
    CHECK((pension.temporaire.en(2022y) ==
           CoefficientDeLAnnee{Taux{90'000}, std::chrono::months{3}, std::chrono::months{12}}));
    CHECK(pension.temporaire.en(2023y).appliques == std::chrono::months{0});
    PensionAgircArrco sans = pension;
    sans.temporaire = {};
    // Un lot mêlé : la colonne facultative du service existe dès qu'une ligne la remplit.
    const std::array datees{PensionDatee{PersonId{0}, 2019y, sans}, PensionDatee{PersonId{1}, 2019y, pension},
                            PensionDatee{PersonId{2}, 2022y, pension}, PensionDatee{PersonId{3}, 2023y, pension},
                            PensionDatee{PersonId{4}, 2023y, sans}};
    std::vector<MontantsAgircArrco> m;
    REQUIRE(montants_agirc_arrco(ctx, datees, m).has_value());
    // Point des barèmes d'essai : 1,3340 € en 2019, 1,3541 € en 2022. 4 000 points, et 200 de majoration.
    CHECK((m[0] == MontantsAgircArrco{Cents{46'690}, Cents{44'467}, Cents{44'467}}));
    // 0,90 : 444,666… et 466,90 € donnent 400,20 et 420,21 €.
    CHECK((m[1] == MontantsAgircArrco{Cents{42'021}, Cents{40'020}, Cents{44'467}}));
    // Trois mois sur douze à 0,90 : 0,975 en moyenne. 451,366… et 473,935 € donnent 440,08 et 462,09 €.
    CHECK((m[2] == MontantsAgircArrco{Cents{46'209}, Cents{44'008}, Cents{45'137}}));
    CHECK((m[3] == m[4]));
}

TEST_CASE("Coefficient temporaire : montants natifs = Catala, entrées aléatoires", "[fast][legislation][solidarite]") {
    std::uint64_t etat = 572'019;
    const auto tirage = [&etat](std::int64_t borne) {
        etat = etat * 6'364'136'223'846'793'005ULL + 1'442'695'040'888'963'407ULL;
        return static_cast<std::int64_t>((etat >> 33U) % static_cast<std::uint64_t>(borne));
    };
    const std::size_t n = slow_test_size(20'000);
    constexpr std::array kValeurs{90'000, 95'000, 100'000, 110'000, 120'000, 130'000};
    std::vector<PersonId> person;
    std::vector<CentiPoints> points;
    std::vector<Taux> anticipation;
    std::vector<CentiPoints> majoration;
    std::vector<CoefficientDeLAnnee> temporaire;
    std::size_t moyennes = 0;
    for (std::size_t i = 0; i < n; ++i) {
        person.push_back(PersonId{static_cast<std::uint32_t>(i)});
        points.emplace_back(tirage(5'000'000));
        anticipation.emplace_back(static_cast<std::int32_t>(100'000 - 250 * tirage(89)));
        majoration.emplace_back(tirage(4) == 0 ? tirage(200'000) : 0);
        const std::int64_t servis = 1 + tirage(12);
        const std::int64_t appliques = tirage(servis + 1);
        const std::int32_t valeur = kValeurs[static_cast<std::size_t>(tirage(6))];
        temporaire.push_back({Taux{valeur}, std::chrono::months{appliques}, std::chrono::months{servis}});
        moyennes += valeur != 100'000 && appliques > 0 && appliques < servis ? 1 : 0;
    }
    CHECK(moyennes > n / 5);
    const auto executer = [&](const auto& backend, Year annee) {
        std::vector<Cents> total(n);
        std::vector<Cents> base(n);
        std::vector<Cents> pleine(n);
        const BatchResult r = backend.service_agirc_arrco(
            annee, ServiceAgircArrcoIn{person, points, anticipation, majoration, temporaire},
            ServiceAgircArrcoOut{total, base, pleine});
        return std::tuple{r, total, base, pleine};
    };
    const CatalaBackend catala{baremes()};
    const NativeBackend natif{baremes()};
    for (const int annee : {2019, 2022, 2024}) {
        INFO("année " << annee);
        CHECK((executer(natif, Year{annee}) == executer(catala, Year{annee})));
    }
    // Plus de mois avec le coefficient que de mois servis : la règle refuse la ligne, dans les deux.
    temporaire[3] = {Taux{90'000}, std::chrono::months{5}, std::chrono::months{4}};
    const auto x = executer(natif, 2022y);
    REQUIRE_FALSE(std::get<0>(x).has_value());
    CHECK(std::get<0>(x).error() == std::vector<LegislationFailure>{{PersonId{3}, LegislationError::AssertionFailed}});
    CHECK((x == executer(catala, 2022y)));
}

namespace {

constexpr auto kPrive = EpisodeState::EmploymentPrivate;

/// Salarié du privé de `debut` à `effet`, au salaire annuel `salaire`, puis retraité.
PersonId retraite(Population& pop, Date naissance, Date debut, Date effet, Cents salaire) {
    const PersonId p = add_person(pop, add_household(pop), naissance);
    add_episode(pop, p, debut, effet, kPrive, salaire);
    add_episode(pop, p, effet, std::nullopt, EpisodeState::Retirement, Cents{0});
    return p;
}

Population rejouee(Population pop) {
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, reference_legislation(), DepartureParams{},
                            rng::Seed{3}, rng::Replication{0});
    if (!r) {
        for (const ReplayFailure& f : r.error().failures) {
            UNSCOPED_INFO("refus : personne " << f.person.value() << ", année " << static_cast<int>(f.year) << ", appel "
                                              << static_cast<int>(f.call) << ", erreur " << static_cast<int>(f.error));
        }
    }
    REQUIRE(r.has_value());
    return std::move(*r);
}

std::optional<PensionId> complementaire(const Population& pop, PersonId p) {
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Person>()[r] == p && pop.get<pensions::Regime>()[r] == Regime::AgircArrco) {
            return r;
        }
    }
    return std::nullopt;
}

}  // namespace

TEST_CASE("Coefficient temporaire : report et foyer lus dans la population", "[fast][legislation][solidarite]") {
    Population pop{2025y};
    const Cents aise{4'000'000};
    // Taux plein à 62 ans, le 1er avril 2019 : 169 trimestres pour 166 (naissance de 1957), début d'activité
    // à 20 ans passés.
    const Date ne_1957 = le(1957, 3, 20);
    const Date debut_1977 = le(1977, 7, 1);
    const PersonId des_que_possible = retraite(pop, ne_1957, debut_1977, le(2019, 4, 1), aise);
    const PersonId onze_mois = retraite(pop, ne_1957, debut_1977, le(2020, 3, 1), aise);
    const PersonId un_an = retraite(pop, ne_1957, debut_1977, le(2020, 4, 1), aise);
    const PersonId deux_ans = retraite(pop, ne_1957, debut_1977, le(2021, 4, 1), aise);
    const PersonId trois_ans = retraite(pop, ne_1957, debut_1977, le(2022, 4, 1), aise);
    const PersonId quatre_ans = retraite(pop, ne_1957, debut_1977, le(2023, 4, 1), aise);
    const PersonId ne_en_1956 = retraite(pop, le(1956, 12, 20), debut_1977, le(2019, 4, 1), aise);
    // Salaires de 20 000 € et de 12 000 €, en euros de l'année de base : taux réduit de CSG, puis exonération.
    const PersonId modeste = retraite(pop, ne_1957, debut_1977, le(2019, 4, 1), Cents{2'000'000});
    const PersonId pauvre = retraite(pop, ne_1957, debut_1977, le(2019, 4, 1), Cents{1'200'000});
    // Le même, marié à un salarié mieux payé ; puis divorcé avant de partir.
    const PersonId marie = retraite(pop, ne_1957, debut_1977, le(2019, 4, 1), Cents{1'200'000});
    const PersonId conjoint = add_person(pop, pop.get<persons::Household>()[marie], le(1965, 5, 5));
    add_episode(pop, conjoint, le(1987, 1, 1), std::nullopt, kPrive, Cents{8'000'000});
    add_union(pop, marie, conjoint, le(1990, 6, 1), std::nullopt, UnionEndReason::Ongoing, le(1990, 6, 1));
    const PersonId divorce = retraite(pop, ne_1957, debut_1977, le(2019, 4, 1), Cents{1'200'000});
    const PersonId ancien = add_person(pop, add_household(pop), le(1965, 5, 5));
    add_episode(pop, ancien, le(1987, 1, 1), std::nullopt, kPrive, Cents{8'000'000});
    add_union(pop, divorce, ancien, le(1990, 6, 1), le(2010, 6, 1), UnionEndReason::Separation, le(1990, 6, 1));
    // Carrières longues, départ possible à 60 ans : avant 2019, puis après.
    const PersonId longue_2018 = retraite(pop, le(1958, 9, 15), le(1975, 1, 1), le(2019, 6, 1), aise);
    const PersonId longue_2019 = retraite(pop, le(1959, 2, 15), le(1976, 1, 1), le(2019, 6, 1), aise);
    // Une seule année à 12 000 € : celle du dernier avis (2017), de l'avant-dernier (2016), ou d'après (2018).
    const auto une_annee_basse = [&](int annee) {
        const PersonId p = add_person(pop, add_household(pop), ne_1957);
        add_episode(pop, p, debut_1977, le(annee, 1, 1), kPrive, aise);
        add_episode(pop, p, le(annee, 1, 1), le(annee + 1, 1, 1), kPrive, Cents{1'200'000});
        add_episode(pop, p, le(annee + 1, 1, 1), le(2019, 4, 1), kPrive, aise);
        add_episode(pop, p, le(2019, 4, 1), std::nullopt, EpisodeState::Retirement, Cents{0});
        return p;
    };
    const PersonId bas_en_2016 = une_annee_basse(2016);
    const PersonId bas_en_2017 = une_annee_basse(2017);
    const PersonId bas_en_2018 = une_annee_basse(2018);
    // Né après août 1961, parti après novembre 2023 : majorant seulement si le taux plein était déjà rempli
    // en décembre 2023, ici par une carrière longue ouverte à 60 ans, fin 2021.
    const PersonId recent = retraite(pop, le(1961, 10, 10), le(1978, 1, 1), le(2024, 1, 1), aise);
    // Décote : début tardif.
    const PersonId decote = retraite(pop, ne_1957, le(1990, 1, 1), le(2019, 4, 1), aise);
    pop = rejouee(std::move(pop));

    const auto vu = [&](PersonId p) {
        const std::optional<PensionId> r = complementaire(pop, p);
        REQUIRE(r.has_value());
        return std::pair{pop.get<pensions::CoefficientTemporaire>()[*r], pop.get<pensions::FinCoefficientTemporaire>()[*r]};
    };
    const auto neutre = [&](PersonId p) {
        return vu(p) == std::pair{Taux{100'000}, pop.get<pensions::Start>()[*complementaire(pop, p)]};
    };
    CHECK((vu(des_que_possible) == std::pair{Taux{90'000}, le(2022, 4, 1)}));
    CHECK((vu(onze_mois) == std::pair{Taux{90'000}, le(2023, 3, 1)}));
    CHECK(neutre(un_an));
    CHECK((vu(deux_ans) == std::pair{Taux{110'000}, le(2022, 4, 1)}));
    CHECK((vu(trois_ans) == std::pair{Taux{120'000}, le(2023, 4, 1)}));
    CHECK((vu(quatre_ans) == std::pair{Taux{130'000}, le(2024, 4, 1)}));
    CHECK(neutre(ne_en_1956));
    CHECK((vu(modeste) == std::pair{Taux{95'000}, le(2022, 4, 1)}));
    CHECK(neutre(pauvre));
    CHECK((vu(marie) == std::pair{Taux{90'000}, le(2022, 4, 1)}));
    CHECK(neutre(divorce));
    CHECK(neutre(longue_2018));
    CHECK((vu(longue_2019) == std::pair{Taux{90'000}, le(2022, 6, 1)}));
    CHECK((vu(bas_en_2016) == std::pair{Taux{95'000}, le(2022, 4, 1)}));
    CHECK(neutre(bas_en_2017));
    CHECK((vu(bas_en_2018) == std::pair{Taux{90'000}, le(2022, 4, 1)}));
    CHECK((vu(recent) == std::pair{Taux{110'000}, le(2025, 1, 1)}));
    CHECK(neutre(decote));

    const auto violations = validate(pop);
    INFO(describe(violations));
    CHECK(violations.empty());

    // Un coefficient, sa fin ou son oubli dans un montant ne passent pas l'audit.
    const PensionId r = *complementaire(pop, quatre_ans);
    const auto signale = [&](const auto& modifier) {
        Population faux = pop;
        modifier(faux);
        return !audit_legislation(faux, reference_legislation(), AuditScope{}).empty();
    };
    CHECK_FALSE(signale([](Population&) {}));
    CHECK(signale([&](Population& q) { q.get_mut<pensions::CoefficientTemporaire>()[r] = Taux{120'000}; }));
    CHECK(signale([&](Population& q) { q.get_mut<pensions::FinCoefficientTemporaire>()[r] = le(2024, 3, 1); }));
    CHECK(signale([&](Population& q) { q.get_mut<pensions::MonthlyAmount>()[r] += Cents{1}; }));
}

TEST_CASE("Coefficient temporaire : revenu fiscal estimé", "[fast][legislation][solidarite]") {
    Population pop{2025y};
    const PersonId p = retraite(pop, le(1957, 3, 20), le(1977, 7, 1), le(2019, 4, 1), Cents{3'000'000});
    const PersonId epoux = retraite(pop, le(1950, 3, 20), le(1972, 1, 1), le(2012, 4, 1), Cents{2'000'000});
    add_union(pop, p, epoux, le(1980, 6, 1), std::nullopt, UnionEndReason::Ongoing, le(1980, 6, 1));
    const PersonId chomeur = add_person(pop, add_household(pop), le(1957, 3, 20));
    add_episode(pop, chomeur, le(1977, 7, 1), le(2016, 1, 1), kPrive, Cents{3'000'000});
    add_episode(pop, chomeur, le(2016, 1, 1), le(2019, 4, 1), EpisodeState::UnemploymentCompensated, Cents{0});
    add_episode(pop, chomeur, le(2019, 4, 1), std::nullopt, EpisodeState::Retirement, Cents{0});
    pop = rejouee(std::move(pop));
    const FaitsPopulation f{pop};
    const ContexteRg& ctx = reference_legislation();
    const double indice = ctx.indices->salaire(2017y);
    const auto euros = [&](double base) { return base * indice * 0.73; };
    const auto proche = [](Cents a, double b) { return std::abs(static_cast<double>(a.value()) - b) <= 3.0; };
    // Deux parts : le salaire de 2017, et 60 % de celui de 2011, dernière année entière du conjoint, au
    // niveau des salaires de 2017.
    const RevenuFiscal couple = revenu_fiscal(ctx, f.faits, p, le(2019, 4, 1), 2017y);
    CHECK(couple.demi_parts_en_plus == DemiParts{2});
    CHECK(proche(couple.revenu, euros(3'000'000 + 0.6 * 2'000'000)));
    // Avant le mariage, une seule part et un seul revenu.
    const RevenuFiscal seul = revenu_fiscal(ctx, f.faits, p, le(1979, 4, 1), 2017y);
    CHECK(seul.demi_parts_en_plus == DemiParts{0});
    CHECK(proche(seul.revenu, euros(3'000'000)));
    // Chômage indemnisé toute l'année : 57 % du salaire perdu.
    CHECK(proche(revenu_fiscal(ctx, f.faits, chomeur, le(2019, 4, 1), 2017y).revenu, euros(0.57 * 3'000'000)));
}

TEST_CASE("Coefficient temporaire : droits arrêtés à une date, sans l'emploi d'après le départ",
          "[fast][legislation][solidarite]") {
    // Deux carrières égales, départ le 1/3/2020 ; la seconde reprend un emploi le 1/5. À n'importe quelle date de
    // 2020, une liquidation d'essai lit les mêmes droits.
    Population pop{2025y};
    const Date depart = le(2020, 3, 1);
    const PersonId sans = retraite(pop, le(1957, 3, 20), le(1977, 7, 1), depart, Cents{3'000'000});
    const PersonId avec = add_person(pop, add_household(pop), le(1957, 3, 20));
    add_episode(pop, avec, le(1977, 7, 1), depart, kPrive, Cents{3'000'000});
    add_episode(pop, avec, depart, le(2020, 5, 1), EpisodeState::Retirement, Cents{0});
    add_episode(pop, avec, le(2020, 5, 1), std::nullopt, kPrive, Cents{3'000'000});
    pop = rejouee(std::move(pop));
    const FaitsPopulation f{pop};
    for (const Date d : {le(2020, 2, 1), le(2020, 3, 1), le(2020, 11, 1)}) {
        const std::array demandes{PersonneDatee{sans, d}, PersonneDatee{avec, d}};
        const DroitsArretes droits{reference_legislation(), f.faits, 2020y, demandes};
        REQUIRE(droits.echecs().empty());
        const FaitsDroitsPropres& a = droits.faits();
        const auto rg = [&](PersonId p) {
            const DroitsRgId r = a.droits_de[p].back();
            return std::tuple{a.dr.annee[r], a.dr.salaire_porte_au_compte[r], a.dr.trimestres_cotises[r]};
        };
        const auto points = [&](PersonId p) {
            const DroitsAgircArrcoId r = a.points_de[p].back();
            return std::pair{a.aa.annee[r], a.aa.tranche_1[r]};
        };
        CHECK((rg(sans) == rg(avec)));
        CHECK((points(sans) == points(avec)));
        CHECK(points(avec).first == 2020y);
    }
}
