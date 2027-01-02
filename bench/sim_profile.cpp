// Simulation complète chronométrée (tâche 12, docs/mesures-catala-J1.md) : part
// du temps passée dans la législation, et décomptes pour l'extrapolation à
// ValeurOption (J5).
//
//   microsim_sim_profile [--scenario F] [--households N] [--last-year Y]
//                        [--threads T] [--repetitions R] [--json F]
//                        [--backend catala|native]
//
// Même chaîne que `microsim run` (pipeline::prepare, population synthétique,
// rejeu, calage si le scénario le demande, simulate), sans écriture des sorties, sans audit, avec trois backends
// chronométrés (TimedBackend) sur le même backend (Catala, ou natif avec
// --backend native) : rejeu, module
// LegislationRg et AllocationsAspa (étape e) et module TauxPlein (étape f). Le temps législatif est
// mesuré appel par appel (tranche de lot), en temps mural ; la part de
// l'adaptateur et de Catala dans ce temps vient du profilage (perf, callgrind)
// et des bancs microsim_bench.
//
// Décomptes, à la fin de chaque année t : personnes vivantes, non retraitées,
// par âge atteint au 31 décembre t (55 à 70 ans), et longueur de leur compte au
// régime général (lignes DroitsRg).

#include "bench_support.hpp"
#include "pipeline.hpp"

#include "microsim/calibration/calage.hpp"
#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/departure.hpp"
#include "microsim/engine/immigration.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/legislation/module_rg.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/synthetic.hpp"
#include "microsim/scenario/load.hpp"

#include <omp.h>

#include <array>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::bench;
using Clock = std::chrono::steady_clock;

struct Options {
    std::filesystem::path scenario = std::filesystem::path{MICROSIM_SCENARIOS_DIR} / "reference.toml";
    std::uint32_t households = 43'000;  // environ 10⁵ personnes vivantes à T0
    int last_year = 2070;
    int threads = 1;
    int repetitions = 1;
    std::filesystem::path json;
    bool native = false;  ///< backend natif (liquidation native, décision de la tâche 12)
};

Options parse(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto value = [&]() -> std::string {
            if (i + 1 >= argc) {
                die("valeur manquante après " + a);
            }
            return argv[++i];
        };
        if (a == "--scenario") {
            o.scenario = value();
        } else if (a == "--households") {
            o.households = static_cast<std::uint32_t>(std::stoul(value()));
        } else if (a == "--last-year") {
            o.last_year = std::stoi(value());
        } else if (a == "--threads") {
            o.threads = std::stoi(value());
        } else if (a == "--repetitions") {
            o.repetitions = std::stoi(value());
        } else if (a == "--json") {
            o.json = value();
        } else if (a == "--backend") {
            const std::string b = value();
            if (b != "catala" && b != "native") {
                die("backend inconnu : " + b);
            }
            o.native = b == "native";
        } else {
            die("option inconnue : " + a);
        }
    }
    return o;
}

double seconds(Clock::duration d) { return std::chrono::duration<double>(d).count(); }

constexpr int kAgeMin = 55;
constexpr int kAgeMax = 70;
constexpr std::size_t kAges = kAgeMax - kAgeMin + 1;
/// Classes de longueur du compte, comme microsim_bench (Liquidation_classe).
constexpr std::array<std::size_t, 4> kLongueurMin{0, 15, 30, 42};

struct YearCounts {
    int year = 0;
    std::size_t alive = 0;
    std::array<std::size_t, kAges> by_age{};
    std::array<std::size_t, kLongueurMin.size()> by_length{};
    double sum_length = 0;
};

