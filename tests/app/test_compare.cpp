// microsim compare (tâche 11) : contrôle des deux scénarios (code 2),
// déterminisme des sorties à 1 et 4 threads, manifeste et tables appariées.
// Les propriétés des écarts eux-mêmes (non-concernés identiques, début de la
// divergence…) sont testées sur les populations dans tests/output/test_paired.cpp.

#include "support/temp_dir.hpp"

#include "microsim/app/cli.hpp"
#include "microsim/app/compare.hpp"
#include "microsim/output/parquet.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace microsim;
using microsim::testing::read_bytes;
using microsim::testing::TempDir;
namespace fs = std::filesystem;

/// Petite référence : 20 ménages (fichier sous la seconde en dev), 2020 à 2022.
/// La réforme (AOD + 12 mois pour les natifs de 1958 et après, à compter du
/// 1/1/2021) touche les départs de 2021 et 2022 : la paire a des personnes qui
/// divergent.
std::string small_reference() {
    return "name = \"ref\"\n"
           "[run]\nseed = 4242\nhouseholds = 100\nreplications = 2\nlast_year = 2022\n"
           "[legislation]\nbaremes = \"" MICROSIM_LEGISLATION_DIR "/baremes\"\n"
           "hypotheses_macro = \"" MICROSIM_PARAMS_DIR "/hypotheses_macro.csv\"\n"
           "fonction_publique = \"" MICROSIM_PARAMS_DIR "/fonction_publique.csv\"\n"
           "[alignment]\nsource = \"fictive\"\n"
           "[output]\npanel = [\"persons\", \"episodes\"]\n";
}

std::string small_reform(const std::string& extra = {}) {
    return "extends = \"ref.toml\"\nname = \"aod\"\n" + extra +
           "[legislation.reforme_rg]\ndecalage_age_ouverture_droits = 12\n"
           "decalage_aod_nes_a_partir_du = 1958-01-01\n"
           "decalage_aod_effet_a_partir_du = 2021-01-01\n";
}

app::RunResult compare_ok(const fs::path& ref, const fs::path& reform, const fs::path& out, int threads) {
    std::ostringstream o;
    std::ostringstream e;
    app::RunResult r = app::compare(app::CompareRequest{ref, reform, {}, out, threads}, o, e);
    INFO(e.str());
    REQUIRE(r.code == app::ExitCode::Ok);
    return r;
}

std::vector<std::string> output_paths(const toml::table& manifest) {
    std::vector<std::string> paths;
    const toml::array* outputs = manifest["outputs"].as_array();
    REQUIRE(outputs != nullptr);
    for (const auto& o : *outputs) {
        paths.push_back(o.at_path("path").value<std::string>().value_or(""));
    }
    return paths;
}

toml::table without_volatile(toml::table m) {
    auto* run = m["run"].as_table();
    REQUIRE(run != nullptr);
    for (const auto key : app::kVolatileRunFields) {
        REQUIRE(run->contains(key));
        run->erase(key);
    }
    return m;
}

int cli(std::vector<std::string> args, std::string* err_text = nullptr) {
    std::ostringstream o;
    std::ostringstream e;
    const int code = app::main(args, o, e);
    if (err_text != nullptr) {
        *err_text = e.str();
    }
    return code;
}

std::int64_t integer(const toml::table& m, std::string_view path) {
    const auto v = m.at_path(path).value<std::int64_t>();
    REQUIRE(v.has_value());
    return *v;
}

}  // namespace

