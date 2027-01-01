// microsim compare (tâche 11) : contrôle des deux scénarios (code 2),
// déterminisme des sorties à 1 et 4 threads, manifeste et tables appariées.
// Les propriétés des écarts eux-mêmes (non-concernés identiques, début de la
// divergence…) sont testées sur les populations dans tests/output/test_paired.cpp.

#include "support/temp_dir.hpp"

#include "microsim/app/cli.hpp"
#include "microsim/app/compare.hpp"
#include "microsim/app/run.hpp"
#include "microsim/output/parquet.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

namespace {

using namespace microsim;
using microsim::testing::read_bytes;
using microsim::testing::TempDir;
namespace fs = std::filesystem;

/// Petite référence : 200 ménages (fichier sous la seconde en dev), 2020 à 2022.
/// La réforme (AOD + 12 mois pour les natifs de 1958 et après, à compter du
/// 1/1/2021) touche les départs de 2021 et 2022 : la paire a des personnes qui
/// divergent.
std::string small_reference() {
    return "name = \"ref\"\n"
           "[run]\nseed = 4242\nhouseholds = 200\nreplications = 2\nlast_year = 2022\n"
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

/// Table Parquet d'une exécution, lue par nom de colonne.
class Lue {
public:
    explicit Lue(const fs::path& chemin) : chemin_{chemin.string()} {
        INFO(chemin_);
        auto r = output::read_parquet(chemin);
        REQUIRE(r.has_value());
        t_ = std::move(r->table);
        REQUIRE(t_.rows() > 0);
    }

    [[nodiscard]] std::size_t lignes() const { return t_.rows(); }
    [[nodiscard]] const output::ColumnData& colonne(const std::string& nom) const {
        INFO(chemin_ << ", " << nom);
        const auto c = std::ranges::find(t_.columns, nom, &output::ColumnData::name);
        REQUIRE(c != t_.columns.end());
        return *c;
    }
    [[nodiscard]] std::optional<std::int64_t> entier(const std::string& nom, std::size_t i) const {
        const output::ColumnData& c = colonne(nom);
        if (!c.valid.empty() && c.valid[i] == 0) {
            return std::nullopt;
        }
        if (const auto* v = std::get_if<output::Int32Data>(&c.values)) {
            return v->v[i];
        }
        if (const auto* v = std::get_if<output::Date32Data>(&c.values)) {
            return v->v[i];
        }
        return std::get<output::Int64Data>(c.values).v[i];
    }
    [[nodiscard]] double reel(const std::string& nom, std::size_t i) const {
        return std::get<output::Float64Data>(colonne(nom).values).v[i];
    }
    /// Modalité ; vide si la valeur est absente.
    [[nodiscard]] std::string texte(const std::string& nom, std::size_t i) const {
        const output::ColumnData& c = colonne(nom);
        const auto& d = std::get<output::DictData>(c.values);
        return !c.valid.empty() && c.valid[i] == 0 ? "" : d.dictionary.at(static_cast<std::size_t>(d.codes[i]));
    }

private:
    std::string chemin_;
    output::TableData t_;
};

/// Ce qui change dans une comparaison, d'après paired/individuals.parquet.
struct EffectifsDuChamp {
    std::size_t concernes = 0;
    std::size_t changes = 0;
    std::size_t hors_champ = 0;             ///< changés, ni concernés ni liés
    std::size_t departs = 0;                ///< dates de départ différentes
    std::size_t departs_non_concernes = 0;
    std::optional<std::int64_t> premier_depart;  ///< plus ancienne des dates qui diffèrent, en jours

    explicit EffectifsDuChamp(const fs::path& run_dir) {
        const Lue t{run_dir / "paired" / "individuals.parquet"};
        for (std::size_t i = 0; i < t.lignes(); ++i) {
            const bool concerne = t.entier("concerned", i) != 0;
            const bool change = t.texte("divergence_kind", i) != "none";
            concernes += concerne ? 1U : 0U;
            changes += change ? 1U : 0U;
            hors_champ += change && !concerne && t.entier("linked", i) == 0 ? 1U : 0U;
            const auto a = t.entier("departure_ref", i);
            const auto b = t.entier("departure_reforme", i);
            if (a == b) {
                continue;
            }
            ++departs;
            departs_non_concernes += concerne ? 0U : 1U;
            for (const auto& d : {a, b}) {
                if (d) {
                    premier_depart = std::min(premier_depart.value_or(*d), *d);
                }
            }
        }
    }
};

std::int64_t integer(const toml::table& m, std::string_view path) {
    const auto v = m.at_path(path).value<std::int64_t>();
    REQUIRE(v.has_value());
    return *v;
}

}  // namespace

TEST_CASE("compare : un levier sans date vaut dès les départs de T0", "[fast][long][app][carriere_longue][omp]") {
    // Trois trimestres validés au plus par année, sans date d'effet, ferment des départs pour
    // carrière longue de T0, que le rejeu a planifiés avec le droit en vigueur. Le scénario réformé
    // les replanifie avec sa loi avant de simuler. Sinon, leur liquidation serait refusée (droit
    // non ouvert) et la simulation s'arrêterait.
    // (Pas d'audit annuel ici : il recalcule avec la loi réformée des pensions que le rejeu a
    // liquidées avec le droit en vigueur.)
    const TempDir dir;
    const auto ref = dir.write("ref.toml", small_reference());
    const auto reform = dir.write("trimestres.toml",
                                  "extends = \"ref.toml\"\nname = \"trimestres\"\n"
                                  "[legislation.reforme_rg]\ntrimestres_max_par_annee = 3\n");
    const app::RunResult r = compare_ok(ref, reform, dir.path() / "runs", 4);
    // Des départs de T0 reculent : ils ne coïncident plus avec ceux de la référence.
    CHECK(integer(r.manifest, "paired[0].diagnostics.at_reference_departure") > 0);

    // Même loi, seule : `run` la replanifie aussi.
    std::ostringstream o;
    std::ostringstream e;
    const app::RunResult seul = app::run(app::RunRequest{reform, {}, dir.path() / "runs", 4}, o, e);
    INFO(e.str());
    CHECK(seul.code == app::ExitCode::Ok);
}

TEST_CASE("compare : un levier de durée daté passe l'audit annuel", "[fast][long][app][audit][omp]") {
    // L'audit recalcule avec la loi réformée toutes les pensions, y compris celles que le rejeu a
    // liquidées avec le droit en vigueur : la date les met hors du champ du levier.
    const TempDir dir;
    const auto ref = dir.write("ref.toml", small_reference() + "[checks]\naudit = \"yearly\"\n");
    const auto reform = dir.write("duree.toml",
                                  "extends = \"ref.toml\"\nname = \"duree\"\n"
                                  "[legislation.reforme_rg]\ndecalage_duree_requise = 8\n"
                                  "decalage_duree_effet_a_partir_du = 2021-01-01\n");
    const app::RunResult r = compare_ok(ref, reform, dir.path() / "runs", 4);
    CHECK(integer(r.manifest, "paired[0].diagnostics.legislation_only") > 0);
}

TEST_CASE("compare : 1 et 4 threads donnent les mêmes octets ; manifeste et tables appariées", "[fast][long][app][omp]") {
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
                                           "pension_liq", "aa_pension_cumul", "sre_pension_cumul",
                                           "cnracl_pension_cumul", "rafp_pension_cumul", "total_pension_liq"};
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

TEST_CASE("compare : population calée, la même dans les deux scénarios et sans la réforme", "[fast][long][app][calibration][omp]") {
    const TempDir dir;
    dir.write("cibles.csv", "calage_population;part_maries;2019;homme;50;89;part;75000;5000;test\n"
                            "calage_population;part_maries;2019;femme;50;89;part;50000;5000;test\n"
                            "calage_population;part_veufs;2019;homme;50;89;part;8000;4000;test\n"
                            "calage_population;part_veufs;2019;femme;50;89;part;20000;4000;test\n");
    // Backend natif : l'égalité des deux backends est vérifiée ailleurs.
    std::string base = small_reference();
    base.replace(base.find("[legislation]\n"), 14, "[legislation]\nbackend = \"native\"\n");
    base.replace(base.find("replications = 2\nlast_year = 2022"), 33, "replications = 1\nlast_year = 2021");
    const auto ref = dir.write("ref.toml", base +
                                               "[calage]\nmarges = [\"situation_conjugale\"]\nmoments = \"cibles.csv\"\n"
                                               "population = \"" MICROSIM_PARAMS_DIR "/cibles/population_insee.csv\"\n");
    // Un levier sans date change les départs dès T0 : si le calage lisait quoi que ce soit de la réforme, la
    // population de départ en dépendrait.
    const auto reform = dir.write("aod.toml", small_reform());
    const auto trimestres = dir.write("trimestres.toml", "extends = \"ref.toml\"\nname = \"trimestres\"\n"
                                                         "[legislation.reforme_rg]\ntrimestres_max_par_annee = 3\n");
    const app::RunResult a = compare_ok(ref, reform, dir.path() / "a", 1);
    const app::RunResult b = compare_ok(ref, reform, dir.path() / "b", 4);
    const app::RunResult c = compare_ok(ref, trimestres, dir.path() / "c", 4);
    const std::vector<std::string> files = output_paths(a.manifest);
    REQUIRE(std::ranges::count(files, "calage.csv") == 1);
    for (const std::string& f : files) {
        INFO(f);
        CHECK(read_bytes(a.run_dir / f) == read_bytes(b.run_dir / f));
    }
    CHECK(read_bytes(a.run_dir / "calage.csv") == read_bytes(c.run_dir / "calage.csv"));
    for (const app::RunResult* r : {&a, &c}) {
        CHECK(integer(r->manifest, "scenarios[0].persons_t0[0]") == integer(r->manifest, "scenarios[1].persons_t0[0]"));
    }
    // Les clés du calage sont communes aux deux scénarios.
    const auto autre = dir.write("autre.toml", small_reform("[calage]\nrapport_max = 9.0\n"));
    std::string err;
    CHECK(cli({"compare", ref.string(), autre.string()}, &err) == 2);
    CHECK(err.find("calage.rapport_max") != std::string::npos);
}

TEST_CASE("compare : aucun écart hors du champ dans une population calée, cinq réformes et trois modules",
          "[slow][full_size][app][calibration][paired][omp][valeur_option]") {
    // Les scénarios du dépôt, repris de scenarios/base-calee.toml au lieu de reference.toml : les quatre
    // marges du calage demandent au moins 2 000 foyers, d'où [full_size].
    const TempDir dir;
    const fs::path scenarios = fs::path{MICROSIM_PARAMS_DIR}.parent_path() / "scenarios";
    const fs::path ref = scenarios / "base-calee.toml";
    const std::array<std::string, 5> reformes{"aod_plus_1an", "reversion_sans_plafond", "mico_releve",
                                              "fp_traitement_reference", "cumul_anciennes_regles"};
    for (const std::string& nom : reformes) {
        std::string texte = read_bytes(scenarios / (nom + ".toml"));
        const std::string parent = "extends = \"reference.toml\"";
        const auto i = texte.find(parent);
        REQUIRE(i != std::string::npos);
        dir.write(nom + ".toml", texte.replace(i, parent.size(), "extends = \"" + ref.string() + "\""));
    }
    const std::array<std::vector<std::string>, 4> modules{
        {{"departure.module=\"taux_plein\""},
         {"departure.module=\"hasard_cale\""},
         {"departure.module=\"valeur_option\""},
         {"departure.module=\"valeur_option\"", "legislation.date_annonce=2025-07-01"}}};
    for (std::size_t m = 0; m < modules.size(); ++m) {
        for (const std::string& nom : reformes) {
            INFO(nom << ", " << modules[m].front() << (modules[m].size() > 1 ? ", annoncée" : ""));
            std::vector<std::string> cles{"run.households=2000", "run.last_year=2045", "run.replications=1",
                                          "legislation.backend=\"native\""};
            cles.insert(cles.end(), modules[m].begin(), modules[m].end());
            std::ostringstream o;
            std::ostringstream e;
            const app::RunResult r = app::compare(
                app::CompareRequest{ref, dir.path() / (nom + ".toml"), cles, dir.path() / std::to_string(m) / nom, 4}, o, e);
            INFO(e.str());
            REQUIRE(r.code == app::ExitCode::Ok);
            REQUIRE(fs::exists(r.run_dir / "calage.csv"));
            const EffectifsDuChamp n{r.run_dir};
            CHECK(n.changes > 0);
            CHECK(n.hors_champ == 0);
            CHECK(n.departs_non_concernes == 0);
        }
    }
}

TEST_CASE("compare : champ d'une réforme de montant sous ValeurOption, avec et sans annonce",
          "[fast][long][app][paired][omp][valeur_option]") {
    // Le traitement de référence des pensions d'après 2026 change des départs avant 2025 si la réforme est
    // connue depuis toujours, à compter de 2025 si elle est annoncée en 2024.
    const TempDir dir;
    const auto ref = dir.write("ref.toml", small_reference());
    const auto reform = dir.write("fp.toml", "extends = \"ref.toml\"\nname = \"fp\"\n[legislation.reforme_fp]\n"
                                             "effet_a_partir_du = 2026-01-01\nannees_traitement_reference = 40\n");
    std::vector<std::string> cles{"run.households=1500", "run.last_year=2027", "run.replications=1",
                                  "legislation.backend=\"native\"", "departure.module=\"valeur_option\"",
                                  "departure.valeur.escompte=0.03"};  // assez patients pour regarder loin
    std::array<std::optional<std::int64_t>, 2> premier;
    std::array<std::size_t, 2> concernes{};
    for (std::size_t k = 0; k < 2; ++k) {
        if (k == 1) {
            cles.emplace_back("legislation.date_annonce=2024-07-01");
        }
        std::ostringstream o;
        std::ostringstream e;
        const app::RunResult r =
            app::compare(app::CompareRequest{ref, reform, cles, dir.path() / std::to_string(k), 4}, o, e);
        INFO(e.str() << o.str());
        REQUIRE(r.code == app::ExitCode::Ok);
        const EffectifsDuChamp n{r.run_dir};
        CHECK(n.hors_champ == 0);
        CHECK(n.departs_non_concernes == 0);
        CHECK(n.departs > 0);
        CHECK(o.str().find("changent hors du champ : 0\n") != std::string::npos);
        premier[k] = n.premier_depart;
        concernes[k] = n.concernes;
    }
    const auto jour = [](int y) { return std::chrono::sys_days{std::chrono::year{y} / 1 / 1}.time_since_epoch().count(); };
    CHECK(premier[0] < jour(2025));
    CHECK(premier[1] >= jour(2025));
    // Qui part entre 2020 et 2024 n'est concerné que si la réforme est connue depuis toujours.
    CHECK(concernes[1] < concernes[0]);
}

TEST_CASE("compare : la somme des régimes égale le total dans tous les tableaux", "[fast][long][app][paired][omp]") {
    const TempDir dir;
    const auto ref = dir.write("ref.toml", small_reference());
    const auto reform = dir.write("aod.toml", small_reform());
    // Un seul thread : aucune équipe OpenMP, le test tourne aussi sous TSan avec GCC.
    std::ostringstream o;
    std::ostringstream e;
    const app::RunResult r = app::compare(
        app::CompareRequest{ref, reform,
                            {"run.last_year=2030", "legislation.backend=\"native\"", "output.panel=[\"pensions\"]",
                             "departure.progressive.propension=[0.3, 0.3]"},
                            dir.path() / "runs", 1},
        o, e);
    INFO(e.str());
    REQUIRE(r.code == app::ExitCode::Ok);
    // Écrits ici en toutes lettres : un régime oublié dans le modèle ne l'est pas dans le test.
    const std::array<std::string, 5> regimes{"rg", "agirc_arrco", "sre", "cnracl", "rafp"};
    const std::array<std::string, 5> prefixes{"", "aa_", "sre_", "cnracl_", "rafp_"};

    // aggregates : par ligne, puis contre pensions_annual, pension par pension.
    const Lue agg{r.run_dir / "aggregates.parquet"};
    using Annee = std::tuple<std::string, std::int64_t, std::int64_t>;  // scénario, réplication, année
    std::map<std::pair<Annee, std::string>, std::int64_t> par_annee;    // colonne → somme
    std::map<std::string, std::int64_t> servis;
    for (std::size_t i = 0; i < agg.lignes(); ++i) {
        const Annee a{agg.texte("scenario", i), *agg.entier("replication", i), *agg.entier("year", i)};
        for (const std::string type : {"pension", "reversion"}) {
            std::int64_t somme = 0;
            for (std::size_t k = 0; k < prefixes.size(); ++k) {
                std::string colonne = prefixes[k] + type;
                if (regimes[k] == "rafp") {
                    colonne = type == "pension" ? "rafp_rente" : "rafp_reversion_rente";
                }
                colonne += "_monthly_sum";
                const std::int64_t v = *agg.entier(colonne, i);
                somme += v;
                servis[colonne] += v;
                par_annee[{a, regimes[k] + "/" + type}] += v;
            }
            CHECK(*agg.entier("total_" + type + "_monthly_sum", i) == somme);
        }
        par_annee[{a, "retraites"}] += *agg.entier("retraites", i);
        par_annee[{a, "polypensionnes"}] += *agg.entier("polypensionnes", i);
    }
    // Chaque régime a servi quelque chose, sauf peut-être une réversion publique, rare ici.
    for (const std::string colonne : {"pension_monthly_sum", "aa_pension_monthly_sum", "sre_pension_monthly_sum",
                                      "cnracl_pension_monthly_sum", "rafp_rente_monthly_sum", "reversion_monthly_sum",
                                      "aa_reversion_monthly_sum"}) {
        INFO(colonne);
        CHECK(servis[colonne] > 0);
    }
    CHECK(servis["sre_reversion_monthly_sum"] + servis["cnracl_reversion_monthly_sum"] > 0);

    const Lue annuel{r.run_dir / "panel/pensions_annual.parquet"};
    std::map<std::pair<Annee, std::string>, std::int64_t> attendu;
    std::map<std::pair<Annee, std::int64_t>, std::set<std::string>> propres;  // régimes de chaque personne
    std::size_t nouvelles = 0;
    std::size_t progressives = 0;
    for (std::size_t i = 0; i < annuel.lignes(); ++i) {
        const Annee a{annuel.texte("scenario", i), *annuel.entier("replication", i), *annuel.entier("year", i)};
        const std::string type = annuel.texte("kind", i);
        const bool premiere = type == "droit_propre";
        const bool propre = premiere || type == "nouvelle_pension" || type == "retraite_progressive";
        attendu[{a, annuel.texte("regime", i) + (propre ? "/pension" : "/reversion")}] +=
            *annuel.entier("monthly_amount", i);
        nouvelles += type == "nouvelle_pension" || type == "reversion_nouvelle" ? 1U : 0U;
        progressives += type == "retraite_progressive" ? 1U : 0U;
        // Une nouvelle pension ou une retraite progressive entre dans les montants, pas dans les effectifs.
        if (premiere) {
            propres[{a, *annuel.entier("person_id", i)}].insert(annuel.texte("regime", i));
        }
    }
    for (const auto& [cle, de] : propres) {
        ++attendu[{cle.first, "retraites"}];
        const bool publique = de.contains("sre") || de.contains("cnracl");
        attendu[{cle.first, "polypensionnes"}] += de.contains("rg") && publique ? 1 : 0;
    }
    std::erase_if(attendu, [](const auto& x) { return x.second == 0; });
    std::erase_if(par_annee, [](const auto& x) { return x.second == 0; });
    CHECK((attendu == par_annee));
    CHECK(nouvelles > 0);
    CHECK(progressives > 0);

    // paired/individuals, puis paired/aggregates : mêmes sommes, et l'un est la somme de l'autre.
    const Lue ind{r.run_dir / "paired/individuals.parquet"};
    const Lue cellules{r.run_dir / "paired/aggregates.parquet"};
    std::map<std::string, std::int64_t> par_personne;
    std::map<std::pair<std::int64_t, std::int64_t>, std::map<std::string, std::int64_t>> par_generation;
    for (std::size_t i = 0; i < ind.lignes(); ++i) {
        INFO("ligne " << i);
        for (const std::string scenario : {"_ref", "_reforme"}) {
            std::int64_t cumul = *ind.entier("aspa_cumul" + scenario, i);
            std::optional<std::int64_t> liquidation;
            for (const std::string& p : prefixes) {
                cumul += *ind.entier(p + "pension_cumul" + scenario, i) + *ind.entier(p + "reversion_cumul" + scenario, i);
                if (const auto l = ind.entier(p + "pension_liq" + scenario, i)) {
                    liquidation = liquidation.value_or(0) + *l;
                }
            }
            CHECK(*ind.entier("total_cumul" + scenario, i) == cumul);
            for (const std::string retenue : {"reduction_base", "reduction_complementaire", "suspension"}) {
                const std::int64_t v = *ind.entier(retenue + "_cumul" + scenario, i);
                CHECK(v >= 0);
                cumul -= v;
            }
            CHECK(*ind.entier("total_servi_cumul" + scenario, i) == cumul);
            CHECK(ind.entier("total_pension_liq" + scenario, i) == liquidation);
        }
        for (const std::string total : {"total_cumul", "total_servi_cumul"}) {
            CHECK(*ind.entier("delta_" + total, i) ==
                  *ind.entier(total + "_reforme", i) - *ind.entier(total + "_ref", i));
        }
        auto& generation = par_generation[{*ind.entier("replication", i), *ind.entier("generation", i)}];
        ++generation["persons"];
        for (const std::string scenario : {"_ref", "_reforme"}) {
            for (const std::string& p : prefixes) {
                for (const char* type : {"pension_cumul", "reversion_cumul", "pension_liq"}) {
                    par_personne[p + type + scenario] += ind.entier(p + type + scenario, i).value_or(0);
                }
            }
            for (const char* nom : {"aspa_cumul", "total_cumul", "total_pension_liq", "rafp_capital_cumul",
                                    "reduction_base_cumul", "reduction_complementaire_cumul", "suspension_cumul",
                                    "total_servi_cumul"}) {
                par_personne[nom + scenario] += ind.entier(nom + scenario, i).value_or(0);
            }
            generation["total_cumul" + scenario] += *ind.entier("total_cumul" + scenario, i);
            generation["with_pension" + scenario] += ind.entier("total_pension_liq" + scenario, i) ? 1 : 0;
            generation["total_pension_liq" + scenario] += ind.entier("total_pension_liq" + scenario, i).value_or(0);
        }
    }
    CHECK(par_personne["rafp_capital_cumul_ref"] > 0);  // et dans aucun total
    for (const char* retenue : {"reduction_base_cumul_ref", "reduction_complementaire_cumul_ref"}) {
        INFO(retenue);
        CHECK(par_personne[retenue] > 0);
    }
    std::map<std::string, std::int64_t> par_cellule;
    for (std::size_t i = 0; i < cellules.lignes(); ++i) {
        for (const std::string scenario : {"_ref", "_reforme"}) {
            std::int64_t cumul = *cellules.entier("sum_aspa_cumul" + scenario, i);
            std::int64_t liquidation = 0;
            for (const std::string& p : prefixes) {
                cumul += *cellules.entier("sum_" + p + "pension_cumul" + scenario, i) +
                         *cellules.entier("sum_" + p + "reversion_cumul" + scenario, i);
                liquidation += *cellules.entier("sum_" + p + "pension_liq" + scenario, i);
            }
            CHECK(*cellules.entier("sum_total_cumul" + scenario, i) == cumul);
            for (const std::string retenue : {"reduction_base", "reduction_complementaire", "suspension"}) {
                cumul -= *cellules.entier("sum_" + retenue + "_cumul" + scenario, i);
            }
            CHECK(*cellules.entier("sum_total_servi_cumul" + scenario, i) == cumul);
            CHECK(*cellules.entier("sum_total_pension_liq" + scenario, i) == liquidation);
        }
        for (const auto& [nom, somme] : par_personne) {
            par_cellule[nom] += *cellules.entier("sum_" + nom, i);
        }
    }
    CHECK(par_cellule == par_personne);

    // paired/by_generation : moyennes par tête, donc additives elles aussi, à l'arrondi des
    // flottants près. La pension à la liquidation, conditionnelle, ne l'est pas : on la refait.
    const Lue gen{r.run_dir / "paired/by_generation.parquet"};
    std::map<std::pair<std::int64_t, std::string>, std::map<std::string, std::array<double, 3>>> moyennes;
    for (std::size_t i = 0; i < gen.lignes(); ++i) {
        moyennes[{*gen.entier("generation", i), gen.texte("sex", i)}][gen.texte("indicator", i)] = {
            gen.reel("mean_ref", i), gen.reel("mean_reforme", i), gen.reel("mean_delta", i)};
    }
    const auto proche = [](double x, double y) { return std::abs(x - y) <= 1e-9 * std::max(1.0, std::abs(y)); };
    std::size_t liquidations = 0;
    for (auto& [cle, m] : moyennes) {
        INFO("génération " << cle.first << ", " << (cle.second.empty() ? "ensemble" : cle.second));
        for (std::size_t s = 0; s < 3; ++s) {
            double somme = m.at("aspa_cumul")[s];
            double ampleur = std::abs(somme);
            for (const std::string& p : prefixes) {
                for (const char* type : {"pension_cumul", "reversion_cumul"}) {
                    somme += m.at(p + type)[s];
                    ampleur += std::abs(m.at(p + type)[s]);
                }
            }
            CHECK(std::abs(m.at("total_cumul")[s] - somme) <= 1e-9 * std::max(1.0, ampleur));
            for (const char* retenue : {"reduction_base_cumul", "reduction_complementaire_cumul", "suspension_cumul"}) {
                somme -= m.at(retenue)[s];
            }
            CHECK(std::abs(m.at("total_servi_cumul")[s] - somme) <= 1e-9 * std::max(1.0, ampleur));
        }
        const auto rep = [&](std::int64_t k) { return par_generation.find({k, cle.first}); };
        if (!cle.second.empty() || rep(0) == par_generation.end() || rep(1) == par_generation.end()) {
            continue;
        }
        auto& r0 = rep(0)->second;
        auto& r1 = rep(1)->second;
        const auto moyenne = [&](const std::string& nom, const std::string& effectif) {
            return (static_cast<double>(r0[nom]) / static_cast<double>(r0[effectif]) +
                    static_cast<double>(r1[nom]) / static_cast<double>(r1[effectif])) / 2.0;
        };
        CHECK(proche(m.at("total_cumul")[0], moyenne("total_cumul_ref", "persons")));
        if (r0["with_pension_ref"] > 0 && r1["with_pension_ref"] > 0 && r0["with_pension_reforme"] > 0 &&
            r1["with_pension_reforme"] > 0) {
            ++liquidations;
            CHECK(proche(m.at("total_pension_liq")[0], moyenne("total_pension_liq_ref", "with_pension_ref")));
            CHECK(proche(m.at("total_pension_liq")[1], moyenne("total_pension_liq_reforme", "with_pension_reforme")));
        }
    }
    CHECK(liquidations > 0);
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
                            {"run.households=150", "run.replications=2", "run.last_year=2040"}, dir.path() / "runs", 4},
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
                            {"run.households=150", "run.last_year=2045"}, dir.path() / "runs", 4},
        o, e);
    INFO(e.str());
    REQUIRE(r.code == app::ExitCode::Ok);
    CHECK(integer(r.manifest, "paired[0].diagnostics.other") == 0);
    CHECK(integer(r.manifest, "paired[0].diagnostics.at_reference_departure") == 0);
    CHECK(integer(r.manifest, "paired[0].diagnostics.legislation_only") > 0);
}