YearCounts count_year(const Population& pop, Year t) {
    YearCounts c;
    c.year = static_cast<int>(t);
    const Date fin{t / std::chrono::December / 31};
    const auto& birth = pop.get<persons::BirthDate>();
    const auto& death = pop.get<persons::DeathDate>();
    std::vector<bool> retired(pop.size<Persons>(), false);
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Regime>()[r] == Regime::Rg && pop.get<pensions::Kind>()[r] == PensionKind::DroitPropre) {
            retired[pop.get<pensions::Person>()[r].value()] = true;
        }
    }
    std::vector<std::uint32_t> lignes(pop.size<Persons>(), 0);
    for (const PersonId p : pop.get<droits_rg::Person>()) {
        ++lignes[p.value()];
    }
    for (std::size_t i = 0; i < pop.size<Persons>(); ++i) {
        const PersonId p{static_cast<PersonId::rep>(i)};
        const auto& d = death[p];
        if (d && *d <= fin) {
            continue;
        }
        ++c.alive;
        if (retired[i]) {
            continue;
        }
        const int age = static_cast<int>(t) - static_cast<int>(std::chrono::year_month_day{birth[p]}.year());
        if (age < kAgeMin || age > kAgeMax) {
            continue;
        }
        ++c.by_age[static_cast<std::size_t>(age - kAgeMin)];
        std::size_t k = 0;
        while (k + 1 < kLongueurMin.size() && lignes[i] >= kLongueurMin[k + 1]) {
            ++k;
        }
        ++c.by_length[k];
        c.sum_length += lignes[i];
    }
    return c;
}

/// Familles d'appels législatifs, dans l'ordre du champ "families" de la sortie.
constexpr std::size_t kFamilles = 20;

struct Repetition {
    double generate = 0, replay = 0, calage = 0, simulate = 0, counting = 0;
    std::size_t persons_t0 = 0, persons_end = 0, droits_rows = 0, pensions_rows = 0;
    // Temps législatif par appelant et par famille : rejeu, étape e, étape f.
    std::array<std::array<double, kFamilles>, 3> leg_seconds{};
    std::array<std::array<std::int64_t, kFamilles>, 3> leg_batches{};
    std::array<std::array<std::int64_t, kFamilles>, 3> leg_rows{};
    std::vector<YearCounts> years;
};

void store(const BackendStats& s, std::size_t k, Repetition& r) {
    const std::array<const FamilyStats*, kFamilles> f{&s.acquisition, &s.liquidation,  &s.service,
                                              &s.enfants,     &s.reversion, &s.acquisition_aa,
                                              &s.liquidation_aa, &s.service_aa, &s.minimum, &s.reversion_aa, &s.aspa,
                                              &s.acquisition_fp, &s.coordination_fp, &s.liquidation_fp,
                                              &s.rafp, &s.reversion_fp, &s.debut_activite, &s.cumul,
                                              &s.nouvelle_pension, &s.fraction_progressive};
    for (std::size_t j = 0; j < kFamilles; ++j) {
        r.leg_seconds[k][j] = f[j]->seconds();
        r.leg_batches[k][j] = f[j]->batches.load();
        r.leg_rows[k][j] = f[j]->rows.load();
    }
}