TEST_CASE("compare : 1 et 4 threads donnent les mêmes octets ; manifeste et tables appariées", "[fast][app]") {
    const TempDir dir;
    const auto ref = dir.write("ref.toml", small_reference());
    const auto reform = dir.write("aod.toml", small_reform());
    const auto out = dir.path() / "runs";
    const app::RunResult a = compare_ok(ref, reform, out, 1);
    const app::RunResult b = compare_ok(ref, reform, out, 4);

    CHECK(a.run_dir.filename().string().starts_with("ref-vs-aod-"));
    CHECK(b.run_dir.filename().string() == a.run_dir.filename().string() + "-2");

    const std::vector<std::string> files = output_paths(a.manifest);
    REQUIRE(files == output_paths(b.manifest));
    // 2 formes canoniques, panel 2 tables × 2 réplications, 4 tables, 3 tables
    // appariées (by_generation : R = 2).
    CHECK(files.size() == 2 + 2 * 2 + 4 + 3);
    for (const std::string& f : files) {
        INFO(f);
        CHECK(read_bytes(a.run_dir / f) == read_bytes(b.run_dir / f));
    }
    CHECK(without_volatile(a.manifest) == without_volatile(b.manifest));
    CHECK(read_bytes(a.run_dir / "manifest.json") == app::manifest_json(a.manifest));

    // Manifeste : deux scénarios, mêmes effectifs à T0 (une seule population
    // rejouée), une entrée paired.
    const toml::table& m = a.manifest;
    REQUIRE(m["scenarios"].as_array() != nullptr);
    REQUIRE(m["scenarios"].as_array()->size() == 2);
    CHECK(m.at_path("scenarios[0].name").value<std::string>() == "ref");
    CHECK(m.at_path("scenarios[1].name").value<std::string>() == "aod");
    CHECK(*m.at_path("scenarios[0].persons_t0").as_array() == *m.at_path("scenarios[1].persons_t0").as_array());
    REQUIRE(m["paired"].as_array() != nullptr);
    REQUIRE(m["paired"].as_array()->size() == 1);
    CHECK(m.at_path("paired[0].reference").value<std::string>() == "ref");
    CHECK(m.at_path("paired[0].scenario").value<std::string>() == "aod");
    const std::int64_t persons = integer(m, "paired[0].persons");
    const std::int64_t none = integer(m, "paired[0].diagnostics.none");
    const std::int64_t at_departure = integer(m, "paired[0].diagnostics.at_reference_departure");
    const std::int64_t legislation_only = integer(m, "paired[0].diagnostics.legislation_only");
    const std::int64_t other = integer(m, "paired[0].diagnostics.other");
    CHECK(none + at_departure + legislation_only + other == persons);
    CHECK(at_departure > 0);  // la réforme mord : le test exerce la divergence
    CHECK(other == 0);        // aucune personne exposée au décalage des rangs (plan, point 5)
    const auto* paired_files = m.at_path("paired[0].files").as_array();
    REQUIRE(paired_files != nullptr);
    CHECK(paired_files->size() == 3);

    // Table individuelle : une ligne par personne du champ et par réplication.
    auto ind = output::read_parquet(a.run_dir / "paired/individuals.parquet");
    REQUIRE(ind.has_value());
    CHECK(static_cast<std::int64_t>(ind->table.rows()) == persons);
    const auto& meta = ind->metadata;
    CHECK(std::ranges::find(meta, std::pair<std::string, std::string>{"microsim.table", "paired_individuals"}) !=
          meta.end());

    // Incertitude Monte Carlo : générations non concernées (nées avant 1958),
    // trajectoires et droits propres identiques, donc écart nul dans chaque réplication :
    // sd_crn = 0 et rapport des variances absent. Réversions et ASPA peuvent dépendre d'un
    // conjoint, et le total les contient.
    const std::vector<std::string> propres{"pension_cumul",        "jours_emploi", "age_departure_months",
                                           "pension_liq", "aa_pension_cumul"};
    auto bygen = output::read_parquet(a.run_dir / "paired/by_generation.parquet");
    REQUIRE(bygen.has_value());
    const auto& bt = bygen->table;
    const auto column = [&](std::string_view name) -> const output::ColumnData& {
        const auto it = std::ranges::find_if(bt.columns, [&](const auto& c) { return c.name == name; });
        REQUIRE(it != bt.columns.end());
        return *it;
    };
    const auto& generation = std::get<output::Int32Data>(column("generation").values).v;
    const auto& reps = std::get<output::Int32Data>(column("replications").values).v;
    const auto& delta = std::get<output::Float64Data>(column("mean_delta").values).v;
    const auto& sd_crn = std::get<output::Float64Data>(column("sd_crn").values).v;
    const auto& indicator = std::get<output::DictData>(column("indicator").values);
    const auto& ratio_valid = column("variance_ratio").valid;
    REQUIRE(bt.rows() > 0);
    std::size_t unconcerned = 0;
    for (std::size_t i = 0; i < bt.rows(); ++i) {
        CHECK(reps[i] <= 2);
        const std::string& nom = indicator.dictionary.at(static_cast<std::size_t>(indicator.codes[i]));
        if (generation[i] < 1958 && reps[i] == 2 && std::ranges::contains(propres, nom)) {
            ++unconcerned;
            CHECK(delta[i] == 0.0);
            CHECK(sd_crn[i] == 0.0);
            CHECK(ratio_valid[i] == 0);
        }
    }
    CHECK(unconcerned > 0);

    // Tables usuelles : les deux scénarios, même dictionnaire.
    auto agg = output::read_parquet(a.run_dir / "aggregates.parquet");
    REQUIRE(agg.has_value());
    const auto& scenario = std::get<output::DictData>(agg->table.columns[0].values);
    CHECK(scenario.dictionary == std::vector<std::string>{"ref", "aod"});
    CHECK(std::ranges::count(scenario.codes, 0) == std::ranges::count(scenario.codes, 1));
}