TEST_CASE("compare : scénario « traitement de référence » livré, départs inchangés", "[fast][long][app][paired][omp][fp]") {
    // Les deux backends donnent les mêmes diagnostics. Aucune personne visée par la réforme
    // n'est absente du champ : hors concernés et liés, tous les écarts sont nuls.
    const TempDir dir;
    const fs::path scenarios = fs::path{MICROSIM_TESTS_DIR}.parent_path() / "scenarios";
    for (const std::string backend : {"catala", "native"}) {
        CAPTURE(backend);
        std::ostringstream o;
        std::ostringstream e;
        const app::RunResult r = app::compare(
            app::CompareRequest{scenarios / "reference.toml", scenarios / "fp_traitement_reference.toml",
                                {"run.households=200", "run.last_year=2032", "legislation.backend=\"" + backend + "\""},
                                dir.path() / backend, 4},
            o, e);
        INFO(e.str());
        REQUIRE(r.code == app::ExitCode::Ok);
        CHECK(integer(r.manifest, "paired[0].diagnostics.other") == 0);
        CHECK(integer(r.manifest, "paired[0].diagnostics.at_reference_departure") == 0);
        CHECK(integer(r.manifest, "paired[0].diagnostics.legislation_only") > 0);

        const auto ind = output::read_parquet(r.run_dir / "paired/individuals.parquet");
        REQUIRE(ind.has_value());
        const auto column = [&](std::string_view name) -> const output::ColumnData& {
            const auto it = std::ranges::find_if(ind->table.columns, [&](const auto& c) { return c.name == name; });
            REQUIRE(it != ind->table.columns.end());
            return *it;
        };
        const auto& concerned = std::get<output::Int32Data>(column("concerned").values).v;
        const auto& linked = std::get<output::Int32Data>(column("linked").values).v;
        const auto& sre = std::get<output::Int64Data>(column("delta_sre_pension_cumul").values).v;
        const auto& cnracl = std::get<output::Int64Data>(column("delta_cnracl_pension_cumul").values).v;
        const auto& total = std::get<output::Int64Data>(column("delta_total_cumul").values).v;
        std::size_t vises = 0;
        std::size_t changes = 0;
        for (std::size_t i = 0; i < ind->table.rows(); ++i) {
            CHECK((concerned[i] == 1 || (sre[i] == 0 && cnracl[i] == 0)));
            CHECK((concerned[i] == 1 || linked[i] == 1 || total[i] == 0));
            vises += concerned[i] == 1 ? 1U : 0U;
            changes += sre[i] != 0 || cnracl[i] != 0 ? 1U : 0U;
        }
        CHECK(vises > 0);
        CHECK(vises < ind->table.rows());
        CHECK(changes > 0);
    }
}

