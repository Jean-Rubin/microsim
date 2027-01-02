#include "microsim/app/run.hpp"

#include "pipeline.hpp"

#include "microsim/app/manifest.hpp"
#include "microsim/engine/alignment_targets.hpp"
#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/io/sha256.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/macro/hypotheses.hpp"
#include "microsim/output/parquet.hpp"
#include "microsim/output/tables.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/synthetic.hpp"
#include "microsim/scenario/load.hpp"

#include <omp.h>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <memory>
#include <ostream>
#include <sstream>

namespace microsim::app {

namespace fs = std::filesystem;
using scenario::Scenario;

using namespace pipeline;

RunResult run(const RunRequest& request, std::ostream& out, std::ostream& err) {
    const auto t0_clock = std::chrono::steady_clock::now();
    ManifestData manifest;
    manifest.started_at = utc_now();

    auto resolved = scenario::resolve_scenario(request.scenario, request.sets);
    if (!resolved) {
        for (const auto& e : resolved.error()) {
            err << scenario::describe(e) << '\n';
        }
        return RunResult{ExitCode::Scenario, {}, {}};
    }
    const Scenario& s = resolved->scenario;
    manifest.scenarios.push_back(ManifestScenario{&*resolved, {}});

    auto prepared = prepare(s);
    if (!prepared) {
        err << "Scénario : " << prepared.error() << '\n';
        return RunResult{ExitCode::Scenario, {}, {}};
    }

    if (request.threads) {
        omp_set_num_threads(*request.threads);
    }
    manifest.threads = omp_get_max_threads();

    auto dir = claim_run_dir(request.out_dir, s.name + "-" + resolved->short_hash());
    if (!dir) {
        err << "Écriture : " << dir.error() << '\n';
        return RunResult{ExitCode::Write, {}, {}};
    }
    manifest.directory = dir->filename().string();
    out << "Exécution : " << dir->string() << '\n';
    Writer writer{*dir, WriterConfig{s.output.compression, s.output.row_group_rows, resolved->sha256}};

    auto finish = [&](ExitCode code, std::string status, std::string error) -> RunResult {
        manifest.status = std::move(status);
        manifest.error = std::move(error);
        if (!manifest.error.empty()) {
            err << manifest.error << '\n';
        }
        manifest.outputs = writer.outputs();
        manifest.finished_at = utc_now();
        manifest.duration_seconds =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - t0_clock).count();
        toml::table m = manifest_table(manifest);
        if (auto w = write_text(*dir / "manifest.json", manifest_json(m)); !w) {
            err << "Écriture : " << w.error() << '\n';
            return RunResult{ExitCode::Write, *dir, std::move(m)};
        }
        return RunResult{code, *dir, std::move(m)};
    };
    auto write_failed = [&](const std::string& e) { return finish(ExitCode::Write, "write_error", "Écriture : " + e); };

    if (auto w = writer.text("scenario.canonical.toml", resolved->canonical); !w) {
        return write_failed(w.error());
    }

    const bool pensions_annual =
        std::ranges::find(s.output.panel, scenario::PanelTable::Pensions) != s.output.panel.end();
    output::TableData aggregates;
    output::TableData states;
    output::TableData alignment;
    output::TableData matching;
    output::TableData pensions;
    JournalCalage calages;
    const Prepared& p = *prepared;
    for (std::uint32_t r = 0; r < s.run.replications; ++r) {
        const rng::Replication rep{r};
        std::optional<RapportCalage> calage;
        auto initial = initial_population(s, p, rep, &calage);
        if (!initial) {
            return finish(ExitCode::Simulation, "simulation_error", "Simulation : " + initial.error());
        }
        Population pop = std::move(*initial);
        replanifier_t0(pop, s, p, rep);
        manifest.scenarios.front().persons_t0.push_back(pop.size<Persons>());
        out << "Réplication " << r << " : " << pop.size<Persons>() << " personnes à T0\n";
        if (calage) {
            calages.ajouter(rep, *calage, out);
        }

        const auto scheduler = make_annual_scheduler(p.engine, p.simulated->context());
        SimulationOptions opts = simulation_options(s, p, rep);

        const output::RunKeys keys{s.name, r};
        output::YearlyTables yearly{keys, pensions_annual};
        for (Year y = s.synthetic.t0; y <= s.run.last_year; y += std::chrono::years{1}) {
            opts.last_year = y;
            yearly.before_year(pop);
            if (auto sim = simulate(pop, scheduler, opts); !sim) {
                return finish(ExitCode::Simulation, "simulation_error",
                              "Simulation : réplication " + std::to_string(r) + ", " + describe_failure(sim.error()));
            }
            yearly.add_year(pop, y);
        }
        if (!output::append_rows(aggregates, yearly.aggregates()) || !output::append_rows(states, yearly.states()) ||
            !output::append_rows(alignment, output::alignment_table(pop, keys)) ||
            !output::append_rows(matching, output::matching_table(pop, keys)) ||
            (pensions_annual && !output::append_rows(pensions, yearly.pensions_annual()))) {
            return write_failed("tables de réplications incompatibles");
        }
        for (const scenario::PanelTable t : s.output.panel) {
            const std::string name{output::panel_table_name(t)};
            if (auto w = writer.table("panel/" + name + "/rep-" + rep_suffix(r) + ".parquet",
                                      output::panel_table(pop, t, keys), name);
                !w) {
                return write_failed(w.error());
            }
        }
    }

    for (const auto& [name, table] : {std::pair<std::string, const output::TableData*>{"aggregates", &aggregates},
                                      {"states", &states},
                                      {"alignment", &alignment},
                                      {"matching", &matching}}) {
        if (auto w = writer.table(name + ".parquet", *table, name); !w) {
            return write_failed(w.error());
        }
    }
    if (pensions_annual) {
        if (auto w = writer.table("panel/pensions_annual.parquet", pensions, "pensions_annual"); !w) {
            return write_failed(w.error());
        }
    }
    if (!calages.vide()) {
        if (auto w = writer.text("calage.csv", calages.csv()); !w) {
            return write_failed(w.error());
        }
    }
    out << "Terminé : " << writer.outputs().size() << " fichiers\n";
    return finish(ExitCode::Ok, "ok", "");
}

}  // namespace microsim::app