TEST_CASE("compare : scénario « fin du plafond de la réversion » livré, écarts sur la réversion et l'ASPA", "[slow][app][paired][omp]") {
    // Le fichier du dépôt, sur une petite population : la pension propre ne bouge pour
    // personne, la réversion ne change que chez les concernés, et l'ASPA que chez eux et
    // chez les personnes liées.
    const TempDir dir;
    const fs::path scenarios = fs::path{MICROSIM_TESTS_DIR}.parent_path() / "scenarios";
    std::ostringstream o;
    std::ostringstream e;
    const app::RunResult r = app::compare(
        app::CompareRequest{scenarios / "reference.toml", scenarios / "reversion_sans_plafond.toml",
                            {"run.households=100", "run.replications=2", "run.last_year=2040"}, dir.path() / "runs", 4},
        o, e);
    INFO(e.str());
    REQUIRE(r.code == app::ExitCode::Ok);
    CHECK(integer(r.manifest, "paired[0].diagnostics.other") == 0);
    CHECK(integer(r.manifest, "paired[0].diagnostics.at_reference_departure") == 0);

    auto ind = output::read_parquet(r.run_dir / "paired/individuals.parquet");
    REQUIRE(ind.has_value());
    const auto& t = ind->table;
    const auto column = [&](std::string_view name) -> const output::ColumnData& {
        const auto it = std::ranges::find_if(t.columns, [&](const auto& c) { return c.name == name; });
        REQUIRE(it != t.columns.end());
        return *it;
    };
    const auto& concerned = std::get<output::Int32Data>(column("concerned").values).v;
    const auto& linked = std::get<output::Int32Data>(column("linked").values).v;
    const auto& pension = std::get<output::Int64Data>(column("delta_pension_cumul").values).v;
    const auto& reversion = std::get<output::Int64Data>(column("delta_reversion_cumul").values).v;
    const auto& aa_pension = std::get<output::Int64Data>(column("delta_aa_pension_cumul").values).v;
    const auto& aa_reversion = std::get<output::Int64Data>(column("delta_aa_reversion_cumul").values).v;
    const auto& aspa = std::get<output::Int64Data>(column("delta_aspa_cumul").values).v;
    const auto& total = std::get<output::Int64Data>(column("delta_total_cumul").values).v;
    std::size_t gained = 0;
    for (std::size_t i = 0; i < t.rows(); ++i) {
        CHECK((concerned[i] == 1 || linked[i] == 1 || aspa[i] == 0));
        CHECK(pension[i] == 0);
        CHECK(aa_pension[i] == 0);
        CHECK(aa_reversion[i] == 0);
        CHECK(total[i] == reversion[i] + aspa[i]);
        CHECK(reversion[i] >= 0);
        CHECK((concerned[i] == 1 || reversion[i] == 0));
        gained += reversion[i] > 0 ? 1U : 0U;
    }
    CHECK(gained > 0);

    // Incertitude Monte Carlo par génération, ensemble et par sexe.
    auto bygen = output::read_parquet(r.run_dir / "paired/by_generation.parquet");
    REQUIRE(bygen.has_value());
    const auto sex = std::ranges::find_if(bygen->table.columns, [](const auto& c) { return c.name == "sex"; });
    REQUIRE(sex != bygen->table.columns.end());
    CHECK(std::ranges::count(sex->valid, 0) > 0);
    CHECK(std::ranges::count(sex->valid, 1) > 0);
}

