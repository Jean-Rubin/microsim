// microsim run (tâche 10) : déterminisme des sorties, --set équivalent à une
// surcouche, manifeste, dossiers d'exécution jamais écrasés, codes de retour.
//
// Niveau de déterminisme vérifié : octets identiques (réglages d'écriture
// épinglés, output/parquet.hpp), le plus fort des deux ; le contenu décodé est
// vérifié en plus par relecture.

#include "support/temp_dir.hpp"

#include "microsim/app/cli.hpp"
#include "microsim/app/run.hpp"
#include "microsim/output/parquet.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

namespace {

using namespace microsim;
using microsim::testing::read_bytes;
using microsim::testing::TempDir;
namespace fs = std::filesystem;

/// Petit scénario : 12 ménages, deux années simulées, deux réplications, panel complet.
std::string small_scenario() {
    return "name = \"petit\"\n"
           "[run]\nseed = 4242\nhouseholds = 12\nreplications = 2\nlast_year = 2021\n"
           "[legislation]\nbaremes = \"" MICROSIM_LEGISLATION_DIR "/baremes\"\n"
           "hypotheses_macro = \"" MICROSIM_PARAMS_DIR "/hypotheses_macro.csv\"\n"
           "fonction_publique = \"" MICROSIM_PARAMS_DIR "/fonction_publique.csv\"\n"
           "carriere_longue = \"" MICROSIM_PARAMS_DIR "/carriere_longue.csv\"\n"
           "duree_requise_avant_2023 = \"" MICROSIM_PARAMS_DIR "/duree_requise_avant_2023.csv\"\n"
           "cumul_emploi_retraite = \"" MICROSIM_PARAMS_DIR "/cumul_emploi_retraite.csv\"\n"
           "retraite_progressive = \"" MICROSIM_PARAMS_DIR "/retraite_progressive.csv\"\n"
           "taux_emploi = \"" MICROSIM_PARAMS_DIR "/taux_emploi.csv\"\n"
           "demographie = \"" MICROSIM_PARAMS_DIR "/demographie\"\n"
           "[alignment]\nsource = \"fictive\"\n"
           "[output]\npanel = [\"persons\", \"unions\", \"filiations\", \"episodes\", \"droits_rg\", "
           "\"droits_agirc_arrco\", \"pensions\", \"allocations\", \"reductions_cumul\", \"droits_cumul\"]\n";
}

/// Lignes de type droit_propre d'une table des pensions, en texte, sans leur rang.
std::vector<std::string> premieres_pensions(const output::TableData& t) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < t.rows(); ++i) {
        std::string ligne;
        bool premiere = false;
        for (const output::ColumnData& c : t.columns) {
            if (c.name == "id") {
                continue;
            }
            std::visit(
                [&](const auto& x) {
                    if constexpr (std::is_same_v<std::decay_t<decltype(x)>, output::DictData>) {
                        const std::string& texte = x.dictionary.at(static_cast<std::size_t>(x.codes.at(i)));
                        premiere = premiere || (c.name == "kind" && texte == "droit_propre");
                        ligne += texte;
                    } else {
                        ligne += c.valid.empty() || c.valid.at(i) != 0 ? std::to_string(x.v.at(i)) : "-";
                    }
                },
                c.values);
            ligne += ';';
        }
        if (premiere) {
            out.push_back(ligne);
        }
    }
    return out;
}

app::RunResult run_ok(const fs::path& scenario, const fs::path& out, int threads, std::vector<std::string> sets = {}) {
    std::ostringstream o;
    std::ostringstream e;
    app::RunResult r = app::run(app::RunRequest{scenario, std::move(sets), out, threads}, o, e);
    INFO(e.str());
    REQUIRE(r.code == app::ExitCode::Ok);
    return r;
}