TEST_CASE("compare : scénario « anciennes règles du cumul » livré, dans les deux sens",
          "[fast][long][app][paired][omp][cumul]") {
    // La réforme et son inverse visent les mêmes personnes, pour des écarts opposés. Le gain net
    // déduit les retenues du cumul, que le total dû ne compte pas.
    const TempDir dir;
    const fs::path scenarios = fs::path{MICROSIM_TESTS_DIR}.parent_path() / "scenarios";
    const auto comparer = [&](const std::string& reference, const std::string& reforme) {
        std::ostringstream o;
        std::ostringstream e;
        const app::RunResult r = app::compare(
            app::CompareRequest{scenarios / reference, scenarios / reforme,
                                {"run.households=120", "run.last_year=2035", "legislation.backend=\"native\"",
                                 "checks.audit=\"yearly\"", "output.panel=[\"reductions_cumul\"]",
                                 "engine.cumul_emploi.reprise_annual_rates=[0.8, 0.8, 0.8, 0.8]"},
                                dir.path() / reforme, 4},
            o, e);
        INFO(e.str());
        REQUIRE(r.code == app::ExitCode::Ok);
        CHECK(integer(r.manifest, "paired[0].diagnostics.other") == 0);
        CHECK(integer(r.manifest, "paired[0].diagnostics.at_reference_departure") == 0);
        CHECK(integer(r.manifest, "paired[0].diagnostics.legislation_only") > 0);
        return std::pair{Lue{r.run_dir / "paired/individuals.parquet"},
                         Lue{r.run_dir / "panel/reductions_cumul/rep-0000.parquet"}};
    };
    const auto [aller, lignes] = comparer("reference.toml", "cumul_anciennes_regles.toml");
    const Lue retour = comparer("cumul_anciennes_regles.toml", "reference.toml").first;
    // Personnes à qui le panel de la référence donne une retenue de chaque sorte, années rejouées
    // exclues : les cumuls commencent en 2020.
    const std::array<std::pair<std::string, std::string>, 3> sortes{
        std::pair{"reduction_base", "reduction_base_cumul_ref"},
        std::pair{"reduction_complementaire", "reduction_complementaire_cumul_ref"},
        std::pair{"suspension_base", "suspension_cumul_ref"}};
    std::array<std::set<std::int64_t>, 3> attendues;
    for (std::size_t i = 0; i < lignes.lignes(); ++i) {
        for (std::size_t k = 0; k < sortes.size(); ++k) {
            if (lignes.texte("scenario", i) == "reference" && *lignes.entier("year", i) >= 2020 &&
                *lignes.entier(sortes[k].first, i) > 0) {
                attendues[k].insert(*lignes.entier("person_id", i));
            }
        }
    }
    CHECK(attendues[0] != attendues[1]);
    REQUIRE(aller.lignes() == retour.lignes());
    std::size_t vises = 0;
    std::size_t retenues = 0;  // gain net différent de l'écart des montants dus
    for (std::size_t i = 0; i < aller.lignes(); ++i) {
        INFO("personne " << *aller.entier("person_id", i));
        const std::int64_t concerned = *aller.entier("concerned", i);
        const std::int64_t net = *aller.entier("delta_total_servi_cumul", i);
        const std::int64_t du = *aller.entier("delta_total_cumul", i);
        CHECK(*retour.entier("concerned", i) == concerned);
        CHECK(*retour.entier("linked", i) == *aller.entier("linked", i));
        CHECK(*retour.entier("delta_total_servi_cumul", i) == -net);
        CHECK((concerned == 1 || net == du));
        CHECK((concerned == 1 || *aller.entier("linked", i) == 1 || net == 0));
        CHECK(aller.entier("delta_departure_months", i).value_or(0) == 0);
        CHECK(*aller.entier("delta_jours_emploi", i) == 0);
        for (std::size_t k = 0; k < sortes.size(); ++k) {
            INFO(sortes[k].second);
            CHECK((*aller.entier(sortes[k].second, i) > 0) == attendues[k].contains(*aller.entier("person_id", i)));
        }
        vises += concerned == 1 ? 1U : 0U;
        retenues += net != du ? 1U : 0U;
    }
    CHECK(vises > 10);
    CHECK(retenues > 5);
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
        CHECK(app::forbidden_differences("", "legislation.reforme_fp.annees_traitement_reference = 25\n").empty());
        CHECK(app::forbidden_differences("", "legislation.reforme_cumul.date_application = 2200-01-01\n").empty());
        CHECK(app::forbidden_differences("engine.cumul_emploi.p_temps_partiel = 0.5\n",
                                         "legislation.cumul_emploi_retraite = \"x.csv\"\n") ==
              std::vector<std::string>{"engine.cumul_emploi.p_temps_partiel", "legislation.cumul_emploi_retraite"});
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
