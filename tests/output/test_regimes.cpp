// Filtres de régime (J4, tâche 3). Une pension de la fonction publique n'est ni du régime
// général ni de l'Agirc-Arrco : ajoutée à la main à une population, elle ne doit entrer
// dans aucune de leurs mesures ; la somme des régimes égale le total. Un filtre écrit « pas le régime général, donc
// l'Agirc-Arrco » fait échouer ces tests.

#include "support/engine_support.hpp"
#include "support/population_gen.hpp"

#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/output/paired.hpp"
#include "microsim/output/tables.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <numeric>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace microsim::output;
using namespace std::chrono;

constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

constexpr std::array kPublics{Regime::Sre, Regime::Cnracl, Regime::Rafp};

/// Mari retraité en 2010, mort en mai 2021 ; veuve retraitée en 2021 qui reçoit les deux réversions
/// du privé.
struct Couple {
    Population pop{2022y};
    PersonId mari;
    PersonId veuve;

    Couple()
        : mari{add_person(pop, add_household(pop), ymd(1945, 3, 10), ymd(2021, 5, 15), Sex::Male)},
          veuve{add_person(pop, add_household(pop), ymd(1950, 3, 10))} {
        add_episode(pop, mari, ymd(2010, 1, 1), ymd(2021, 5, 15), EpisodeState::Retirement, Cents{0});
        add_episode(pop, veuve, ymd(2021, 3, 1), std::nullopt, EpisodeState::Retirement, Cents{0});
        add_pension(pop, mari, ymd(2010, 1, 1), Cents{100'000});
        add_pension_agirc_arrco(pop, mari, ymd(2010, 1, 1), CentiPoints{30'000}, Cents{40'000});
        add_pension(pop, veuve, ymd(2021, 3, 1), Cents{80'000});
        add_pension_agirc_arrco(pop, veuve, ymd(2021, 3, 1), CentiPoints{20'000}, Cents{25'000});
        add_reversion(pop, veuve, mari, ymd(2021, 6, 1), Cents{54'000});
        add_reversion_agirc_arrco(pop, veuve, mari, ymd(2021, 6, 1), CentiPoints{18'000}, Cents{24'000});
    }

    void ajouter_publiques() {
        std::int64_t montant = 1'000;  // montants tous différents
        for (const Regime r : kPublics) {
            add_pension_publique(pop, mari, r, mari, ymd(2010, 1, 1), Cents{++montant});
            add_pension_publique(pop, veuve, r, veuve, ymd(2021, 3, 1), Cents{++montant});
            add_pension_publique(pop, veuve, r, mari, ymd(2021, 6, 1), Cents{++montant});
        }
    }
};

/// Met à zéro tous les montants mensuels d'une pension.
void annuler_montants(Population& pop, PensionId r) {
    pop.get_mut<pensions::MonthlyAmount>()[r] = Cents{0};
    pop.get_mut<pensions::AmountAtStart>()[r] = Cents{0};
    pop.get_mut<pensions::BaseAmount>()[r] = Cents{0};
    pop.get_mut<pensions::BaseAmountTauxPlein>()[r] = Cents{0};
}

/// Somme d'une colonne d'entiers sur toutes les lignes.
std::int64_t somme(const TableData& t, const std::string& nom) {
    INFO(nom);
    const auto col = std::ranges::find(t.columns, nom, &ColumnData::name);
    REQUIRE(col != t.columns.end());
    const auto& v = std::get<Int64Data>(col->values).v;
    return std::accumulate(v.begin(), v.end(), std::int64_t{0});
}

}  // namespace

TEST_CASE("régimes : chacun a un nom et un code dans les sorties", "[fast][output]") {
    Couple c;
    c.ajouter_publiques();
    const TableData t = panel_table(c.pop, scenario::PanelTable::Pensions, RunKeys{.scenario = "essai"});
    const auto col = std::ranges::find(t.columns, std::string{"regime"}, &ColumnData::name);
    REQUIRE(col != t.columns.end());
    const auto& d = std::get<DictData>(col->values);
    CHECK(d.dictionary == std::vector<std::string>{"rg", "agirc_arrco", "sre", "cnracl", "rafp"});
    REQUIRE(d.codes.size() == c.pop.size<Pensions>());
    for (const PensionId r : c.pop.table<Pensions>().row_ids()) {
        const auto code = static_cast<std::size_t>(d.codes[r.value()]);
        CHECK(kRegimes.at(code) == c.pop.get<pensions::Regime>()[r]);
    }
}

TEST_CASE("régimes : une pension publique n'entre dans aucune mesure du privé", "[fast][output]") {
    const Couple prive;
    Couple mixte;
    mixte.ajouter_publiques();
    REQUIRE(mixte.pop.size<Pensions>() == prive.pop.size<Pensions>() + 9);

    YearlyTables attendu{RunKeys{.scenario = "essai"}, true};
    YearlyTables obtenu{RunKeys{.scenario = "essai"}, true};
    attendu.before_year(prive.pop);
    attendu.add_year(prive.pop, 2021y);
    obtenu.before_year(mixte.pop);
    obtenu.add_year(mixte.pop, 2021y);
    // Colonne par colonne, pour nommer celle qui diffère.
    const auto& a = attendu.aggregates().columns;
    const auto& b = obtenu.aggregates().columns;
    REQUIRE(a.size() == b.size());
    for (std::size_t k = 0; k < a.size(); ++k) {
        INFO(a[k].name);
        const bool publique = std::ranges::any_of(
            std::array{"sre_", "cnracl_", "rafp_", "total_", "polypensionnes", "pension_due_sum", "pension_servie_sum"},
            [&](const char* debut) { return a[k].name.starts_with(debut); });
        // Ni capital, ni retraite progressive ici.
        CHECK((a[k] == b[k]) == (!publique || a[k].name.contains("capita") || a[k].name.contains("progressive")));
    }
    const TableData& prives = attendu.aggregates();
    const TableData& tous = obtenu.aggregates();
    // Le mari est mort : seules les pensions de la veuve sont en service.
    CHECK(somme(tous, "departures") == 1);
    CHECK(somme(tous, "pensions_opened") == 1);
    CHECK(somme(tous, "pension_monthly_sum") == 80'000);
    CHECK(somme(tous, "reversion_monthly_sum") == 54'000);
    CHECK(somme(tous, "aa_pensions_in_service") == 1);
    CHECK(somme(tous, "aa_pension_monthly_sum") == 25'000);
    CHECK(somme(tous, "aa_reversions_opened") == 1);
    CHECK(somme(tous, "aa_reversion_monthly_sum") == 24'000);
    for (const std::string regime : {"sre", "cnracl"}) {
        const bool sre = regime == "sre";
        CHECK(somme(tous, regime + "_pensions_opened") == 1);
        CHECK(somme(tous, regime + "_pensions_in_service") == 1);
        CHECK(somme(tous, regime + "_pension_monthly_sum") == (sre ? 1'002 : 1'005));
        CHECK(somme(tous, regime + "_reversions_opened") == 1);
        CHECK(somme(tous, regime + "_reversions_in_service") == 1);
        CHECK(somme(tous, regime + "_reversion_monthly_sum") == (sre ? 1'003 : 1'006));
    }
    CHECK(somme(tous, "rafp_rentes_opened") == 1);
    CHECK(somme(tous, "rafp_capitaux_opened") == 0);
    CHECK(somme(tous, "rafp_rentes_in_service") == 1);
    CHECK(somme(tous, "rafp_rente_monthly_sum") == 1'008);
    CHECK(somme(tous, "rafp_capital_sum") == 0);
    CHECK(somme(tous, "rafp_reversion_rentes_opened") == 1);
    CHECK(somme(tous, "rafp_reversion_rentes_in_service") == 1);
    CHECK(somme(tous, "rafp_reversion_rente_monthly_sum") == 1'009);
    // Totaux : 80 000 + 25 000 + 1 002 + 1 005 + 1 008, et 54 000 + 24 000 + 1 003 + 1 006 + 1 009.
    CHECK(somme(prives, "total_pension_monthly_sum") == 105'000);
    CHECK(somme(tous, "total_pension_monthly_sum") == 108'015);
    CHECK(somme(prives, "total_reversion_monthly_sum") == 78'000);
    CHECK(somme(tous, "total_reversion_monthly_sum") == 81'018);
    CHECK(somme(tous, "retraites") == 1);
    CHECK(somme(prives, "polypensionnes") == 0);
    CHECK(somme(tous, "polypensionnes") == 1);
    // Table à la pension : tous les régimes, soit les quatre lignes privées de la veuve et six publiques.
    CHECK(attendu.pensions_annual().rows() == 4);
    CHECK(obtenu.pensions_annual().rows() == 10);

    const macro::IndicesMacro indices{test_hypotheses(), Year{2019}, Year{2023}};
    PensionCumul cumul_prive{indices};
    PensionCumul cumul_mixte{indices};
    cumul_prive.after_year(prive.pop, 2021y);
    cumul_mixte.after_year(mixte.pop, 2021y);
    for (const PersonId p : {mixte.mari, mixte.veuve}) {
        const Servi x = cumul_prive.de(p);
        const Servi y = cumul_mixte.de(p);
        CHECK(y.pension == x.pension);
        CHECK(y.reversion == x.reversion);
        CHECK(y.aa_pension == x.aa_pension);
        CHECK(y.aa_reversion == x.aa_reversion);
        CHECK(y.aspa == x.aspa);
        CHECK(y.total() > x.total());
    }
}

TEST_CASE("mesures : polypensionnés et réversion publique suspendue", "[fast][output]") {
    // Polypensionné : une pension propre du régime général et une d'un régime de base de la
    // fonction publique. Ni une complémentaire ni une réversion n'y suffisent.
    Population pop{2022y};
    const PersonId defunt = add_person(pop, add_household(pop), ymd(1945, 3, 10), ymd(2021, 5, 15), Sex::Male);
    std::vector<PersonId> p;
    for (int k = 0; k < 6; ++k) {
        p.push_back(add_person(pop, add_household(pop), ymd(1950, 3, 10)));
    }
    const Date d = ymd(2021, 6, 1);
    add_pension(pop, p[0], d, Cents{100});  // les deux
    add_pension_publique(pop, p[0], Regime::Cnracl, p[0], d, Cents{100});
    add_pension(pop, p[1], d, Cents{100});  // privé seulement
    add_pension_agirc_arrco(pop, p[1], d, CentiPoints{100}, Cents{100});
    add_pension(pop, p[2], d, Cents{100});  // moins de deux ans de services : la RAFP reste
    add_pension_publique(pop, p[2], Regime::Rafp, p[2], d, Cents{100});
    add_pension(pop, p[3], d, Cents{100});  // une réversion publique n'est pas un droit propre
    const PensionId reversion = add_pension_publique(pop, p[3], Regime::Sre, defunt, d, Cents{100});
    add_pension_publique(pop, p[4], Regime::Sre, p[4], d, Cents{100});  // fonctionnaire, sans le privé
    add_reversion(pop, p[5], defunt, d, Cents{100});  // aucune pension propre
    const auto mesurer = [&] {
        YearlyTables t{RunKeys{.scenario = "essai"}, false};
        t.before_year(pop);
        t.add_year(pop, 2021y);
        return t.aggregates();
    };
    TableData t = mesurer();
    CHECK(somme(t, "retraites") == 5);
    CHECK(somme(t, "polypensionnes") == 1);
    CHECK(somme(t, "total_pension_monthly_sum") == 800);
    CHECK(somme(t, "total_reversion_monthly_sum") == 200);
    CHECK(somme(t, "sre_reversions_in_service") == 1);

    // Suspendue par une vie en couple : ouverte dans l'année, mais plus en service.
    annuler_montants(pop, reversion);
    t = mesurer();
    CHECK(somme(t, "sre_reversions_opened") == 1);
    CHECK(somme(t, "sre_reversions_in_service") == 0);
    CHECK(somme(t, "sre_reversion_monthly_sum") == 0);
    CHECK(somme(t, "total_reversion_monthly_sum") == 100);
    CHECK(somme(t, "retraites") == 5);
}

TEST_CASE("mesures : un capital RAFP n'est ni une pension en service ni un montant mensuel", "[fast][output][rafp]") {
    Couple c;
    const PensionId veuve = add_pension_publique(c.pop, c.veuve, Regime::Rafp, c.veuve, ymd(2021, 3, 1), Cents{0});
    const PensionId mari = add_pension_publique(c.pop, c.mari, Regime::Rafp, c.mari, ymd(2021, 2, 1), Cents{0});
    c.pop.get_mut<pensions::Capital>()[veuve] = Cents{500'000};
    c.pop.get_mut<pensions::Capital>()[mari] = Cents{30'000};
    const PensionId reversion = add_pension_publique(c.pop, c.veuve, Regime::Rafp, c.mari, ymd(2021, 6, 1), Cents{0});
    c.pop.get_mut<pensions::Capital>()[reversion] = Cents{7'000};
    REQUIRE(validate(c.pop).empty());
    const auto mesure = [&](Year y, const char* nom) {
        YearlyTables t{RunKeys{.scenario = "essai"}, true};
        t.before_year(c.pop);
        t.add_year(c.pop, y);
        CHECK(t.pensions_annual().rows() == (y == 2020y ? 2 : 4));  // celles du privé seulement
        return somme(t.aggregates(), nom);
    };
    // Le capital d'un titulaire mort dans l'année a été versé.
    CHECK(mesure(2021y, "rafp_capitaux_opened") == 2);
    CHECK(mesure(2021y, "rafp_capital_sum") == 530'000);
    CHECK(mesure(2021y, "rafp_rentes_opened") == 0);
    CHECK(mesure(2021y, "rafp_rentes_in_service") == 0);
    CHECK(mesure(2021y, "rafp_rente_monthly_sum") == 0);
    // Celui de la réversion est compté à part, et de même.
    CHECK(mesure(2021y, "rafp_reversion_capitaux_opened") == 1);
    CHECK(mesure(2021y, "rafp_reversion_capital_sum") == 7'000);
    CHECK(mesure(2021y, "rafp_reversion_rentes_opened") == 0);
    CHECK(mesure(2021y, "rafp_reversion_rentes_in_service") == 0);
    // Aucun dans les totaux : ceux du privé.
    CHECK(mesure(2021y, "total_pension_monthly_sum") == 105'000);
    CHECK(mesure(2021y, "total_reversion_monthly_sum") == 78'000);
    CHECK(mesure(2021y, "retraites") == 1);
    // Une seule fois.
    CHECK(mesure(2022y, "rafp_capitaux_opened") == 0);
    CHECK(mesure(2022y, "rafp_capital_sum") == 0);
}

TEST_CASE("mesures : le départ et l'effet au régime général sont comptés chacun son année",
          "[fast][output][effet_rg]") {
    Population pop{2022y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1958, 3, 10));
    // Un emploi de retraité, puis le retour en retraite, ne comptent pas pour un second départ.
    add_episode(pop, p, ymd(2020, 5, 1), ymd(2020, 9, 15), EpisodeState::Retirement, Cents{0});
    add_episode(pop, p, ymd(2020, 9, 15), ymd(2021, 3, 10), EpisodeState::EmploymentPrivate, Cents{100}, Quotite{50});
    add_episode(pop, p, ymd(2021, 3, 10), std::nullopt, EpisodeState::Retirement, Cents{0});
    add_pension_publique(pop, p, Regime::Sre, p, ymd(2020, 5, 1), Cents{150'000});
    add_pension(pop, p, ymd(2021, 4, 1), Cents{80'000});
    const auto mesures = [&](Year y) {
        YearlyTables t{RunKeys{.scenario = "essai"}, false};
        t.before_year(pop);
        t.add_year(pop, y);
        return std::pair{somme(t.aggregates(), "departures"), somme(t.aggregates(), "pensions_opened")};
    };
    CHECK((mesures(2020y) == std::pair<std::int64_t, std::int64_t>{1, 0}));
    CHECK((mesures(2021y) == std::pair<std::int64_t, std::int64_t>{0, 1}));
}

TEST_CASE("régimes : invariants d'une pension publique", "[fast][output][population]") {
    Couple c;
    c.ajouter_publiques();
    REQUIRE(validate(c.pop).empty());

    // Points et coefficient : ceux d'un régime en annuités sont nuls, ceux du RAFP positifs.
    for (const PensionId r : c.pop.table<Pensions>().row_ids()) {
        const Regime regime = c.pop.get<pensions::Regime>()[r];
        if (std::ranges::find(kPublics, regime) == kPublics.end()) {
            continue;
        }
        const std::vector<Violation> ecart{{InvariantId::PensionPointsInconsistent, r}};
        const bool rafp = regime == Regime::Rafp;
        const bool propre = c.pop.get<pensions::Kind>()[r] == PensionKind::DroitPropre;
        Population points = c.pop;
        points.get_mut<pensions::Points>()[r] = CentiPoints{rafp ? 0 : 1};
        CHECK(validate(points) == ecart);
        Population coefficient = c.pop;
        coefficient.get_mut<pensions::Coefficient>()[r] = Taux{rafp ? (propre ? 99'999 : 0) : 1};
        CHECK(validate(coefficient) == ecart);
        const std::vector<Violation> ecart_capital{{InvariantId::PensionCapitalInconsistent, r}};
        Population capital = c.pop;  // en plus d'un montant mensuel, ou dans un autre régime
        capital.get_mut<pensions::Capital>()[r] = Cents{1};
        CHECK(validate(capital) == ecart_capital);
        annuler_montants(capital, r);
        CHECK(validate(capital) == (rafp ? std::vector<Violation>{} : ecart_capital));
        capital.get_mut<pensions::Capital>()[r] = Cents{-1};
        CHECK(validate(capital) == ecart_capital);
        capital.get_mut<pensions::Capital>()[r] = Cents{0};  // ni rente, ni capital
        CHECK(validate(capital) == (rafp ? ecart_capital : std::vector<Violation>{}));
        Population majoration = c.pop;
        majoration.get_mut<pensions::PointsMajoration>()[r] = CentiPoints{1};
        CHECK(validate(majoration) == ecart);
        // Minimum garanti : droit propre des deux régimes en annuités, dans la limite du montant.
        const std::vector<Violation> ecart_minimum{{InvariantId::PensionMinimumInconsistent, r}};
        Population minimum = c.pop;
        minimum.get_mut<pensions::MinimumAmount>()[r] = Cents{1};
        CHECK(validate(minimum) == (rafp || !propre ? ecart_minimum : std::vector<Violation>{}));
        minimum.get_mut<pensions::MinimumAmount>()[r] = minimum.get<pensions::MonthlyAmount>()[r] + Cents{1};
        CHECK(validate(minimum) == ecart_minimum);
    }

    // Réversion publique sans condition d'âge, contrairement à celle du privé.
    const PersonId jeune = add_person(c.pop, add_household(c.pop), ymd(2010, 1, 1));
    for (const Regime r : kPublics) {
        add_pension_publique(c.pop, jeune, r, c.mari, ymd(2021, 6, 1), Cents{100});
    }
    CHECK(validate(c.pop).empty());
    const PensionId rg = add_reversion(c.pop, jeune, c.mari, ymd(2021, 6, 1), Cents{100});
    CHECK(validate(c.pop) == std::vector<Violation>{{InvariantId::PensionBeforeMinAge, rg}});
}

TEST_CASE("régimes : du privé, une pension publique ne change que la réversion du régime général",
          "[fast][output][legislation]") {
    // Veuve retraitée le 1/12/2019 : sa réversion n'est définitive qu'au 1/3/2020, après un
    // réexamen de ses ressources. Les pensions publiques de 3 000 € y dépassent le plafond : la
    // réversion du régime général s'éteint. L'Agirc-Arrco n'a pas de condition de ressources.
    Population pop{2020y};
    const PersonId mari = add_person(pop, add_household(pop), ymd(1945, 6, 15), ymd(2019, 11, 10), Sex::Male);
    add_episode(pop, mari, ymd(1965, 7, 1), ymd(2008, 7, 1), EpisodeState::EmploymentPrivate, Cents{4'000'000});
    add_episode(pop, mari, ymd(2008, 7, 1), ymd(2019, 11, 10), EpisodeState::Retirement, Cents{0});
    const PersonId veuve = add_person(pop, add_household(pop), ymd(1957, 3, 20));
    add_episode(pop, veuve, ymd(1975, 7, 1), ymd(2019, 12, 1), EpisodeState::EmploymentPrivate, Cents{1'500'000});
    add_episode(pop, veuve, ymd(2019, 12, 1), std::nullopt, EpisodeState::Retirement, Cents{0});
    add_union(pop, veuve, mari, ymd(1980, 6, 1), ymd(2019, 11, 10), UnionEndReason::Widowhood, ymd(1980, 6, 1));
    auto rejouee = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, reference_legislation(), DepartureParams{},
                                  rng::Seed{0}, rng::Replication{0});
    REQUIRE(rejouee.has_value());

    REQUIRE(rejouee->size<DroitsReversion>() == 1);
    REQUIRE(rejouee->get<droits_reversion::Etat>()[DroitsReversionId{0}] == EtatDroitReversion::Revisable);

    Population prive = *rejouee;
    // Pensions posées à la main, sans les services qui y donneraient droit : les invariants, qui
    // les refuseraient (PensionPubliqueMismatch), ne sont pas vérifiés chaque année.
    Population mixte = *std::move(rejouee);
    const std::size_t privees = prive.size<Pensions>();
    for (const Regime r : kPublics) {
        add_pension_publique(mixte, mari, r, mari, ymd(2008, 7, 1), Cents{300'000});
        add_pension_publique(mixte, veuve, r, veuve, ymd(2019, 12, 1), Cents{300'000});
        add_pension_publique(mixte, veuve, r, mari, ymd(2019, 12, 1), Cents{300'000});
    }
    const EngineParams params = quiet_params();
    const AnnualScheduler scheduler = make_annual_scheduler(params, reference_legislation());
    const SimulationOptions options{.seed = rng::Seed{1}, .last_year = 2022y, .validate = ValidateEachYear::No};
    REQUIRE(simulate(prive, scheduler, options).has_value());
    REQUIRE(simulate(mixte, scheduler, options).has_value());
    REQUIRE(prive.size<Pensions>() == privees);
    REQUIRE(mixte.size<Pensions>() == privees + 9);
    std::size_t reversions = 0;
    std::size_t reversions_rg = 0;
    for (const PensionId r : prive.table<Pensions>().row_ids()) {
        if (prive.get<pensions::Kind>()[r] == PensionKind::Reversion && prive.get<pensions::Regime>()[r] == Regime::Rg) {
            ++reversions_rg;
            CHECK(prive.get<pensions::MonthlyAmount>()[r] > Cents{0});
            CHECK(mixte.get<pensions::MonthlyAmount>()[r] == Cents{0});
            CHECK(prive.get<pensions::AmountAtStart>()[r] == mixte.get<pensions::AmountAtStart>()[r]);
            continue;
        }
        CHECK(prive.get<pensions::MonthlyAmount>()[r] == mixte.get<pensions::MonthlyAmount>()[r]);
        CHECK(prive.get<pensions::BaseAmount>()[r] == mixte.get<pensions::BaseAmount>()[r]);
        CHECK(prive.get<pensions::End>()[r] == mixte.get<pensions::End>()[r]);
        reversions += prive.get<pensions::Kind>()[r] == PensionKind::Reversion ? 1U : 0U;
    }
    CHECK(reversions == 1);
    CHECK(reversions_rg == 1);
    const DroitsReversionId droit{0};
    CHECK(prive.get<droits_reversion::Etat>()[droit] == EtatDroitReversion::DefinitiveReduite);
    CHECK(mixte.get<droits_reversion::Etat>()[droit] == EtatDroitReversion::Eteinte);
    CHECK(prive.get<droits_reversion::DateEffet>()[droit] == mixte.get<droits_reversion::DateEffet>()[droit]);
    CHECK(prive.get<droits_reversion::ServiAnnee>()[droit] > Cents{0});
    CHECK(mixte.get<droits_reversion::ServiAnnee>()[droit] == Cents{0});
    // Les pensions de base de la veuve sont revalorisées, + 1,5 % en 2021 et en 2022 ; sa rente
    // RAFP est recalculée : 1 000 points × 0,05423 € / 12 = 4,52 € en 2023. Les
    // réversions publiques, sans ligne DroitsReversion, ne bougent pas.
    for (std::size_t k = privees; k < mixte.size<Pensions>(); ++k) {
        const PensionId r{static_cast<PensionId::rep>(k)};
        const bool servie = mixte.get<pensions::Kind>()[r] == PensionKind::DroitPropre &&
                            mixte.get<pensions::Person>()[r] == veuve;
        const bool rafp = mixte.get<pensions::Regime>()[r] == Regime::Rafp;
        INFO("pension " << r.value());
        CHECK(mixte.get<pensions::MonthlyAmount>()[r] == Cents{!servie ? 300'000 : rafp ? 452 : 309'068});
    }
}
