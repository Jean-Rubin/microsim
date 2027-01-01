#include "microsim/app/compare.hpp"

#include "pipeline.hpp"

#include "microsim/app/manifest.hpp"
#include "microsim/engine/annual_schedule.hpp"
#include "microsim/io/sha256.hpp"
#include "microsim/output/paired.hpp"
#include "microsim/output/tables.hpp"
#include "microsim/scenario/load.hpp"

#include <omp.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <ostream>

namespace microsim::app {

namespace fs = std::filesystem;
using namespace pipeline;
using scenario::Scenario;

static_assert(static_cast<std::size_t>(output::DivergenceKind::None) == 0 &&
                  static_cast<std::size_t>(output::DivergenceKind::AtReferenceDeparture) == 1 &&
                  static_cast<std::size_t>(output::DivergenceKind::LegislationOnly) == 2 &&
                  static_cast<std::size_t>(output::DivergenceKind::Other) == 3 && output::kDivergenceKindCount == 4,
              "ManifestPaired::diagnostics suit l'ordre de DivergenceKind");

namespace {

/// Forme canonique → (clé, ligne). Une ligne par feuille, « clé = valeur ».
std::map<std::string, std::string> canonical_lines(const std::string& canonical) {
    std::map<std::string, std::string> lines;
    std::size_t start = 0;
    while (start < canonical.size()) {
        std::size_t end = canonical.find('\n', start);
        if (end == std::string::npos) {
            end = canonical.size();
        }
        const std::string line = canonical.substr(start, end - start);
        const std::size_t eq = line.find(" = ");
        lines.emplace(eq == std::string::npos ? line : line.substr(0, eq), line);
        start = end + 1;
    }
    return lines;
}

bool may_differ(const std::string& key) {
    return key == "name" || key.starts_with("legislation.reforme_rg.") ||
           key.starts_with("legislation.reforme_agirc_arrco.") || key.starts_with("legislation.reforme_aspa.") ||
           key.starts_with("legislation.reforme_fp.") || key.starts_with("legislation.reforme_cumul.");
}

output::Leviers leviers(const Scenario& s) {
    const auto& l = s.legislation;
    return {.rg = l.reforme_rg,
            .agirc_arrco = l.reforme_agirc_arrco,
            .aspa = l.reforme_aspa,
            .fp = l.reforme_fp,
            .cumul = l.reforme_cumul};
}

/// Ce que savent ceux qui choisissent leur départ ; absent si le module ne compare aucun montant. Les clés
/// lues sont communes aux deux scénarios (forbidden_differences).
std::optional<output::Anticipation> anticipation(const Scenario& s) {
    if (s.departure.module != DepartureModule::ValeurOption) {
        return std::nullopt;
    }
    return output::Anticipation{.annonce = s.legislation.date_annonce,
                                .age_examen = s.departure.age_examen,
                                .age_limite = s.departure.valeur.age_limite};
}

}  // namespace

std::vector<std::string> forbidden_differences(const std::string& canonical_reference,
                                               const std::string& canonical_reform) {
    const auto a = canonical_lines(canonical_reference);
    const auto b = canonical_lines(canonical_reform);
    std::vector<std::string> keys;
    for (const auto& [k, line] : a) {
        const auto it = b.find(k);
        if (!may_differ(k) && (it == b.end() || it->second != line)) {
            keys.push_back(k);
        }
    }
    for (const auto& [k, line] : b) {
        if (!may_differ(k) && !a.contains(k)) {
            keys.push_back(k);
        }
    }
    std::ranges::sort(keys);
    return keys;
}

RunResult compare(const CompareRequest& request, std::ostream& out, std::ostream& err) {
    const auto t0_clock = std::chrono::steady_clock::now();
    ManifestData manifest;
    manifest.started_at = utc_now();

    auto resolved_ref = scenario::resolve_scenario(request.reference, request.sets);
    auto resolved_reform = scenario::resolve_scenario(request.reform, request.sets);
    if (!resolved_ref || !resolved_reform) {
        for (const auto* r : {&resolved_ref, &resolved_reform}) {
            if (!*r) {
                for (const auto& e : r->error()) {
                    err << scenario::describe(e) << '\n';
                }
            }
        }
        return RunResult{ExitCode::Scenario, {}, {}};
    }
    const Scenario& s_ref = resolved_ref->scenario;
    const Scenario& s_reform = resolved_reform->scenario;
    if (const auto keys = forbidden_differences(resolved_ref->canonical, resolved_reform->canonical); !keys.empty()) {
        err << "Scénario : la référence et la réforme ne doivent différer que par name et "
               "legislation.reforme_rg.*, legislation.reforme_agirc_arrco.*, legislation.reforme_aspa.*, "
               "legislation.reforme_fp.* ou legislation.reforme_cumul.* ; "
               "clés qui diffèrent :\n";
        for (const auto& k : keys) {
            err << "  " << k << '\n';
        }
        return RunResult{ExitCode::Scenario, {}, {}};
    }
    if (s_ref.name == s_reform.name) {
        err << "Scénario : la référence et la réforme portent le même nom (" << s_ref.name << ")\n";
        return RunResult{ExitCode::Scenario, {}, {}};
    }
    manifest.scenarios.push_back(ManifestScenario{&*resolved_ref, {}});
    manifest.scenarios.push_back(ManifestScenario{&*resolved_reform, {}});

    auto prepared_ref = prepare(s_ref);
    auto prepared_reform = prepared_ref ? prepare(s_reform) : std::expected<Prepared, std::string>{};
    if (!prepared_ref || !prepared_reform) {
        err << "Scénario : " << (prepared_ref ? prepared_reform.error() : prepared_ref.error()) << '\n';
        return RunResult{ExitCode::Scenario, {}, {}};
    }

    if (request.threads) {
        omp_set_num_threads(*request.threads);
    }
    manifest.threads = omp_get_max_threads();

    // Hash de la paire : SHA-256 des deux hash concaténés (référence d'abord).
    const std::string pair_sha256 = io::sha256_hex(resolved_ref->sha256 + resolved_reform->sha256);
    auto dir =
        claim_run_dir(request.out_dir, s_ref.name + "-vs-" + s_reform.name + "-" + pair_sha256.substr(0, 12));
    if (!dir) {
        err << "Écriture : " << dir.error() << '\n';
        return RunResult{ExitCode::Write, {}, {}};
    }
    manifest.directory = dir->filename().string();
    out << "Comparaison : " << dir->string() << '\n';
    Writer writer{*dir, WriterConfig{s_ref.output.compression, s_ref.output.row_group_rows, pair_sha256}};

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
    auto simulation_failed = [&](const std::string& e) {
        return finish(ExitCode::Simulation, "simulation_error", "Simulation : " + e);
    };

    if (auto w = writer.text("reference.canonical.toml", resolved_ref->canonical); !w) {
        return write_failed(w.error());
    }
    if (auto w = writer.text("reforme.canonical.toml", resolved_reform->canonical); !w) {
        return write_failed(w.error());
    }

    const bool pensions_annual =
        std::ranges::find(s_ref.output.panel, scenario::PanelTable::Pensions) != s_ref.output.panel.end();
    output::TableData aggregates;
    output::TableData states;
    output::TableData alignment;
    output::TableData matching;
    output::TableData pensions;
    output::TableData paired_individuals;
    output::TableData paired_aggregates;
    std::vector<std::vector<output::GenerationMeans>> means;  ///< par réplication
    ManifestPaired paired_manifest;
    paired_manifest.reference = s_ref.name;
    paired_manifest.scenario = s_reform.name;
    JournalCalage calages;
    const Prepared& p_ref = *prepared_ref;
    const Prepared& p_reform = *prepared_reform;
    const std::vector<std::string> dictionary{s_ref.name, s_reform.name};
    const output::PairingSpec spec{s_ref.synthetic.t0, s_ref.run.last_year,
                                   output::reform_scope(leviers(s_ref), leviers(s_reform),
                                                        p_ref.simulated->baremes().cumul->nouvelles_regles_debut,
                                                        anticipation(s_ref)),
                                   &p_ref.simulated->indices()};

    for (std::uint32_t r = 0; r < s_ref.run.replications; ++r) {
        const rng::Replication rep{r};
        // Une seule population générée et rejouée (droit en vigueur dans les deux
        // scénarios) ; la copie garantit l'appariement par construction.
        std::optional<RapportCalage> calage;
        auto initial = initial_population(s_ref, p_ref, rep, &calage);
        if (!initial) {
            return simulation_failed(initial.error());
        }
        for (ManifestScenario& sc : manifest.scenarios) {
            sc.persons_t0.push_back(initial->size<Persons>());
        }
        out << "Réplication " << r << " : " << initial->size<Persons>() << " personnes à T0\n";
        if (calage) {
            calages.ajouter(rep, *calage, out);
        }

        const output::RunKeys keys_ref{s_ref.name, r, dictionary};
        const output::RunKeys keys_reform{s_reform.name, r, dictionary};
        Population pop_ref = *initial;
        Population pop_reform = std::move(*initial);
        replanifier_t0(pop_reform, s_reform, p_reform, rep);
        output::PensionCumul cumul_ref{p_ref.simulated->indices()};
        output::PensionCumul cumul_reform{p_reform.simulated->indices()};
        output::YearlyTables yearly_ref{keys_ref, pensions_annual};
        output::YearlyTables yearly_reform{keys_reform, pensions_annual};

        const auto scheduler_ref = make_annual_scheduler(p_ref.engine, p_ref.simulated->context());
        if (auto sim = output::simulate_tracked(pop_ref, scheduler_ref, simulation_options(s_ref, p_ref, rep), cumul_ref,
                                                &yearly_ref);
            !sim) {
            return simulation_failed(s_ref.name + ", réplication " + std::to_string(r) + ", " +
                                     describe_failure(sim.error()));
        }
        const auto scheduler_reform = make_annual_scheduler(p_reform.engine, p_reform.simulated->context());
        if (auto sim = output::simulate_tracked(pop_reform, scheduler_reform, simulation_options(s_reform, p_reform, rep),
                                                cumul_reform, &yearly_reform);
            !sim) {
            return simulation_failed(s_reform.name + ", réplication " + std::to_string(r) + ", " +
                                     describe_failure(sim.error()));
        }

        // Déciles figés dans la référence, appliqués aux deux scénarios.
        const auto deciles = output::career_deciles(pop_ref, s_ref.synthetic.t0, s_ref.run.last_year, {},
                                                    &s_ref.engine.salaire);
        const auto paired = output::pair_individuals(pop_ref, pop_reform, cumul_ref, cumul_reform, deciles, spec);
        if (!paired) {
            return simulation_failed("appariement, réplication " + std::to_string(r) + " : " + paired.error());
        }
        means.push_back(output::generation_means(*paired));
        const auto counts = output::count_divergences(*paired);
        for (std::size_t k = 0; k < counts.size(); ++k) {
            paired_manifest.diagnostics[k] += counts[k];
        }
        paired_manifest.persons += static_cast<std::int64_t>(paired->size());
        out << "  écarts appariés : " << paired->size() << " personnes, " << counts[1] << " divergent au départ de "
            << "référence, " << counts[2] << " par la seule législation, " << counts[3] << " ailleurs\n";
        // Effectif d'un groupe, et de ceux dont quelque chose change.
        const auto compter = [&](auto&& groupe) {
            const auto change = [](const output::PairedPerson& x) {
                return x.divergence_kind != output::DivergenceKind::None;
            };
            return std::pair{std::ranges::count_if(*paired, groupe),
                             std::ranges::count_if(*paired, [&](const auto& x) { return groupe(x) && change(x); })};
        };
        const auto lies = [&](output::Link link) {
            return compter([link](const output::PairedPerson& x) { return x.link == link && !x.concerned; });
        };
        const auto [vises, changes] = compter([](const output::PairedPerson& x) { return x.concerned; });
        const auto [reversion, reversion_changes] = lies(output::Link::Reversion);
        const auto [aspa, aspa_changes] = lies(output::Link::Aspa);
        out << "  champ de la réforme : " << vises << " personnes concernées (" << changes
            << " changent) ; liées sans l'être : " << reversion << " par la réversion (" << reversion_changes << "), "
            << aspa << " par l'ASPA seulement (" << aspa_changes
            << ") ; changent hors du champ : " << lies(output::Link::None).second << '\n';

        const output::PairedKeys pkeys{s_reform.name, s_ref.name, r};
        bool ok = output::append_rows(paired_individuals, output::paired_individuals_table(*paired, pkeys)) &&
                  output::append_rows(paired_aggregates, output::paired_aggregates_table(*paired, pkeys));
        for (const auto& [pop, yearly, keys] :
             {std::tuple<const Population*, const output::YearlyTables*, const output::RunKeys*>{&pop_ref, &yearly_ref,
                                                                                                  &keys_ref},
              {&pop_reform, &yearly_reform, &keys_reform}}) {
            ok = ok && output::append_rows(aggregates, yearly->aggregates()) &&
                 output::append_rows(states, yearly->states()) &&
                 output::append_rows(alignment, output::alignment_table(*pop, *keys)) &&
                 output::append_rows(matching, output::matching_table(*pop, *keys)) &&
                 (!pensions_annual || output::append_rows(pensions, yearly->pensions_annual()));
        }
        if (!ok) {
            return write_failed("tables de réplications incompatibles");
        }
        for (const scenario::PanelTable t : s_ref.output.panel) {
            const std::string name{output::panel_table_name(t)};
            output::TableData both = output::panel_table(pop_ref, t, keys_ref);
            if (!output::append_rows(both, output::panel_table(pop_reform, t, keys_reform))) {
                return write_failed("panel " + name + " : tables incompatibles");
            }
            if (auto w = writer.table("panel/" + name + "/rep-" + rep_suffix(r) + ".parquet", both, name); !w) {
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
    for (const auto& [name, table] :
         {std::pair<std::string, const output::TableData*>{"individuals", &paired_individuals},
          {"aggregates", &paired_aggregates}}) {
        const std::string path = "paired/" + name + ".parquet";
        if (auto w = writer.table(path, *table, "paired_" + name); !w) {
            return write_failed(w.error());
        }
        paired_manifest.files.push_back(path);
    }
    // Incertitude Monte Carlo : à partir de deux réplications.
    if (means.size() >= 2) {
        const std::string path = "paired/by_generation.parquet";
        if (auto w = writer.table(path, output::paired_by_generation_table(means, s_reform.name, s_ref.name),
                                  "paired_by_generation");
            !w) {
            return write_failed(w.error());
        }
        paired_manifest.files.push_back(path);
    }
    manifest.paired.push_back(std::move(paired_manifest));
    if (!calages.vide()) {
        if (auto w = writer.text("calage.csv", calages.csv()); !w) {
            return write_failed(w.error());
        }
    }
    out << "Terminé : " << writer.outputs().size() << " fichiers\n";
    return finish(ExitCode::Ok, "ok", "");
}

}  // namespace microsim::app