/// `en_vigueur` : droit du rejeu, sans les réformes du scénario ; `backend` : celui de la simulation.
template <class Backend>
Repetition run_once(const scenario::Scenario& s, const app::pipeline::Prepared& p, const Options& o,
                    const BenchLegislation& leg, const Backend& en_vigueur, const Backend& backend) {
    Repetition r;
    const TimedBackend replay_backend{en_vigueur};
    const TimedBackend e_backend{backend};
    const TimedBackend f_backend{backend};
    const legislation::ContexteRg replay_ctx{legislation::LegislationBackendRef{replay_backend}, &leg.indices(),
                                              leg.context().parts_fp, &p.engine.salaire,
                                              s.legislation.avpf.actifs(), nullptr, {},
                                              s.legislation.non_recours_aspa.actifs()};
    const legislation::ContexteRg e_ctx{legislation::LegislationBackendRef{e_backend}, &leg.indices(),
                                              leg.context().parts_fp, &p.engine.salaire,
                                              s.legislation.avpf.actifs(), nullptr, {},
                                              s.legislation.non_recours_aspa.actifs()};
    const legislation::ContexteRg f_ctx{legislation::LegislationBackendRef{f_backend}, &leg.indices(),
                                              leg.context().parts_fp, &p.engine.salaire,
                                              s.legislation.avpf.actifs(), nullptr, {},
                                              s.legislation.non_recours_aspa.actifs()};

    auto t0 = Clock::now();
    SyntheticParams sp = s.synthetic;
    sp.households = o.households;
    sp.situation = p.situation;
    auto generated = generate_synthetic_population(rng::Seed{s.run.seed}, sp, p.engine, {}, rng::Replication{0});
    if (!generated) {
        die("population synthétique");
    }
    auto t1 = Clock::now();
    auto passe = rejouer_passe(std::move(*generated), replay_ctx, p.engine, rng::Seed{s.run.seed}, rng::Replication{0});
    if (!passe) {
        die("rejeu des droits");
    }
    const auto t2 = Clock::now();
    if (!p.marges.empty()) {
        auto calee = caler(std::move(*passe), p.marges, s.calage.params, rng::Seed{s.run.seed}, rng::Replication{0});
        if (!calee) {
            die(calee.error());
        }
        *passe = std::move(calee->population);
    }
    const auto t3 = Clock::now();
    auto ouverte = ouvrir_t0(std::move(*passe), replay_ctx, p.engine, rng::Seed{s.run.seed}, rng::Replication{0});
    if (!ouverte) {
        die("ouverture de T0");
    }
    r.generate = seconds(t1 - t0);
    r.replay = seconds(t2 - t1) + seconds(Clock::now() - t3);
    r.calage = seconds(t3 - t2);

    Population pop = std::move(*ouverte);
    r.persons_t0 = pop.size<Persons>();
    const AnnualScheduler scheduler{Transitions{p.engine}, MarcheMatrimonial{p.engine},
                                    PartnerMatching{p.engine},
                                    Births{p.engine, ValidationBounds{}}, HouseholdDynamics{p.engine},
                                    legislation::LegislationRg{e_ctx}, legislation::AllocationsAspa{e_ctx},
                                    NetImmigration{p.engine},
                                    make_departure(p.engine, f_ctx)};
    SimulationOptions opts = app::pipeline::simulation_options(s, p, rng::Replication{0});
    opts.audit = nullptr;
    Clock::duration t_simulate{};
    Clock::duration counting{};
    for (Year y = s.synthetic.t0; y <= Year{o.last_year}; y += std::chrono::years{1}) {
        opts.last_year = y;
        const auto a = Clock::now();
        if (auto sim = simulate(pop, scheduler, opts); !sim) {
            die("simulation : " + app::pipeline::describe_failure(sim.error()));
        }
        const auto b = Clock::now();
        r.years.push_back(count_year(pop, y));
        t_simulate += b - a;
        counting += Clock::now() - b;
    }
    r.simulate = seconds(t_simulate);
    r.counting = seconds(counting);
    r.persons_end = pop.size<Persons>();
    r.droits_rows = pop.size<DroitsRg>();
    r.pensions_rows = pop.size<Pensions>();
    store(replay_backend.stats(), 0, r);
    store(e_backend.stats(), 1, r);
    store(f_backend.stats(), 2, r);
    return r;
}

template <class A>
std::string json_array(const A& a) {
    std::ostringstream os;
    os << '[';
    for (std::size_t i = 0; i < a.size(); ++i) {
        os << (i ? ", " : "") << a[i];
    }
    os << ']';
    return os.str();
}

