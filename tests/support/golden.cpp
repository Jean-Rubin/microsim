#include "support/golden.hpp"

#include "support/temp_dir.hpp"

#include "microsim/app/compare.hpp"
#include "microsim/app/run.hpp"
#include "microsim/output/parquet.hpp"
#include "microsim/output/tables.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <map>
#include <optional>
#include <sstream>
#include <type_traits>
#include <utility>
#include <variant>

namespace microsim::testing {

namespace {

namespace fs = std::filesystem;
using scenario::PanelTable;

// --- Réglages des exécutions figées ---------------------------------------------------

// Horizon 2035 : la réforme « âge + 1 an » n'agit qu'à compter de 2028, sur les
// natifs de 1965 et après. Moins de 256 foyers et un seul thread : aucune équipe
// OpenMP n'est ouverte, le test tourne aussi sous TSan avec GCC.
constexpr std::string_view kHouseholds = "run.households=60";
constexpr std::string_view kLastYear = "run.last_year=2035";
constexpr int kThreads = 1;

// `run` sans alignement, `compare` avec les cibles des scénarios. La cible d'une
// cellule (un âge, un sexe) est arrondie à l'entier : dans une si petite population,
// presque toutes les cibles de naissance valent 0, et l'alignement ramènerait les
// naissances de 30 à 1. Les deux chemins sont donc figés, chacun par une commande.
constexpr std::string_view kRunAlignment = "alignment.source=\"none\"";

// Une personne sur deux disposée à une retraite progressive : aux valeurs par défaut, moins d'une
// sur trente, aucune des personnes figées n'en prend une.
constexpr std::string_view kRunProgressive = "departure.progressive.propension=[0.5, 0.5]";

constexpr std::array kPanel{PanelTable::Persons,  PanelTable::Unions,   PanelTable::Filiations,
                            PanelTable::Episodes, PanelTable::DroitsRg, PanelTable::DroitsAgircArrco,
                            PanelTable::DroitsFp, PanelTable::Pensions, PanelTable::DroitsReversion,
                            PanelTable::Allocations, PanelTable::ReductionsCumul, PanelTable::DroitsCumul};

/// Une table ajoutée au panel fait échouer la compilation ici (-Wswitch) :
/// l'ajouter à kPanel et à kRunFiles.
constexpr bool in_panel(PanelTable t) {
    switch (t) {
        case PanelTable::Persons:
        case PanelTable::Unions:
        case PanelTable::Filiations:
        case PanelTable::Episodes:
        case PanelTable::DroitsRg:
        case PanelTable::DroitsAgircArrco:
        case PanelTable::DroitsFp:
        case PanelTable::Pensions:
        case PanelTable::DroitsReversion:
        case PanelTable::Allocations:
        case PanelTable::ReductionsCumul:
        case PanelTable::DroitsCumul: return std::ranges::find(kPanel, t) != kPanel.end();
    }
    return false;
}
static_assert(std::ranges::all_of(kPanel, in_panel));

/// Sort d'une table Parquet : figée dans `golden`, ou écartée (`golden` vide).
struct Output {
    std::string_view parquet;
    std::string_view golden;
    std::vector<std::string_view> omit;
};

// Colonnes omises : `scenario`, `replication` et `reference` quand elles sont
// constantes ; `id` (rang de la ligne) dans les tables où aucune colonne ne le
// référence, car une ligne insérée décalerait toutes les suivantes.
std::vector<Output> run_outputs() {
    return {
        {"aggregates.parquet", "aggregates.csv", {"scenario", "replication"}},
        {"states.parquet", "states.csv", {"scenario", "replication"}},
        {"panel/persons/rep-0000.parquet", "persons.csv", {"scenario", "replication"}},
        {"panel/unions/rep-0000.parquet", "unions.csv", {"scenario", "replication", "id"}},
        {"panel/filiations/rep-0000.parquet", "filiations.csv", {"scenario", "replication", "id"}},
        {"panel/episodes/rep-0000.parquet", "episodes.csv", {"scenario", "replication", "id"}},
        {"panel/droits_rg/rep-0000.parquet", "droits_rg.csv", {"scenario", "replication", "id"}},
        {"panel/droits_agirc_arrco/rep-0000.parquet", "droits_agirc_arrco.csv", {"scenario", "replication", "id"}},
        {"panel/droits_fp/rep-0000.parquet", "droits_fp.csv", {"scenario", "replication", "id"}},
        {"panel/pensions/rep-0000.parquet", "pensions.csv", {"scenario", "replication"}},
        {"panel/droits_reversion/rep-0000.parquet", "droits_reversion.csv", {"scenario", "replication", "id"}},
        {"panel/allocations/rep-0000.parquet", "allocations.csv", {"scenario", "replication", "id"}},
        {"panel/reductions_cumul/rep-0000.parquet", "reductions_cumul.csv", {"scenario", "replication", "id"}},
        {"panel/droits_cumul/rep-0000.parquet", "droits_cumul.csv", {"scenario", "replication", "id"}},
        {"panel/pensions_annual.parquet", "pensions_annual.csv", {"scenario", "replication"}},
        {"alignment.parquet", "", {}},  // vide sans alignement ; figé par `compare`
        {"matching.parquet", "matching.csv", {"scenario", "replication", "id"}},
    };
}

std::vector<Output> compare_outputs() {
    return {
        {"paired/individuals.parquet", "individuals.csv", {"scenario", "replication", "reference"}},
        {"paired/aggregates.parquet", "paired_aggregates.csv", {"scenario", "replication", "reference"}},
        {"panel/pensions/rep-0000.parquet", "pensions.csv", {"replication"}},
        {"alignment.parquet", "alignment.csv", {"replication", "id"}},
        {"matching.parquet", "matching.csv", {"replication", "id"}},
        // Écartées : leur construction est déjà figée par `run`, et les trajectoires
        // des deux scénarios le sont, personne par personne, par les tables ci-dessus.
        {"aggregates.parquet", "", {}},
        {"states.parquet", "", {}},
        {"panel/pensions_annual.parquet", "", {}},
    };
}

// --- Texte ----------------------------------------------------------------------------

std::string iso_date(std::int32_t days) {
    const std::chrono::year_month_day d{std::chrono::sys_days{std::chrono::days{days}}};
    const auto two = [](unsigned v) { return (v < 10 ? "0" : "") + std::to_string(v); };
    return std::to_string(static_cast<int>(d.year())) + '-' + two(static_cast<unsigned>(d.month())) + '-' +
           two(static_cast<unsigned>(d.day()));
}

std::string cell(const output::ColumnData& c, std::size_t row) {
    if (!c.valid.empty() && c.valid[row] == 0) {
        return {};
    }
    return std::visit(
        [row](const auto& d) -> std::string {
            using D = std::decay_t<decltype(d)>;
            if constexpr (std::is_same_v<D, output::DictData>) {
                return d.dictionary.at(static_cast<std::size_t>(d.codes[row]));
            } else if constexpr (std::is_same_v<D, output::Date32Data>) {
                return iso_date(d.v[row]);
            } else {
                return std::to_string(d.v[row]);
            }
        },
        c.values);
}

// --- Différences ----------------------------------------------------------------------

std::vector<std::string_view> split_lines(std::string_view text) {
    std::vector<std::string_view> out;
    while (!text.empty()) {
        const std::size_t pos = text.find('\n');
        out.push_back(text.substr(0, pos));
        text.remove_prefix(pos == std::string_view::npos ? text.size() : pos + 1);
    }
    return out;
}

/// Numéros (0-indexés) des lignes de `a` en trop par rapport à `b`, multiplicité comprise.
std::vector<std::size_t> lines_only_in(const std::vector<std::string_view>& a, const std::vector<std::string_view>& b) {
    std::map<std::string_view, std::size_t> available;
    for (const std::string_view l : b) {
        ++available[l];
    }
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto it = available.find(a[i]);
        if (it == available.end() || it->second == 0) {
            out.push_back(i);
        } else {
            --it->second;
        }
    }
    return out;
}

void print_lines(std::ostream& os, char sign, const std::vector<std::string_view>& lines,
                 const std::vector<std::size_t>& rows, std::size_t max_lines) {
    for (std::size_t k = 0; k < std::min(rows.size(), max_lines); ++k) {
        os << sign << ' ' << rows[k] + 1 << ": " << lines[rows[k]] << '\n';
    }
    if (rows.size() > max_lines) {
        os << sign << " … " << rows.size() - max_lines << " autres lignes\n";
    }
}

// --- Exécutions -----------------------------------------------------------------------

std::expected<void, std::string> collect(const app::RunResult& result, const std::string& log,
                                         const std::vector<Output>& outputs, std::string_view dir,
                                         std::vector<GoldenFile>& files) {
    const std::string where{dir};
    if (result.code != app::ExitCode::Ok) {
        return std::unexpected(where + " : code " + std::to_string(static_cast<int>(result.code)) + "\n" + log);
    }
    // Toute table écrite est figée ou écartée nommément, et toute table attendue est écrite.
    std::vector<std::string> written;
    if (const toml::array* a = result.manifest["outputs"].as_array()) {
        for (const auto& o : *a) {
            written.push_back(o.at_path("path").value_or(std::string{}));
        }
    }
    for (const std::string& path : written) {
        if (path.ends_with(".parquet") && std::ranges::find(outputs, path, &Output::parquet) == outputs.end()) {
            return std::unexpected(where + " : " + path +
                                   " n'est ni figée ni écartée (tests/support/golden.cpp)");
        }
    }
    for (const Output& o : outputs) {
        if (std::ranges::find(written, o.parquet) == written.end()) {
            return std::unexpected(where + " : " + std::string{o.parquet} + " n'a pas été écrite");
        }
        if (o.golden.empty()) {
            continue;
        }
        auto table = output::read_parquet(result.run_dir / o.parquet);
        if (!table) {
            return std::unexpected(table.error());
        }
        auto text = golden_text(table->table, o.omit);
        if (!text) {
            return std::unexpected(where + "/" + std::string{o.golden} + " : " + text.error());
        }
        files.push_back({where + "/" + std::string{o.golden}, std::move(*text)});
    }
    return {};
}

}  // namespace

