// Agrégats annuels du cumul, de la retraite progressive, des secondes pensions et des départs pour
// carrière longue (J4 bis, tâche 10) : un exemple compté à la main, puis une simulation dont
// chaque mesure est refaite personne par personne. Servi = dû − réductions − suspension.

#include "support/engine_support.hpp"
#include "support/essai_naif.hpp"
#include "support/population_gen.hpp"
#include "support/test_scale.hpp"

#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/output/tables.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <numeric>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace microsim::output;
using namespace std::chrono;

constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

/// Somme d'une mesure sur toutes les cellules d'une année.
std::int64_t somme(const TableData& t, const std::string& nom, Year y) {
    INFO(nom);
    const auto colonne = [&](const std::string& n) {
        const auto col = std::ranges::find(t.columns, n, &ColumnData::name);
        REQUIRE(col != t.columns.end());
        return col;
    };
    const auto& annees = std::get<Int32Data>(colonne("year")->values).v;
    const auto& v = std::get<Int64Data>(colonne(nom)->values).v;
    std::int64_t total = 0;
    for (std::size_t i = 0; i < v.size(); ++i) {
        total += annees[i] == static_cast<int>(y) ? v[i] : 0;
    }
    return total;
}

}  // namespace

TEST_CASE("agrégats : cumulant, retraite progressive et seconde pension, comptés à la main",
          "[fast][output][cumul][progressive][seconde_pension]") {
    Population pop{2030y};
    const auto personne = [&](int naissance, std::optional<Date> deces = std::nullopt) {
        return add_person(pop, add_household(pop), ymd(naissance, 3, 10), deces);
    };
    constexpr auto kEmploi = EpisodeState::EmploymentPrivate;
    constexpr auto kRetraite = EpisodeState::Retirement;
    // Carrière longue : partie le 1/4/2029, en emploi depuis juin. 1 000 et 400 € par mois.
    const PersonId a = personne(1967);
    add_episode(pop, a, ymd(2029, 4, 1), ymd(2029, 6, 1), kRetraite, Cents{0});
    add_episode(pop, a, ymd(2029, 6, 1), std::nullopt, kEmploi, Cents{2'000'000});
    pop.get_mut<persons::DepartAnticipe>()[a] = DepartAnticipe::CarriereLongue;
    add_pension(pop, a, ymd(2029, 4, 1), Cents{100'000});
    add_pension_agirc_arrco(pop, a, ymd(2029, 4, 1), CentiPoints{30'000}, Cents{40'000});
    add_reduction_cumul(pop, a, 2029y, Cents{1'000'000}, Cents{200'000}, Cents{50'000});
    // Fonctionnaire partie en 2020, morte le 15/5/2029 : cinq mensualités de 1 500 €, dont deux
    // suspendues. En emploi à son décès : une ligne de l'année, mais plus en service.
    const PersonId b = personne(1960, ymd(2029, 5, 15));
    add_episode(pop, b, ymd(2020, 1, 1), ymd(2029, 2, 1), kRetraite, Cents{0});
    add_episode(pop, b, ymd(2029, 2, 1), ymd(2029, 5, 15), kEmploi, Cents{2'000'000});
    add_pension_publique(pop, b, Regime::Sre, b, ymd(2020, 1, 1), Cents{150'000});
    const ReductionCumulId suspendue =
        add_reduction_cumul(pop, b, 2029y, Cents{600'000}, Cents{0}, Cents{0}, RegleCumul::Anciennes);
    pop.get_mut<reductions_cumul::SuspensionBase>()[suspendue] = Cents{300'000};
    // Retraite progressive depuis le 1/7/2029 : 300 + 100 € par mois, à côté de son emploi.
    const PersonId c = personne(1967);
    add_episode(pop, c, ymd(2000, 1, 1), std::nullopt, kEmploi, Cents{1'500'000}, Quotite{50});
    add_pension_progressive(pop, c, Regime::Rg, ymd(2029, 7, 1), Cents{30'000}, Cents{60'000});
    add_pension_progressive(pop, c, Regime::AgircArrco, ymd(2029, 7, 1), Cents{10'000}, Cents{20'000});
    // Retraitée depuis 2025 à 900 €, seconde pension de 50 et 20 € depuis le 1/10/2029.
    const PersonId d = personne(1961);
    add_episode(pop, d, ymd(2025, 1, 1), std::nullopt, kRetraite, Cents{0});
    add_pension(pop, d, ymd(2025, 1, 1), Cents{90'000});
    add_nouvelle_pension(pop, d, ymd(2029, 10, 1), Cents{5'000});
    add_nouvelle_pension(pop, d, ymd(2029, 10, 1), Cents{2'000}, CentiPoints{1'000});

    YearlyTables t{RunKeys{.scenario = "essai"}, false};
    t.before_year(pop);
    t.add_year(pop, 2029y);
    const auto mesure = [&](const std::string& nom) { return somme(t.aggregates(), nom, 2029y); };
    CHECK(mesure("departures") == 1);
    CHECK(mesure("departures_carriere_longue") == 1);
    CHECK(mesure("retraites") == 2);  // a et d
    CHECK(mesure("cumulants_in_service") == 1);
    CHECK(mesure("cumulants_annee") == 2);
    CHECK(mesure("cumulants_nouvelles_regles") == 1);
    CHECK(mesure("pensions_reduites") == 1);
    CHECK(mesure("pensions_suspendues") == 1);
    CHECK(mesure("reduction_base_sum") == 200'000);
    CHECK(mesure("reduction_complementaire_sum") == 50'000);
    CHECK(mesure("suspension_base_sum") == 300'000);
    CHECK(mesure("progressives_opened") == 1);  // une personne, deux régimes
    CHECK(mesure("progressives_in_service") == 1);
    CHECK(mesure("progressive_monthly_sum") == 30'000);
    CHECK(mesure("aa_progressive_monthly_sum") == 10'000);
    CHECK(mesure("sre_progressive_monthly_sum") == 0);
    CHECK(mesure("nouvelles_pensions_opened") == 1);
    CHECK(mesure("nouvelles_pensions_in_service") == 1);
    CHECK(mesure("nouvelle_pension_monthly_sum") == 5'000);
    CHECK(mesure("aa_nouvelle_pension_monthly_sum") == 2'000);
    CHECK(mesure("reversions_nouvelles_opened") == 0);
    CHECK(mesure("pensions_opened") == 1);  // a, sans la seconde pension de d
    CHECK(mesure("pensions_in_service") == 2);
    CHECK(mesure("aa_pensions_in_service") == 1);
    // Les sommes de droit propre les comprennent.
    CHECK(mesure("pension_monthly_sum") == 100'000 + 30'000 + 90'000 + 5'000);
    // a : 9 × 1 400 ; b : 5 × 1 500 ; c : 6 × 400 ; d : 12 × 900 + 3 × 70 = 33 510 €.
    CHECK(mesure("pension_due_sum") == 1'260'000 + 750'000 + 240'000 + 1'101'000);
    CHECK(mesure("pension_servie_sum") == 3'351'000 - 200'000 - 50'000 - 300'000);

    // Départ ordinaire de b.
    YearlyTables ancien{RunKeys{.scenario = "essai"}, false};
    ancien.before_year(pop);
    ancien.add_year(pop, 2020y);
    CHECK(somme(ancien.aggregates(), "departures", 2020y) == 1);
    CHECK(somme(ancien.aggregates(), "departures_carriere_longue", 2020y) == 0);

    // Fraction finie dans l'année : ses mensualités sont dues, elle n'est plus en service.
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Kind>()[r] == PensionKind::Progressive) {
            pop.get_mut<pensions::End>()[r] = ymd(2029, 9, 1);
        }
    }
    YearlyTables fin{RunKeys{.scenario = "essai"}, false};
    fin.before_year(pop);
    fin.add_year(pop, 2029y);
    CHECK(somme(fin.aggregates(), "progressives_opened", 2029y) == 1);
    CHECK(somme(fin.aggregates(), "progressives_in_service", 2029y) == 0);
    CHECK(somme(fin.aggregates(), "pension_due_sum", 2029y) == 3'351'000 - 4 * 40'000);
}

TEST_CASE("agrégats : une mort du 1er janvier est de l'année, sa mensualité est due", "[fast][output]") {
    Population pop{2030y};
    const auto personne = [&](const std::optional<Date>& deces) {
        const PersonId p = add_person(pop, add_household(pop), ymd(1950, 3, 15), deces);
        add_pension(pop, p, ymd(2015, 1, 1), Cents{100'000});
        return p;
    };
    personne(ymd(2029, 1, 1));    // une mensualité
    personne(ymd(2029, 12, 31));  // douze
    personne(ymd(2030, 1, 1));    // vivante toute l'année
    personne(ymd(2028, 12, 31));
    for (const auto& [annee, vivants, morts, fin, mensualites] :
         {std::tuple{2028y, 4, 1, 3, 48}, std::tuple{2029y, 3, 2, 1, 1 + 12 + 12}, std::tuple{2030y, 1, 1, 0, 1}}) {
        YearlyTables t{RunKeys{.scenario = "essai"}, false};
        t.before_year(pop);
        t.add_year(pop, annee);
        INFO("année " << static_cast<int>(annee));
        CHECK(somme(t.aggregates(), "alive_start", annee) == vivants);
        CHECK(somme(t.aggregates(), "deaths", annee) == morts);
        CHECK(somme(t.aggregates(), "alive_end", annee) == fin);
        CHECK(somme(t.aggregates(), "pension_due_sum", annee) == std::int64_t{100'000} * mensualites);
    }
}

TEST_CASE("agrégats simulés : servi = dû − réductions − suspension, effectifs refaits par personne",
          "[slow][output][cumul][progressive][omp]") {
    // Beaucoup de reprises d'emploi et de retraites progressives.
    EngineParams params;
    params.cumul_emploi.reprise_annual_rates.fill(0.5);
    params.cumul_emploi.arret_annual_rates.fill(0.3);
    params.departure.progressive.propension = {0.6, 0.6};
    Population pop = population_avec_agents(rng::Seed{20'261'226}, std::max(slow_test_size(400), 120U));
    const AnnualScheduler scheduler = make_annual_scheduler(params, reference_legislation());
    YearlyTables t{RunKeys{.scenario = "essai"}, false};
    std::int64_t cumulants = 0;
    std::int64_t progressives = 0;
    std::int64_t retenues = 0;
    std::int64_t longues = 0;
    for (Year y = pop.first_unsimulated_year(); y <= 2040y; y += years{1}) {
        const auto montants = pop.get<pensions::MonthlyAmount>();
        const std::vector<Cents> avant(montants.begin(), montants.end());
        t.before_year(pop);
        REQUIRE(simulate(pop, scheduler, SimulationOptions{.seed = rng::Seed{7}, .last_year = y}).has_value());
        t.add_year(pop, y);
        INFO("année " << static_cast<int>(y));

        const Date suivant = first_day_of(y + years{1});
        const auto death = pop.get<persons::DeathDate>();
        // Jour du décès compris, comme dans la législation (vivant_le).
        const auto vivant = [&](PersonId p) { return !death[p] || *death[p] >= suivant; };
        struct Situation {
            bool retraite = false;
            bool progressive = false;
            bool emploi = false;
            std::int64_t due = 0;
        };
        std::map<PersonId, Situation> de;
        for (const PensionId r : pop.table<Pensions>().row_ids()) {
            const PersonId p = pop.get<pensions::Person>()[r];
            const PensionKind kind = pop.get<pensions::Kind>()[r];
            if (is_reversion(kind) || pop.get<pensions::Capital>()[r] > Cents{0}) {
                continue;
            }
            Situation& s = de[p];
            s.retraite |= kind == PensionKind::DroitPropre && vivant(p);
            const std::optional<Date> fin = pop.get<pensions::End>()[r];
            s.progressive |= kind == PensionKind::Progressive && vivant(p) && !fin;
            const Cents mensualite = r.value() < avant.size() ? avant[r.value()] : pop.get<pensions::AmountAtStart>()[r];
            for (unsigned m = 1; m <= 12; ++m) {
                const Date premier = sys_days{y / month{m} / day{1}};
                const bool due = premier >= pop.get<pensions::Start>()[r] && (!fin || premier < *fin) &&
                                 (!death[p] || premier <= *death[p]);
                s.due += due ? mensualite.value() : 0;
            }
        }
        for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
            // Situation du 1er janvier suivant ; une mort de ce jour-là y clôt l'épisode.
            const std::optional<Date> fin = pop.get<episodes::End>()[e];
            const PersonId p = pop.get<episodes::Person>()[e];
            if (const auto s = de.find(p); s != de.end() && (!fin || (*fin == suivant && death[p] == suivant))) {
                s->second.emploi = is_employment(pop.get<episodes::State>()[e]);
            }
        }
        std::int64_t due = 0;
        std::int64_t en_cumul = 0;
        std::int64_t en_progressive = 0;
        for (const auto& [p, s] : de) {
            due += s.due;
            CHECK_FALSE((s.retraite && s.progressive));
            en_cumul += s.retraite && s.emploi && vivant(p) ? 1 : 0;
            en_progressive += s.progressive ? 1 : 0;
        }
        std::int64_t retenue = 0;
        for (const ReductionCumulId r : pop.table<ReductionsCumul>().row_ids()) {
            if (pop.get<reductions_cumul::Year>()[r] == y) {
                const std::int64_t x = (pop.get<reductions_cumul::ReductionBase>()[r] +
                                        pop.get<reductions_cumul::ReductionComplementaire>()[r] +
                                        pop.get<reductions_cumul::SuspensionBase>()[r])
                                           .value();
                CHECK(x <= de[pop.get<reductions_cumul::Person>()[r]].due);
                retenue += x;
            }
        }
        CHECK(somme(t.aggregates(), "pension_due_sum", y) == due);
        CHECK(somme(t.aggregates(), "pension_servie_sum", y) == due - retenue);
        CHECK(somme(t.aggregates(), "cumulants_in_service", y) == en_cumul);
        CHECK(somme(t.aggregates(), "progressives_in_service", y) == en_progressive);
        cumulants += en_cumul;
        progressives += en_progressive;
        retenues += retenue;
        longues += somme(t.aggregates(), "departures_carriere_longue", y);
    }
    CHECK(cumulants > 0);
    CHECK(progressives > 0);
    CHECK(retenues > 0);
    CHECK(longues > 0);
}