std::string to_json(const Options& o, const std::vector<Repetition>& reps) {
    std::ostringstream os;
    os.precision(9);
    os << "{\n  \"scenario\": \"" << o.scenario.filename().string() << "\",\n  \"backend\": \""
       << (o.native ? "native" : "catala") << "\",\n  \"households\": " << o.households
       << ",\n  \"last_year\": " << o.last_year << ",\n  \"threads\": " << o.threads
       << ",\n  \"callers\": [\"rejeu\", \"etape_e\", \"etape_f\"],\n  \"families\": [\"acquisition\", "
          "\"liquidation\", \"service\", \"enfants\", \"reversion\", \"acquisition_aa\", \"liquidation_aa\", \"service_aa\", \"minimum\", \"reversion_aa\", \"aspa\", \"acquisition_fp\", \"coordination_fp\", \"liquidation_fp\", \"rafp\", \"reversion_fp\", \"debut_activite\", \"cumul\", \"nouvelle_pension\", \"fraction_progressive\"],\n  \"repetitions\": [\n";
    for (std::size_t k = 0; k < reps.size(); ++k) {
        const Repetition& r = reps[k];
        os << "    {\"generate_s\": " << r.generate << ", \"replay_s\": " << r.replay << ", \"calage_s\": " << r.calage << ", \"simulate_s\": "
           << r.simulate << ", \"counting_s\": " << r.counting << ", \"persons_t0\": " << r.persons_t0
           << ", \"persons_end\": " << r.persons_end << ", \"droits_rows\": " << r.droits_rows
           << ", \"pensions_rows\": " << r.pensions_rows << ",\n     \"legislation_s\": [" << json_array(r.leg_seconds[0])
           << ", " << json_array(r.leg_seconds[1]) << ", " << json_array(r.leg_seconds[2])
           << "],\n     \"legislation_batches\": [" << json_array(r.leg_batches[0]) << ", "
           << json_array(r.leg_batches[1]) << ", " << json_array(r.leg_batches[2]) << "],\n     \"legislation_rows\": ["
           << json_array(r.leg_rows[0]) << ", " << json_array(r.leg_rows[1]) << ", " << json_array(r.leg_rows[2])
           << "]";
        if (k == 0) {
            os << ",\n     \"years\": [\n";
            for (std::size_t i = 0; i < r.years.size(); ++i) {
                const YearCounts& c = r.years[i];
                os << "       {\"year\": " << c.year << ", \"alive\": " << c.alive << ", \"not_retired_by_age_55_70\": "
                   << json_array(c.by_age) << ", \"by_length\": " << json_array(c.by_length)
                   << ", \"sum_length\": " << c.sum_length << "}" << (i + 1 < r.years.size() ? ",\n" : "\n");
            }
            os << "     ]";
        }
        os << "}" << (k + 1 < reps.size() ? ",\n" : "\n");
    }
    os << "  ]\n}\n";
    return os.str();
}

}  // namespace

int main(int argc, char** argv) {
    const Options o = parse(argc, argv);
    const std::vector<std::string> sets{"run.last_year=" + std::to_string(o.last_year)};
    auto resolved = scenario::resolve_scenario(o.scenario, sets);
    if (!resolved) {
        die("scénario " + o.scenario.string());
    }
    const scenario::Scenario& s = resolved->scenario;
    auto prepared = app::pipeline::prepare(s);
    if (!prepared) {
        die("préparation : " + prepared.error());
    }
    omp_set_num_threads(o.threads);

    std::vector<Repetition> reps;
    for (int k = 0; k < o.repetitions; ++k) {
        const BenchLegislation reference;
        const BenchLegislation leg{s.legislation.reforme_rg, s.legislation.reforme_agirc_arrco,
                                   s.legislation.reforme_aspa, s.legislation.reforme_fp, s.legislation.reforme_cumul};
        reps.push_back(o.native ? run_once(s, *prepared, o, leg, reference.native(), leg.native())
                                : run_once(s, *prepared, o, leg, reference.backend(), leg.backend()));
        const Repetition& r = reps.back();
        double leg_sim = 0, leg_replay = 0;
        for (std::size_t j = 0; j < kFamilles; ++j) {
            leg_replay += r.leg_seconds[0][j];
            leg_sim += r.leg_seconds[1][j] + r.leg_seconds[2][j];
        }
        std::fprintf(stderr,
                     "répétition %d : %zu personnes à T0 ; génération %.2f s ; rejeu %.2f s (législation %.2f s, "
                     "%.1f %%) ; calage %.2f s ; simulation %.2f s (législation %.2f s, %.1f %%)\n",
                     k + 1, r.persons_t0, r.generate, r.replay, leg_replay, 100.0 * leg_replay / r.replay, r.calage, r.simulate,
                     leg_sim, 100.0 * leg_sim / r.simulate);
    }
    const std::string json = to_json(o, reps);
    if (o.json.empty()) {
        std::fputs(json.c_str(), stdout);
    } else {
        std::ofstream{o.json} << json;
    }
    return 0;
}