std::expected<std::string, std::string> golden_text(const output::TableData& table,
                                                    std::span<const std::string_view> omit) {
    for (const std::string_view name : omit) {
        if (std::ranges::find(table.columns, name, &output::ColumnData::name) == table.columns.end()) {
            return std::unexpected("colonne à omettre absente : " + std::string{name});
        }
    }
    std::string out;
    std::string header;
    std::vector<const output::ColumnData*> kept;
    for (const output::ColumnData& c : table.columns) {
        if (std::ranges::find(omit, c.name) != omit.end()) {
            continue;
        }
        if (std::holds_alternative<output::Float64Data>(c.values)) {
            out += "# colonne flottante, non figée : " + c.name + '\n';
            continue;
        }
        header += (kept.empty() ? "" : ";") + c.name;
        kept.push_back(&c);
    }
    out += header + '\n';
    for (std::size_t r = 0; r < table.rows(); ++r) {
        for (std::size_t k = 0; k < kept.size(); ++k) {
            if (k > 0) {
                out += ';';
            }
            out += cell(*kept[k], r);
        }
        out += '\n';
    }
    return out;
}

std::string golden_diff(std::string_view expected, std::string_view actual, std::size_t max_lines) {
    if (expected == actual) {
        return {};
    }
    const auto a = split_lines(expected);
    const auto b = split_lines(actual);
    const auto removed = lines_only_in(a, b);
    const auto added = lines_only_in(b, a);
    std::ostringstream os;
    if (removed.empty() && added.empty()) {
        const auto [x, y] = std::ranges::mismatch(a, b);
        if (x == a.end() || y == b.end()) {
            os << "mêmes lignes, fin de fichier différente\n";
        } else {
            os << "mêmes lignes, ordre différent à partir de la ligne " << (x - a.begin()) + 1 << '\n';
        }
        return os.str();
    }
    os << removed.size() << " ligne(s) disparue(s), " << added.size() << " ligne(s) apparue(s)\n";
    print_lines(os, '-', a, removed, max_lines);
    print_lines(os, '+', b, added, max_lines);
    return os.str();
}