/// Fichiers de sortie (chemins relatifs) d'un manifeste.
std::vector<std::string> output_paths(const toml::table& manifest) {
    std::vector<std::string> paths;
    const toml::array* outputs = manifest["outputs"].as_array();
    REQUIRE(outputs != nullptr);
    for (const auto& o : *outputs) {
        const std::optional<std::string> path = o.at_path("path").value<std::string>();
        REQUIRE(path.has_value());
        paths.push_back(*path);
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

/// Cibles d'un calage qu'une population de deux cents foyers peut tenir, au format de params/cibles/. Les
/// lignes de validation sont absurdes : si le calage les lisait, il échouerait.
std::string petites_cibles(const char* maries_hommes = "75000") {
    return std::string{"calage_population;part_maries;2019;homme;50;89;part;"} + maries_hommes +
           ";5000;test\n"
           "calage_population;part_maries;2019;femme;50;89;part;50000;5000;test\n"
           "calage_population;part_veufs;2019;homme;50;89;part;8000;4000;test\n"
           "calage_population;part_veufs;2019;femme;50;89;part;20000;4000;test\n"
           "validation;part_maries;2019;homme;50;88;part;99999;1;test\n"
           "calage_abc;part_veufs;2019;femme;50;88;part;99999;1;test\n";
}

std::string scenario_cale() {
    return "extends = \"petit.toml\"\nname = \"cale\"\n[run]\nhouseholds = 200\nlast_year = 2020\n"
           "[calage]\nmarges = [\"situation_conjugale\"]\n"
           "population = \"" MICROSIM_PARAMS_DIR "/cibles/population_insee.csv\"\nmoments = \"cibles.csv\"\n";
}

}  // namespace

TEST_CASE("run : deux exécutions, 1 et 4 threads, donnent les mêmes octets", "[fast][long][app]") {
    const TempDir dir;
    const auto scenario = dir.write("petit.toml", small_scenario());
    const auto out = dir.path() / "runs";
    const app::RunResult a = run_ok(scenario, out, 1);
    const app::RunResult b = run_ok(scenario, out, 4);

    // Jamais d'écrasement : la seconde exécution prend le suffixe -2.
    CHECK(a.run_dir.filename().string().starts_with("petit-"));
    CHECK(b.run_dir.filename().string() == a.run_dir.filename().string() + "-2");

    const std::vector<std::string> files = output_paths(a.manifest);
    REQUIRE(files == output_paths(b.manifest));
    CHECK(files.size() == 1 + 2 * 10 + 4 + 1);  // canonique, panel × réplications, 4 tables, pensions annuelles
    for (const std::string& f : files) {
        INFO(f);
        CHECK(read_bytes(a.run_dir / f) == read_bytes(b.run_dir / f));
    }
    // Le manifeste ne diffère que par les champs propres à l'exécution.
    CHECK(without_volatile(a.manifest) == without_volatile(b.manifest));
    // Et le manifeste écrit est celui renvoyé.
    CHECK(read_bytes(a.run_dir / "manifest.json") == app::manifest_json(a.manifest));

    // Contenu décodé : relecture, les deux réplications présentes, cohérence des comptes.
    auto agg = output::read_parquet(a.run_dir / "aggregates.parquet");
    REQUIRE(agg.has_value());
    const auto& t = agg->table;
    REQUIRE(t.columns.size() == 85);
    CHECK(t.columns[0].name == "scenario");
    CHECK(std::get<output::DictData>(t.columns[0].values).dictionary == std::vector<std::string>{"petit"});
    const auto& rep = std::get<output::Int32Data>(t.columns[1].values).v;
    CHECK(std::ranges::count(rep, 0) > 0);
    CHECK(std::ranges::count(rep, 1) > 0);
    const auto col = [&](std::string_view name) -> const std::vector<std::int64_t>& {
        const auto it = std::ranges::find_if(t.columns, [&](const auto& c) { return c.name == name; });
        REQUIRE(it != t.columns.end());
        return std::get<output::Int64Data>(it->values).v;
    };
    for (std::size_t i = 0; i < t.rows(); ++i) {
        CHECK(col("alive_start")[i] + col("births")[i] + col("arrivals")[i] == col("alive_end")[i] + col("deaths")[i]);
    }
    const auto meta = agg->metadata;
    CHECK(std::ranges::find(meta, std::pair<std::string, std::string>{"microsim.table", "aggregates"}) != meta.end());
}

TEST_CASE("run : population calée, mêmes octets avec 1 et 4 threads, calage.csv écrit", "[fast][long][app][calibration][omp]") {
    const TempDir dir;
    dir.write("petit.toml", small_scenario());
    dir.write("cibles.csv", petites_cibles());
    const auto cale = dir.write("cale.toml", scenario_cale());
    const std::vector<std::string> natif{"legislation.backend=\"native\""};
    const app::RunResult a = run_ok(cale, dir.path() / "runs", 1, natif);
    const app::RunResult b = run_ok(cale, dir.path() / "runs", 4, natif);
    const std::vector<std::string> files = output_paths(a.manifest);
    REQUIRE(files == output_paths(b.manifest));
    REQUIRE(std::ranges::count(files, "calage.csv") == 1);
    for (const std::string& f : files) {
        INFO(f);
        CHECK(read_bytes(a.run_dir / f) == read_bytes(b.run_dir / f));
    }
    // Quatre marges pour chacune des deux réplications, et l'en-tête.
    const std::string csv = read_bytes(a.run_dir / "calage.csv");
    CHECK(csv.starts_with("replication;marge;cible;tolerance;avant;poids;copies\n0;part_maries_hommes_50_89_ans;75;5;"));
    CHECK(std::ranges::count(csv, '\n') == 1 + 2 * 4);

    // Backend Catala : même calage, une réplication suffit.
    const app::RunResult catala = run_ok(cale, dir.path() / "catala", 4, {"run.replications=1"});
    CHECK(csv.starts_with(read_bytes(catala.run_dir / "calage.csv")));

    // Sans marge, ni calage ni fichier.
    const app::RunResult sans = run_ok(cale, dir.path() / "sans", 4, {"calage.marges=[]", "run.households=12", natif.front()});
    CHECK(std::ranges::count(output_paths(sans.manifest), "calage.csv") == 0);
}

TEST_CASE("run : un calage impossible ou des cibles illisibles arrêtent l'exécution", "[fast][long][app][calibration][omp]") {
    const TempDir dir;
    dir.write("petit.toml", small_scenario());
    const auto cale = dir.write("cale.toml", scenario_cale());
    const std::string out = (dir.path() / "runs").string();
    std::string err;
    SECTION("marge hors d'atteinte : erreur de simulation, marge nommée") {
        dir.write("cibles.csv", petites_cibles("99999"));
        CHECK(cli({"run", cale.string(), "--out", out, "--set", "run.households=30"}, &err) == 3);
        INFO(err);
        CHECK(err.find("part_maries_hommes_50_89_ans") != std::string::npos);
    }
    SECTION("fichier mal formé : erreur de scénario") {
        dir.write("cibles.csv", "calage_population;part_maries\n");
        CHECK(cli({"run", cale.string(), "--out", out}, &err) == 2);
        CHECK(err.find("cibles.csv") != std::string::npos);
    }
    SECTION("cible absente : erreur de scénario, cible nommée") {
        dir.write("cibles.csv", "calage_population;part_maries;2019;homme;50;89;part;75000;5000;test\n");
        CHECK(cli({"run", cale.string(), "--out", out}, &err) == 2);
        CHECK(err.find("part_maries") != std::string::npos);
    }
}

TEST_CASE("run : --set et surcouche équivalente donnent les mêmes sorties", "[fast][long][app]") {
    const TempDir dir;
    const auto base = dir.write("petit.toml", small_scenario());
    const auto overlay =
        dir.write("reforme.toml", "extends = \"petit.toml\"\n[run]\nreplications = 1\n"
                                  "[legislation.reforme_rg]\ndecalage_age_ouverture_droits = 8\n"
                                  "decalage_aod_effet_a_partir_du = 2021-01-01\n");
    const app::RunResult a = run_ok(overlay, dir.path() / "a", 2);
    const app::RunResult b = run_ok(base, dir.path() / "b", 2,
                                    {"run.replications=1", "legislation.reforme_rg.decalage_age_ouverture_droits=8",
                                     "legislation.reforme_rg.decalage_aod_effet_a_partir_du=2021-01-01"});
    CHECK(a.run_dir.filename() == b.run_dir.filename());  // même nom, même hash court
    const auto files = output_paths(a.manifest);
    REQUIRE(files == output_paths(b.manifest));
    for (const std::string& f : files) {
        INFO(f);
        CHECK(read_bytes(a.run_dir / f) == read_bytes(b.run_dir / f));
    }
    // Les --set sont inscrits dans le manifeste.
    const auto* sets = b.manifest["scenarios"][0]["sets"].as_array();
    REQUIRE(sets != nullptr);
    CHECK(sets->size() == 3);
    CHECK(a.manifest["scenarios"][0]["sha256"] == b.manifest["scenarios"][0]["sha256"]);
}

TEST_CASE("run : backend natif et backend Catala écrivent les mêmes tables", "[fast][long][app]") {
    // Décision de la tâche 12 (SPEC.md § 7.3) : le backend se choisit dans le
    // scénario et ne change aucun résultat. Les octets des fichiers diffèrent par
    // le hash du scénario (métadonnée de chaque fichier Parquet) : on compare le
    // contenu décodé, table par table. Réforme incluse, pour exercer les leviers.
    const TempDir dir;
    const auto base = dir.write("petit.toml", small_scenario());
    const std::vector<std::string> reforme{"legislation.reforme_rg.decalage_age_ouverture_droits=8",
                                           "legislation.reforme_rg.decalage_aod_effet_a_partir_du=2021-01-01"};
    std::vector<std::string> natif = reforme;
    natif.emplace_back("legislation.backend=\"native\"");
    const app::RunResult c = run_ok(base, dir.path() / "c", 2, reforme);
    const app::RunResult n = run_ok(base, dir.path() / "n", 2, natif);
    CHECK(c.manifest["scenarios"][0]["sha256"] != n.manifest["scenarios"][0]["sha256"]);
    const auto files = output_paths(c.manifest);
    REQUIRE(files == output_paths(n.manifest));
    std::size_t tables = 0;
    for (const std::string& f : files) {
        if (!f.ends_with(".parquet")) {
            continue;
        }
        INFO(f);
        auto tc = output::read_parquet(c.run_dir / f);
        auto tn = output::read_parquet(n.run_dir / f);
        REQUIRE(tc.has_value());
        REQUIRE(tn.has_value());
        CHECK(tc->table == tn->table);
        ++tables;
    }
    CHECK(tables == files.size() - 1);  // tout sauf la forme canonique
}

TEST_CASE("run : la réforme du cumul ne change que les réductions et ce que donne le cumul intégral", "[fast][long][app]") {
    // Beaucoup de reprises d'emploi, et des départs dès 2027. Date d'application lointaine :
    // anciennes règles pour tous.
    const TempDir dir;
    const auto base = dir.write("petit.toml", small_scenario());
    const std::vector<std::string> sets{"run.replications=1", "run.households=100", "run.last_year=2030",
                                        "legislation.backend=\"native\"",
                                        "engine.cumul_emploi.reprise_annual_rates=[0.9, 0.9, 0.9, 0.9]"};
    std::vector<std::string> reforme = sets;
    reforme.emplace_back("legislation.reforme_cumul.date_application=2100-01-01");
    const app::RunResult a = run_ok(base, dir.path() / "a", 2, sets);
    const app::RunResult b = run_ok(base, dir.path() / "b", 2, reforme);
    const auto files = output_paths(a.manifest);
    REQUIRE(files == output_paths(b.manifest));
    // Le cumul intégral vient plus tard sous les nouvelles règles (67 ans) que sous les anciennes : ses
    // droits, les nouvelles pensions et leurs sommes suivent. Rien d'autre.
    const std::set<std::string> attendues{"panel/reductions_cumul/rep-0000.parquet",
                                          "panel/droits_cumul/rep-0000.parquet",
                                          "panel/pensions/rep-0000.parquet",
                                          "panel/pensions_annual.parquet", "aggregates.parquet"};
    std::set<std::string> changees;
    for (const std::string& f : files) {
        if (!f.ends_with(".parquet")) {
            continue;
        }
        INFO(f);
        auto ta = output::read_parquet(a.run_dir / f);
        auto tb = output::read_parquet(b.run_dir / f);
        REQUIRE((ta.has_value() && tb.has_value()));
        if (ta->table != tb->table) {
            changees.insert(f);
        }
        if (f == "panel/pensions/rep-0000.parquet") {
            const auto premieres = premieres_pensions(ta->table);
            CHECK(premieres.size() > 20);
            CHECK(premieres == premieres_pensions(tb->table));
        }
    }
    CHECK(changees == attendues);
}

TEST_CASE("run : le manifeste contient tous les champs", "[fast][long][app]") {
    const TempDir dir;
    const auto scenario = dir.write("petit.toml", small_scenario());
    const app::RunResult r = run_ok(scenario, dir.path() / "runs", 3, {"run.replications=1"});
    const toml::table& m = r.manifest;
    const auto has = [&](std::string_view path) {
        INFO(path);
        CHECK(m.at_path(path).node() != nullptr);
    };
    for (const auto* p : {"format_version", "microsim_version", "status", "paired", "outputs",
                          // exécution : threads et horodatage
                          "run.directory", "run.started_at", "run.finished_at", "run.duration_seconds", "run.threads",
                          // scénario : hash du scénario résolu, chaîne, --set, entrées, graine
                          "scenarios[0].name", "scenarios[0].sha256", "scenarios[0].short_hash", "scenarios[0].chain",
                          "scenarios[0].sets", "scenarios[0].inputs", "scenarios[0].seed", "scenarios[0].replications",
                          "scenarios[0].households", "scenarios[0].persons_t0",
                          // code : commit git et modifications non commitées
                          "code.git_commit", "code.git_dirty", "code.git_diff_sha256",
                          // chaîne de compilation
                          "toolchain.compiler_id", "toolchain.compiler_version", "toolchain.build_type",
                          "toolchain.compile_options", "toolchain.catala", "toolchain.gmp", "toolchain.arrow",
                          "toolchain.tomlplusplus", "toolchain.libstdcxx", "toolchain.openmp"}) {
        has(p);
    }
    CHECK(m["status"] == "ok");
    CHECK(m["run"]["threads"] == 3);
    CHECK(m["scenarios"][0]["seed"] == 4242);
    CHECK(m["scenarios"][0]["sha256"].value_or(std::string{}).size() == 64);
    CHECK(m["toolchain"]["catala"] == "1.3.2");
    CHECK(m["toolchain"]["arrow"] == "26.0.1");
    CHECK(m["toolchain"]["compile_options"].value_or(std::string{}).find("-ffp-contract=off") != std::string::npos);
    CHECK(m["paired"].as_array()->empty());
    // Chaque sortie listée existe, avec son SHA-256.
    for (const std::string& f : output_paths(m)) {
        CHECK(fs::exists(r.run_dir / f));
    }
    CHECK(fs::exists(r.run_dir / "manifest.json"));
}

TEST_CASE("Parquet : aller-retour de tous les types, valeurs absentes comprises", "[fast][app]") {
    const TempDir dir;
    output::TableData t;
    t.columns.push_back({"i32", output::Int32Data{{1, -2, std::numeric_limits<std::int32_t>::max()}}, {}});
    t.columns.push_back({"i64", output::Int64Data{{std::numeric_limits<std::int64_t>::min(), 0, 7}}, {}});
    t.columns.push_back({"f64", output::Float64Data{{0.1, -0.0, 1e-300}}, {}});
    t.columns.push_back({"date", output::Date32Data{{-1, 0, 18'262}}, {1, 0, 1}});
    t.columns.push_back({"dict", output::DictData{{2, 0, 2}, {"a", "b", "c"}}, {}});
    const output::WriterSettings ws{scenario::Compression::Zstd, 2, {{"k", "v"}, {"a", "b"}}};
    REQUIRE(output::write_parquet(t, dir.path() / "t.parquet", ws).has_value());
    auto back = output::read_parquet(dir.path() / "t.parquet");
    REQUIRE(back.has_value());
    // Les valeurs masquées sont relues à zéro.
    output::TableData expected = t;
    std::get<output::Date32Data>(expected.columns[3].values).v[1] = 0;
    CHECK(back->table == expected);
    CHECK(std::signbit(std::get<output::Float64Data>(back->table.columns[2].values).v[1]));
    CHECK(back->metadata == ws.metadata);
    // Jamais d'écrasement.
    CHECK_FALSE(output::write_parquet(t, dir.path() / "t.parquet", ws).has_value());
}

TEST_CASE("Parquet : aller-retour d'une table sans ligne", "[fast][app]") {
    // Cas réel : journal d'alignement avec alignment.source = "none".
    const TempDir dir;
    output::TableData t;
    t.columns.push_back({"i32", output::Int32Data{}, {}});
    t.columns.push_back({"i64", output::Int64Data{}, {}});
    t.columns.push_back({"f64", output::Float64Data{}, {}});
    t.columns.push_back({"date", output::Date32Data{}, {}});
    t.columns.push_back({"dict", output::DictData{{}, {"a", "b"}}, {}});
    REQUIRE(output::write_parquet(t, dir.path() / "vide.parquet", {}).has_value());
    const auto back = output::read_parquet(dir.path() / "vide.parquet");
    REQUIRE(back.has_value());
    CHECK(back->table.rows() == 0);
    REQUIRE(back->table.columns.size() == t.columns.size());
    for (std::size_t i = 0; i < t.columns.size(); ++i) {
        CHECK(back->table.columns[i].name == t.columns[i].name);
        CHECK(back->table.columns[i].values.index() == t.columns[i].values.index());
    }
}

TEST_CASE("microsim : codes de retour distincts", "[fast][long][app]") {
    const TempDir dir;
    const auto good = dir.write("petit.toml", small_scenario());
    const std::string out = (dir.path() / "runs").string();

    CHECK(cli({}) == 1);
    CHECK(cli({"run"}) == 1);
    CHECK(cli({"run", good.string(), "--threads", "0"}) == 1);
    CHECK(cli({"inconnue"}) == 1);
    CHECK(cli({"--version"}) == 0);

    // Erreur de scénario : clé inconnue, fichier d'entrée absent.
    std::string err;
    CHECK(cli({"run", good.string(), "--out", out, "--set", "run.sed=1"}, &err) == 2);
    CHECK(err.find("run.sed") != std::string::npos);
    CHECK(cli({"run", good.string(), "--out", out, "--set", "legislation.baremes=\"/nexiste/pas\""}) == 2);
    CHECK(cli({"resolve", good.string(), "--set", "run.sed=1"}) == 2);
    CHECK_FALSE(fs::exists(out));  // rien d'écrit avant la simulation

    // Erreur de simulation : cible d'alignement impossible, contrôle « fail ».
    const auto targets = dir.write("cibles.csv", "2020;deces;homme;0;120;compte;1000000;test\n");
    CHECK(cli({"run", good.string(), "--out", out, "--set", "alignment.source=\"file\"", "--set",
               "alignment.file=\"" + targets.string() + "\"", "--set", "checks.alignment=\"fail\""},
              &err) == 3);
    CHECK(err.find("alignement") != std::string::npos);

    // Erreur d'écriture : --out est un fichier.
    const auto file = dir.write("fichier", "x");
    CHECK(cli({"run", good.string(), "--out", file.string()}) == 4);
}
