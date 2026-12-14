#include "microsim/app/run.hpp"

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

namespace {

/// Législation construite pour une exécution : indices macro, barèmes de
/// simulation et backend. Non copiable : le contexte pointe sur ses membres.
class Legislation {
public:
    Legislation(const macro::HypothesesMacro& h, Year first, Year last) : indices_{h, first, last} {}
    Legislation(const Legislation&) = delete;
    Legislation& operator=(const Legislation&) = delete;

    /// Barèmes de [first + 1, last] (les indices doivent couvrir l'année précédente).
    std::expected<void, std::string> build(const legislation::BaremesRg& publies, legislation::ReformeRg reforme) {
        auto b = legislation::baremes_depuis_hypotheses(publies, indices_, indices_.premiere() + std::chrono::years{1},
                                                        indices_.derniere());
        if (!b) {
            return std::unexpected(b.error().fichier.string() + " : " + b.error().message);
        }
        backend_ = std::make_unique<legislation::CatalaBackend>(std::move(*b), std::move(reforme));
        ctx_ = std::make_unique<legislation::ContexteRg>(legislation::LegislationBackendRef{*backend_}, &indices_);
        return {};
    }

    [[nodiscard]] const legislation::ContexteRg& context() const noexcept { return *ctx_; }

private:
    macro::IndicesMacro indices_;
    std::unique_ptr<legislation::CatalaBackend> backend_;
    std::unique_ptr<legislation::ContexteRg> ctx_;
};

std::string describe_failure(const YearFailure& f) {
    std::ostringstream os;
    os << "année " << static_cast<int>(f.year) << " : ";
    if (!f.violations.empty()) {
        os << f.violations.size() << " violation(s) d'invariants ";
    }
    if (!f.alignment.empty()) {
        os << f.alignment.size() << " cellule(s) d'alignement impossibles (checks.alignment = \"fail\") ";
    }
    if (!f.legislation.empty()) {
        os << f.legislation.size() << " échec(s) du backend législatif ";
    }
    if (!f.audit.empty()) {
        os << f.audit.size() << " écart(s) de l'audit ";
    }
    return os.str();
}

/// Réserve <out>/<nom>-<hash court>, ou -2, -3… si le nom est pris : jamais
/// d'écrasement. create_directory échoue si le dossier existe, ce qui rend la
/// réservation sûre même entre deux exécutions simultanées.
std::expected<fs::path, std::string> claim_run_dir(const fs::path& out, const std::string& base) {
    std::error_code ec;
    fs::create_directories(out, ec);
    if (ec) {
        return std::unexpected("création de " + out.string() + " : " + ec.message());
    }
    for (int k = 1; k < 10'000; ++k) {
        const fs::path dir = out / (k == 1 ? base : base + "-" + std::to_string(k));
        if (fs::create_directory(dir, ec)) {
            return dir;
        }
        if (ec) {
            return std::unexpected("création de " + dir.string() + " : " + ec.message());
        }
    }
    return std::unexpected("trop d'exécutions de même nom dans " + out.string());
}

std::expected<void, std::string> write_text(const fs::path& file, const std::string& text) {
    std::error_code ec;
    if (fs::exists(file, ec)) {
        return std::unexpected("le fichier existe déjà : " + file.string());
    }
    std::ofstream os{file, std::ios::binary};
    os << text;
    os.close();
    if (!os) {
        return std::unexpected("écriture de " + file.string());
    }
    return {};
}

/// Ce que l'exécution prépare avant de simuler. Toute erreur ici est une erreur
/// de scénario (code 2).
struct Prepared {
    std::unique_ptr<Legislation> reference;  ///< rejeu du passé : toujours le droit en vigueur
    std::unique_ptr<Legislation> simulated;  ///< simulation : avec la réforme du scénario
    EngineParams engine;
};

std::expected<Prepared, std::string> prepare(const Scenario& s) {
    auto h = macro::charger_hypotheses(s.legislation.hypotheses_macro.path);
    if (!h) {
        return std::unexpected(h.error().fichier.string() + ":" + std::to_string(h.error().ligne) + " : " +
                               h.error().message);
    }
    auto publies = legislation::charger_baremes_rg(s.legislation.baremes.path);
    if (!publies) {
        return std::unexpected(publies.error().fichier.string() + ":" + std::to_string(publies.error().ligne) + " : " +
                               publies.error().message);
    }
    // Indices de T0 − 120 (première année d'épisode des plus âgés) à la dernière
    // année simulée + 1 (départs planifiés l'année suivante).
    const Year first = s.synthetic.t0 - std::chrono::years{120};
    const Year last = s.run.last_year + std::chrono::years{1};
    Prepared p;
    p.reference = std::make_unique<Legislation>(*h, first, last);
    p.simulated = std::make_unique<Legislation>(*h, first, last);
    if (auto r = p.reference->build(*publies, {}); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = p.simulated->build(*publies, s.legislation.reforme_rg); !r) {
        return std::unexpected(r.error());
    }
    p.engine = scenario::engine_params(s);
    switch (s.alignment.source) {
        case scenario::AlignmentSource::None:
            break;
        case scenario::AlignmentSource::Fictive:
            p.engine.alignment = fictive_alignment(p.engine, s.synthetic.t0, s.run.last_year);
            break;
        case scenario::AlignmentSource::File: {
            auto t = charger_cibles(s.alignment.file.path);
            if (!t) {
                return std::unexpected(t.error().fichier.string() + ":" + std::to_string(t.error().ligne) + " : " +
                                       t.error().message);
            }
            p.engine.alignment.targets = std::move(*t);
            break;
        }
    }
    if (auto reason = check_alignment(p.engine.alignment)) {
        return std::unexpected("alignement : " + std::string{*reason});
    }
    return p;
}

class Writer {
public:
    Writer(fs::path dir, const scenario::ResolvedScenario& r) : dir_{std::move(dir)}, resolved_{r} {}