fs::path golden_dir() {
    return fs::path{MICROSIM_TESTS_DIR} / "golden";
}

std::expected<std::vector<GoldenFile>, std::string> golden_outputs(scenario::BackendKind backend) {
    const fs::path scenarios = fs::path{MICROSIM_TESTS_DIR}.parent_path() / "scenarios";
    const TempDir dir;
    std::vector<std::string> sets{std::string{kHouseholds}, std::string{kLastYear}, "run.replications=1"};
    sets.emplace_back(backend == scenario::BackendKind::Native ? "legislation.backend=\"native\""
                                                               : "legislation.backend=\"catala\"");
    std::string panel;
    for (const PanelTable t : kPanel) {
        panel += (panel.empty() ? "\"" : ",\"") + std::string{output::panel_table_name(t)} + '"';
    }
    std::vector<GoldenFile> files;

    std::vector<std::string> run_sets = sets;
    run_sets.emplace_back(kRunAlignment);
    run_sets.emplace_back(kRunProgressive);
    run_sets.push_back("output.panel=[" + panel + "]");
    std::ostringstream out;
    std::ostringstream err;
    const app::RunResult run =
        app::run(app::RunRequest{scenarios / "reference.toml", run_sets, dir.path() / "run", kThreads}, out, err);
    if (auto r = collect(run, err.str(), run_outputs(), kGoldenRunDir, files); !r) {
        return std::unexpected(r.error());
    }

    sets.emplace_back("output.panel=[\"pensions\"]");
    const app::RunResult compare =
        app::compare(app::CompareRequest{scenarios / "reference.toml", scenarios / "aod_plus_1an.toml", sets,
                                         dir.path() / "compare", kThreads},
                     out, err);
    if (auto r = collect(compare, err.str(), compare_outputs(), kGoldenCompareDir, files); !r) {
        return std::unexpected(r.error());
    }
    return files;
}

}  // namespace microsim::testing