TEST_CASE("compare : scénario « minimum contributif relevé » livré, départs inchangés", "[slow][app][paired][omp]") {
    const TempDir dir;
    const fs::path scenarios = fs::path{MICROSIM_TESTS_DIR}.parent_path() / "scenarios";
    std::ostringstream o;
    std::ostringstream e;
    const app::RunResult r = app::compare(
        app::CompareRequest{scenarios / "reference.toml", scenarios / "mico_releve.toml",
                            {"run.households=100", "run.last_year=2045"}, dir.path() / "runs", 4},
        o, e);
    INFO(e.str());
    REQUIRE(r.code == app::ExitCode::Ok);
    CHECK(integer(r.manifest, "paired[0].diagnostics.other") == 0);
    CHECK(integer(r.manifest, "paired[0].diagnostics.at_reference_departure") == 0);
    CHECK(integer(r.manifest, "paired[0].diagnostics.legislation_only") > 0);
}

TEST_CASE("compare : codes de retour", "[fast][app]") {
    const TempDir dir;
    const auto ref = dir.write("ref.toml", small_reference());
    std::string err;

    SECTION("usage : deux scénarios attendus") {
        CHECK(cli({"compare", ref.string()}, &err) == 1);
        CHECK(err.find("deux fichiers") != std::string::npos);
    }
    SECTION("scénarios qui diffèrent hors name et legislation.reforme_rg") {
        const auto reform = dir.write("aod.toml", small_reform("[run]\nseed = 7\n"));
        CHECK(cli({"compare", ref.string(), reform.string()}, &err) == 2);
        CHECK(err.find("run.seed") != std::string::npos);
        CHECK(err.find("legislation.reforme_rg") != std::string::npos);  // dans le message d'explication seulement
        CHECK(app::forbidden_differences("a = 1\nname = \"x\"\n", "a = 2\nb = 3\nname = \"y\"\n") ==
              std::vector<std::string>{"a", "b"});
        CHECK(app::forbidden_differences("legislation.reforme_rg.x = 1\n", "legislation.reforme_rgx = 1\n") ==
              std::vector<std::string>{"legislation.reforme_rgx"});
        CHECK(app::forbidden_differences("legislation.reforme_aspa.x = 1\n", "legislation.reforme_agirc_arrco.y = 1\n")
                  .empty());
    }
    SECTION("même nom") {
        const auto reform = dir.write("aod.toml", small_reform());
        const auto same = dir.write("same.toml", "extends = \"aod.toml\"\nname = \"ref\"\n");
        CHECK(cli({"compare", ref.string(), same.string()}, &err) == 2);
        CHECK(err.find("même nom") != std::string::npos);
    }
    SECTION("date d'effet absente, pas au 1er janvier, ou avant T0 + 1") {
        const auto missing =
            dir.write("m.toml", "extends = \"ref.toml\"\nname = \"m\"\n"
                                "[legislation.reforme_rg]\ndecalage_age_ouverture_droits = 12\n");
        CHECK(cli({"compare", ref.string(), missing.string()}, &err) == 2);
        CHECK(err.find("decalage_aod_effet_a_partir_du") != std::string::npos);
        for (const char* date : {"2021-07-01", "2020-01-01"}) {
            const auto bad = dir.write("b.toml", std::string{"extends = \"ref.toml\"\nname = \"b\"\n"
                                                             "[legislation.reforme_rg]\n"
                                                             "decalage_age_ouverture_droits = 12\n"
                                                             "decalage_aod_effet_a_partir_du = "} +
                                                     date + "\n");
            INFO(date);
            CHECK(cli({"compare", ref.string(), bad.string()}, &err) == 2);
            CHECK(err.find("decalage_aod_effet_a_partir_du") != std::string::npos);
        }
    }
}