    std::expected<void, std::string> table(const std::string& relative, const output::TableData& t,
                                           const std::string& table_name) {
        const fs::path file = dir_ / relative;
        std::error_code ec;
        fs::create_directories(file.parent_path(), ec);
        output::WriterSettings ws;
        ws.compression = resolved_.scenario.output.compression;
        ws.row_group_rows = resolved_.scenario.output.row_group_rows;
        ws.metadata = {{"microsim.format_version", "1"},
                       {"microsim.scenario_sha256", resolved_.sha256},
                       {"microsim.table", table_name}};
        if (auto w = output::write_parquet(t, file, ws); !w) {
            return w;
        }
        return record(relative, t.rows());
    }

    std::expected<void, std::string> text(const std::string& relative, const std::string& content) {
        if (auto w = write_text(dir_ / relative, content); !w) {
            return w;
        }
        return record(relative, 0);
    }

    [[nodiscard]] const std::vector<OutputFile>& outputs() const noexcept { return outputs_; }

private:
    std::expected<void, std::string> record(const std::string& relative, std::uint64_t rows) {
        auto h = io::sha256_file(dir_ / relative);
        if (!h) {
            return std::unexpected("relecture de " + relative);
        }
        outputs_.push_back(OutputFile{relative, rows, *h});
        return {};
    }

    fs::path dir_;
    const scenario::ResolvedScenario& resolved_;
    std::vector<OutputFile> outputs_;
};

std::string rep_suffix(std::uint32_t r) {
    std::string s = std::to_string(r);
    return std::string(s.size() < 4 ? 4 - s.size() : 0, '0') + s;
}

}  // namespace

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
    manifest.resolved = &*resolved;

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
    Writer writer{*dir, *resolved};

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
    output::TableData pensions;
    const Prepared& p = *prepared;
    SyntheticParams sp = s.synthetic;
    sp.households = s.run.households;

    for (std::uint32_t r = 0; r < s.run.replications; ++r) {
        const rng::Replication rep{r};
        const rng::Seed seed{s.run.seed};
        auto generated = generate_synthetic_population(seed, sp, {}, rep);
        if (!generated) {
            return finish(ExitCode::Simulation, "simulation_error",
                          "Simulation : population synthétique : " + std::string{generated.error().field} + " " +
                              std::string{generated.error().reason});
        }
        auto replayed = rejouer_droits(std::move(*generated), p.reference->context(), p.engine.departure);
        if (!replayed) {
            return finish(ExitCode::Simulation, "simulation_error",
                          "Simulation : rejeu des droits : échec en " +
                              std::to_string(replayed.error().failures.empty()
                                                 ? 0
                                                 : static_cast<int>(replayed.error().failures.front().year)));
        }
        Population pop = std::move(*replayed);
        manifest.persons_t0.push_back(pop.size<Persons>());
        out << "Réplication " << r << " : " << pop.size<Persons>() << " personnes à T0\n";

        const auto scheduler = make_annual_scheduler(p.engine, p.simulated->context());
        SimulationOptions opts{.seed = seed, .last_year = s.synthetic.t0};
        switch (s.checks.validate_each_year) {
            case scenario::ValidateMode::Auto:
                opts.validate = kValidateEachYearByDefault;
                break;
            case scenario::ValidateMode::Yes:
                opts.validate = ValidateEachYear::Yes;
                break;
            case scenario::ValidateMode::No:
                opts.validate = ValidateEachYear::No;
                break;
        }
        opts.alignment_check =
            s.checks.alignment == scenario::AlignmentCheckMode::Fail ? AlignmentCheck::Fail : AlignmentCheck::Report;
        opts.audit = s.checks.audit == scenario::AuditMode::Yearly ? &p.simulated->context() : nullptr;
        opts.replication = rep;

        const output::RunKeys keys{s.name, r};
        output::YearlyTables yearly{keys, pensions_annual};
        for (Year y = s.synthetic.t0; y <= s.run.last_year; y += std::chrono::years{1}) {
            opts.last_year = y;
            if (auto sim = simulate(pop, scheduler, opts); !sim) {
                return finish(ExitCode::Simulation, "simulation_error",
                              "Simulation : réplication " + std::to_string(r) + ", " + describe_failure(sim.error()));
            }
            yearly.add_year(pop, y);
        }
        if (!output::append_rows(aggregates, yearly.aggregates()) || !output::append_rows(states, yearly.states()) ||
            !output::append_rows(alignment, output::alignment_table(pop, keys)) ||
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
                                      {"alignment", &alignment}}) {
        if (auto w = writer.table(name + ".parquet", *table, name); !w) {
            return write_failed(w.error());
        }
    }
    if (pensions_annual) {
        if (auto w = writer.table("panel/pensions_annual.parquet", pensions, "pensions_annual"); !w) {
            return write_failed(w.error());
        }
    }
    out << "Terminé : " << writer.outputs().size() << " fichiers\n";
    return finish(ExitCode::Ok, "ok", "");
}

}  // namespace microsim::app
