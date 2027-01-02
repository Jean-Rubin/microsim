// Scénarios (tâche 10) : SHA-256, chaîne extends, sémantique de fusion, --set,
// erreurs, forme canonique et hash, schéma par défaut.

#include "support/temp_dir.hpp"

#include "microsim/io/sha256.hpp"
#include "microsim/scenario/describe.hpp"
#include "microsim/scenario/load.hpp"
#include "microsim/scenario/toml_text.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <string>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::scenario;
using microsim::testing::read_bytes;
using microsim::testing::TempDir;

/// Clés obligatoires, avec les chemins absolus des données du dépôt.
std::string required_keys() {
    return "[legislation]\nbaremes = \"" MICROSIM_LEGISLATION_DIR "/baremes\"\nhypotheses_macro = \"" MICROSIM_PARAMS_DIR
           "/hypotheses_macro.csv\"\nfonction_publique = \"" MICROSIM_PARAMS_DIR
           "/fonction_publique.csv\"\ncarriere_longue = \"" MICROSIM_PARAMS_DIR
           "/carriere_longue.csv\"\nduree_requise_avant_2023 = \"" MICROSIM_PARAMS_DIR
           "/duree_requise_avant_2023.csv\"\ncumul_emploi_retraite = \"" MICROSIM_PARAMS_DIR
           "/cumul_emploi_retraite.csv\"\nretraite_progressive = \"" MICROSIM_PARAMS_DIR
           "/retraite_progressive.csv\"\ntaux_emploi = \"" MICROSIM_PARAMS_DIR "/taux_emploi.csv\"\n"
           "demographie = \"" MICROSIM_PARAMS_DIR "/demographie\"\n";
}

ResolvedScenario resolve_ok(const std::filesystem::path& file, std::vector<std::string> sets = {}) {
    auto r = resolve_scenario(file, sets);
    if (!r) {
        std::string all;
        for (const auto& e : r.error()) {
            all += describe(e) + "\n";
        }
        FAIL(all);
    }
    return std::move(*r);
}

ScenarioErrors resolve_err(const std::filesystem::path& file, std::vector<std::string> sets = {}) {
    auto r = resolve_scenario(file, sets);
    REQUIRE_FALSE(r.has_value());
    return r.error();
}

bool has_error(const ScenarioErrors& errors, ScenarioErrorKind kind, std::string_view key) {
    return std::ranges::any_of(errors, [&](const ScenarioError& e) { return e.kind == kind && e.key == key; });
}

}  // namespace

TEST_CASE("SHA-256 : vecteurs de FIPS 180-4", "[fast][scenario]") {
    CHECK(io::sha256_hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(io::sha256_hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(io::sha256_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    // Un million de « a », ajoutés par morceaux de taille irrégulière (tampon interne).
    io::Sha256 h;
    const std::string chunk(997, 'a');
    std::size_t left = 1'000'000;
    while (left > 0) {
        const std::size_t n = std::min(left, chunk.size());
        h.update(std::string_view{chunk.data(), n});
        left -= n;
    }
    CHECK(io::to_hex(h.finish()) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST_CASE("descripteurs : chaque membre de chaque structure est décrit", "[fast][scenario]") {
    // Les mêmes static_assert figurent dans src/scenario/load.cpp ; ici, le
    // garde-fou lui-même est vérifié sur des structures témoins.
    struct Two {
        int a = 0;
        double b = 0;
    };
    STATIC_CHECK(scenario::detail::aggregate_field_count<Two>() == 2);
    STATIC_CHECK(scenario::detail::aggregate_field_count<legislation::ReformeRg>() == 36);  // tout en std::optional
    STATIC_CHECK(scenario::detail::aggregate_field_count<legislation::ReformeAgircArrco>() == 6);
    STATIC_CHECK(scenario::detail::aggregate_field_count<legislation::ReformeAspa>() == 5);
    STATIC_CHECK(scenario::detail::aggregate_field_count<legislation::ReformeFp>() == 2);
    STATIC_CHECK(fully_described<Scenario>());
    STATIC_CHECK(fully_described<EngineParams>());
    STATIC_CHECK(fully_described<SyntheticParams>());
}

TEST_CASE("fusion : tables en profondeur, tableaux remplacés", "[fast][scenario]") {
    const TempDir dir;
    dir.write("base.toml", "name = \"base\"\n" + required_keys() +
                               "[synthetic.unions]\nage_gap_mean = 1.5\nage_gap_sd = 4.5\n"
                               "[output]\npanel = [\"persons\", \"episodes\"]\n"
                               "[engine.salaire]\nexces_median = [1, 2, 3]\n");
    const auto leaf = dir.write("leaf.toml", "extends = \"base.toml\"\n"
                                             "[synthetic.unions]\nage_gap_mean = 2.0\n"
                                             "[output]\npanel = [\"pensions\"]\n"
                                             "[engine.salaire]\nexces_median = [7, 8, 9]\n");
    const ResolvedScenario r = resolve_ok(leaf);
    const Scenario& s = r.scenario;
    // Table : la clé surchargée change, sa voisine est conservée.
    CHECK(s.synthetic.unions.age_gap_mean == 2.0);
    CHECK(s.synthetic.unions.age_gap_sd == 4.5);
    // Tableau : remplacé, jamais concaténé.
    REQUIRE(s.output.panel.size() == 1);
    CHECK(s.output.panel[0] == PanelTable::Pensions);
    CHECK(s.engine.salaire.exces_median == std::array{Cents{7}, Cents{8}, Cents{9}});
    // Défauts du code pour tout ce qui n'est écrit nulle part.
    CHECK(s.synthetic.unions.p_same_sex == SyntheticParams{}.unions.p_same_sex);
    CHECK(s.name == "base");
}

TEST_CASE("fusion : chaîne de trois fichiers", "[fast][scenario]") {
    const TempDir dir;
    dir.write("a.toml", "name = \"a\"\n" + required_keys() +
                            "[run]\nseed = 1\nhouseholds = 10\n[synthetic.unions]\nage_gap_mean = 1.5\n");
    dir.write("sub/b.toml", "extends = \"../a.toml\"\n[run]\nseed = 2\n[output]\npanel = [\"persons\"]\n");
    const auto c = dir.write("sub/deeper/c.toml", "extends = \"../b.toml\"\nname = \"c\"\n[run]\nseed = 3\n");
    const ResolvedScenario r = resolve_ok(c);
    CHECK(r.scenario.run.seed == 3);             // feuille
    CHECK(r.scenario.output.panel.size() == 1);  // milieu
    CHECK(r.scenario.run.households == 10);      // racine seulement
    CHECK(r.scenario.synthetic.unions.age_gap_mean == 1.5);
    CHECK(r.scenario.name == "c");
    REQUIRE(r.chain.size() == 3);
    CHECK(r.chain[0].path == (dir.path() / "a.toml").string());
    CHECK(r.chain[1].path == (dir.path() / "sub/b.toml").string());
    CHECK(r.chain[2].path == (dir.path() / "sub/deeper/c.toml").string());
    CHECK(r.chain[0].sha256 == io::sha256_file(dir.path() / "a.toml").value());
}

TEST_CASE("chemins d'entrée : relatifs au fichier qui les déclare", "[fast][scenario]") {
    const TempDir dir;
    dir.write("data/cibles.csv", "2020;deces;homme;50;59;taux;0.01;test\n");
    dir.write("base/base.toml", "name = \"x\"\n" + required_keys() +
                                    "[alignment]\nsource = \"file\"\nfile = \"../data/cibles.csv\"\n");
    const auto leaf = dir.write("leaf.toml", "extends = \"base/base.toml\"\n");
    const ResolvedScenario r = resolve_ok(leaf);
    CHECK(r.scenario.alignment.file.path == (dir.path() / "data/cibles.csv").string());
    const bool hashed = std::ranges::any_of(r.inputs, [&](const InputDigest& i) {
        return i.key == "alignment.file" && i.sha256 == io::sha256_file(dir.path() / "data/cibles.csv").value();
    });
    CHECK(hashed);
}

TEST_CASE("erreurs : clé inconnue, type, longueur, avec fichier et chemin", "[fast][scenario]") {
    const TempDir dir;
    const auto base = dir.write("base.toml", "name = \"x\"\n" + required_keys() + "[run]\nsed = 3\n");
    const auto leaf = dir.write("leaf.toml", "extends = \"base.toml\"\n[engine.mortality]\ngompertz_bb = 0.1\n"
                                             "gompertz_a = [1.0]\n[run]\nhouseholds = 1.5\n");
    const ScenarioErrors errors = resolve_err(leaf, {"output.compresion=\"zstd\""});

    // Chaque faute est attribuée au fichier (ou au --set) qui l'introduit.
    auto find = [&](std::string_view key) {
        const auto it = std::ranges::find_if(errors, [&](const ScenarioError& e) { return e.key == key; });
        REQUIRE(it != errors.end());
        return *it;
    };
    const ScenarioError sed = find("run.sed");
    CHECK(sed.kind == ScenarioErrorKind::UnknownKey);
    CHECK(sed.source == base.string());
    CHECK(sed.line == 13);
    CHECK(sed.expected.find("seed") != std::string::npos);  // les clés valides sont proposées

    const ScenarioError bb = find("engine.mortality.gompertz_bb");
    CHECK(bb.kind == ScenarioErrorKind::UnknownKey);
    CHECK(bb.source == leaf.string());

    const ScenarioError a = find("engine.mortality.gompertz_a");
    CHECK(a.kind == ScenarioErrorKind::OutOfRange);
    CHECK(a.expected == "tableau de 2 × flottant fini");

    const ScenarioError hh = find("run.households");
    CHECK(hh.kind == ScenarioErrorKind::WrongType);
    CHECK(hh.expected.starts_with("entier"));
    CHECK(hh.found == "flottant 1.5");

    const ScenarioError set = find("output.compresion");
    CHECK(set.kind == ScenarioErrorKind::UnknownKey);
    CHECK(set.source.starts_with("--set n°1"));

    // Le message lisible contient fichier, ligne, clé et type attendu.
    const std::string msg = describe(sed);
    CHECK(msg.find(base.string() + ":13:1") != std::string::npos);
    CHECK(msg.find("run.sed") != std::string::npos);
}

TEST_CASE("erreurs : types acceptés et refusés", "[fast][scenario]") {
    const TempDir dir;
    const auto f = dir.write("s.toml", "name = \"x\"\n" + required_keys());
    // Un entier est accepté pour un flottant ; un flottant est refusé pour un entier.
    CHECK(resolve_ok(f, {"alignment.theta.max=5"}).scenario.alignment.theta.max == 5.0);
    CHECK(has_error(resolve_err(f, {"run.seed=1.0"}), ScenarioErrorKind::WrongType, "run.seed"));
    CHECK(has_error(resolve_err(f, {"run.seed=-1"}), ScenarioErrorKind::OutOfRange, "run.seed"));
    CHECK(has_error(resolve_err(f, {"run.seed=\"1\""}), ScenarioErrorKind::WrongType, "run.seed"));
    CHECK(has_error(resolve_err(f, {"checks.audit=\"souvent\""}), ScenarioErrorKind::InvalidValue, "checks.audit"));
    CHECK(has_error(resolve_err(f, {"run={seed=1}", "run=3"}), ScenarioErrorKind::WrongType, "run"));
}

TEST_CASE("erreurs : chaîne extends et --set mal formés", "[fast][scenario]") {
    const TempDir dir;
    dir.write("a.toml", "extends = \"b.toml\"\n");
    const auto b = dir.write("b.toml", "extends = \"a.toml\"\n");
    CHECK(resolve_err(b).front().kind == ScenarioErrorKind::Cycle);

    const auto missing = dir.write("m.toml", "extends = \"absent.toml\"\n");
    CHECK(resolve_err(missing).front().kind == ScenarioErrorKind::Io);

    const auto bad = dir.write("bad.toml", "name = \n");
    const ScenarioError syntax = resolve_err(bad).front();
    CHECK(syntax.kind == ScenarioErrorKind::Syntax);
    CHECK(syntax.line == 1);

    const auto ok = dir.write("ok.toml", "name = \"x\"\n" + required_keys());
    CHECK(resolve_err(ok, {"name=x"}).front().kind == ScenarioErrorKind::BadSet);  // chaîne sans guillemets
    CHECK(resolve_err(ok, {"sans_egal"}).front().kind == ScenarioErrorKind::BadSet);
    CHECK(resolve_err(ok, {"a..b=1"}).front().kind == ScenarioErrorKind::BadSet);
    CHECK(resolve_err(ok, {"extends=\"a.toml\""}).front().kind == ScenarioErrorKind::BadSet);
}

TEST_CASE("contrôles du scénario résolu", "[fast][scenario]") {
    const TempDir dir;
    const auto nameless = dir.write("n.toml", required_keys());
    CHECK(has_error(resolve_err(nameless), ScenarioErrorKind::MissingKey, "name"));
    const auto f = dir.write("s.toml", "name = \"x\"\n");
    const ScenarioErrors e = resolve_err(f, {"run.replications=0", "name=\"Avec espace\""});
    CHECK(has_error(e, ScenarioErrorKind::MissingKey, "legislation.baremes"));
    CHECK(has_error(e, ScenarioErrorKind::MissingKey, "legislation.hypotheses_macro"));
    CHECK(has_error(e, ScenarioErrorKind::MissingKey, "legislation.fonction_publique"));
    CHECK(has_error(e, ScenarioErrorKind::MissingKey, "legislation.carriere_longue"));
    CHECK(has_error(e, ScenarioErrorKind::MissingKey, "legislation.duree_requise_avant_2023"));
    CHECK(has_error(e, ScenarioErrorKind::MissingKey, "legislation.cumul_emploi_retraite"));
    CHECK(has_error(e, ScenarioErrorKind::MissingKey, "legislation.retraite_progressive"));
    CHECK(has_error(e, ScenarioErrorKind::MissingKey, "legislation.taux_emploi"));
    CHECK(has_error(e, ScenarioErrorKind::MissingKey, "legislation.demographie"));
    CHECK(has_error(e, ScenarioErrorKind::InvalidValue, "run.replications"));
    CHECK(has_error(e, ScenarioErrorKind::InvalidValue, "name"));
    const auto ok = dir.write("ok.toml", "name = \"x\"\n" + required_keys());
    // check_params des paramètres, avec le chemin TOML du champ fautif.
    CHECK(has_error(resolve_err(ok, {"engine.mortality.gompertz_b=-1"}), ScenarioErrorKind::InvalidValue,
                    "engine.mortality.gompertz_b"));
    // Un fichier de cibles hérité ne compte pas quand la source change : même scénario que sans lui.
    CHECK(resolve_ok(ok, {"alignment.source=\"none\"", "alignment.file=\"absent.csv\""}).sha256 ==
          resolve_ok(ok, {"alignment.source=\"none\""}).sha256);
    CHECK(has_error(resolve_err(ok, {"alignment.source=\"file\""}), ScenarioErrorKind::MissingKey, "alignment.file"));
    CHECK(has_error(resolve_err(ok, {"alignment.theta.min=2"}), ScenarioErrorKind::InvalidValue, "alignment.theta"));
    CHECK(has_error(resolve_err(ok, {"output.panel=[\"persons\", \"persons\"]"}), ScenarioErrorKind::InvalidValue,
                    "output.panel"));
}

TEST_CASE("hash : indépendant de la mise en forme, sensible au contenu des entrées", "[fast][scenario]") {
    const TempDir dir;
    const auto a = dir.write("a.toml", "name = \"x\"\n" + required_keys() +
                                           "[run]\nseed = 7\nhouseholds = 12\n[synthetic.unions]\nage_gap_mean = 0.75\n");
    // Ordre des tables et des clés, commentaires, notations numériques et
    // chemin différents ; même contenu.
    const auto b = dir.write("b.toml", "# commentaire\nname = 'x'\n[synthetic]\nunions.age_gap_mean = 7.5e-1\n\n"
                                       "[run]\nhouseholds = 12 # même valeur\nseed = 0x7\n"
                                       "[legislation]\ntaux_emploi = \"" MICROSIM_PARAMS_DIR
                                       "/taux_emploi.csv\"\nfonction_publique = \"" MICROSIM_PARAMS_DIR
                                       "/fonction_publique.csv\"\ncumul_emploi_retraite = \"" MICROSIM_PARAMS_DIR
                                       "/cumul_emploi_retraite.csv\"\nretraite_progressive = \"" MICROSIM_PARAMS_DIR
                                       "/retraite_progressive.csv\"\nduree_requise_avant_2023 = \"" MICROSIM_PARAMS_DIR
                                       "/duree_requise_avant_2023.csv\"\ncarriere_longue = \"" MICROSIM_PARAMS_DIR
                                       "/carriere_longue.csv\"\nhypotheses_macro = \"" MICROSIM_PARAMS_DIR
                                       "/../params/hypotheses_macro.csv\"\nbaremes = \"" MICROSIM_LEGISLATION_DIR
                                       "/baremes\"\ndemographie = \"" MICROSIM_PARAMS_DIR "/demographie\"\n");
    const ResolvedScenario ra = resolve_ok(a);
    const ResolvedScenario rb = resolve_ok(b);
    CHECK(ra.canonical == rb.canonical);
    CHECK(ra.sha256 == rb.sha256);
    CHECK(ra.sha256 == io::sha256_hex(ra.canonical));
    CHECK(ra.short_hash() == ra.sha256.substr(0, 12));

    // Toute valeur compte, défauts compris.
    CHECK(resolve_ok(a, {"run.seed=8"}).sha256 != ra.sha256);
    // Le contenu d'un fichier d'entrée compte, pas son emplacement.
    dir.write("h.csv", read_bytes(MICROSIM_PARAMS_DIR "/hypotheses_macro.csv"));
    const auto copy = resolve_ok(a, {"legislation.hypotheses_macro=\"" + (dir.path() / "h.csv").string() + "\""});
    CHECK(copy.sha256 == ra.sha256);
    dir.write("h.csv", read_bytes(MICROSIM_PARAMS_DIR "/hypotheses_macro.csv") + "# une ligne de plus\n");
    const auto changed = resolve_ok(a, {"legislation.hypotheses_macro=\"" + (dir.path() / "h.csv").string() + "\""});
    CHECK(changed.sha256 != ra.sha256);
    for (const std::string cle : {"fonction_publique", "carriere_longue", "duree_requise_avant_2023",
                                  "cumul_emploi_retraite", "retraite_progressive", "taux_emploi"}) {
        dir.write("f.csv", read_bytes(MICROSIM_PARAMS_DIR "/" + cle + ".csv") + "# une ligne de plus\n");
        const auto modifie = resolve_ok(a, {"legislation." + cle + "=\"" + (dir.path() / "f.csv").string() + "\""});
        CHECK(modifie.sha256 != ra.sha256);
    }
}

TEST_CASE("surcouche : --set équivaut à une surcouche équivalente (même hash)", "[fast][scenario]") {
    const TempDir dir;
    const auto base = dir.write("base.toml", "name = \"x\"\n" + required_keys());
    const auto overlay = dir.write("overlay.toml", "extends = \"base.toml\"\n[run]\nseed = 99\n"
                                                   "[legislation.reforme_rg]\ndecalage_age_ouverture_droits = 12\n"
                                                   "decalage_aod_effet_a_partir_du = 2028-01-01\n"
                                                   "[output]\npanel = [\"persons\"]\n");
    const ResolvedScenario via_file = resolve_ok(overlay);
    const ResolvedScenario via_set =
        resolve_ok(base, {"run.seed=99", "legislation.reforme_rg.decalage_age_ouverture_droits=12",
                          "legislation.reforme_rg.decalage_aod_effet_a_partir_du=2028-01-01", "output.panel=[\"persons\"]"});
    CHECK(via_file.canonical == via_set.canonical);
    CHECK(via_file.sha256 == via_set.sha256);
    CHECK(via_set.canonical.find("legislation.reforme_rg.decalage_aod_effet_a_partir_du = 2028-01-01\n") !=
          std::string::npos);
    REQUIRE(via_set.sets.size() == 4);
    CHECK(via_set.sets[0] == "run.seed=99");
    // Le dernier --set l'emporte.
    CHECK(resolve_ok(base, {"run.seed=1", "run.seed=2"}).scenario.run.seed == 2);
}

TEST_CASE("legislation.non_recours_aspa : coupé par défaut, taux entre 0 et 1", "[fast][scenario]") {
    const TempDir dir;
    const auto f = dir.write("s.toml", "name = \"s\"\n" + required_keys());
    const auto params = [&](const std::vector<std::string>& sets) {
        return resolve_ok(f, sets).scenario.legislation.non_recours_aspa;
    };
    const std::string cle = "legislation.non_recours_aspa.";
    CHECK(params({}).actifs() == nullptr);
    CHECK(params({cle + "coefficient=100000"}).personnes_seules == legislation::kNonRecoursPublie);
    CHECK(params({cle + "couples=[0, 0, 0, 0, 0, 0, 0, 100000]"}).couples.back() == Taux{100'000});
    // Le produit du coefficient et du plus grand taux, 77 %, ne dépasse pas 100 %.
    CHECK(params({cle + "coefficient=129870"}).coefficient == Taux{129'870});
    for (const std::string& faux : {std::string{"coefficient=129871"}, std::string{"personnes_seules=[-1, 0, 0, 0, 0, 0, 0, 0]"},
                                    std::string{"personnes_seules=[100001, 0, 0, 0, 0, 0, 0, 0]"}}) {
        CHECK(has_error(resolve_err(f, {cle + faux}), ScenarioErrorKind::InvalidValue, cle + "personnes_seules"));
    }
    CHECK(has_error(resolve_err(f, {cle + "coefficient=-1"}), ScenarioErrorKind::InvalidValue, cle + "coefficient"));
}

TEST_CASE("ValeurOption : module, préférences et date d'annonce", "[fast][scenario]") {
    const TempDir dir;
    const auto f = dir.write("s.toml", "name = \"x\"\n" + required_keys());
    const std::string kAnnonce = "legislation.date_annonce";
    const std::vector<std::string> reforme{"legislation.reforme_rg.decalage_age_ouverture_droits=12",
                                           "legislation.reforme_rg.decalage_aod_effet_a_partir_du=2028-01-01"};
    const auto avec = [&](std::string cle) {
        std::vector<std::string> x = reforme;
        x.push_back(std::move(cle));
        return x;
    };
    const auto ok = resolve_ok(f, {"departure.module=\"valeur_option\"", "departure.valeur.preference_mediane=[1.2, 1.4]"});
    CHECK(ok.scenario.departure.module == DepartureModule::ValeurOption);
    CHECK(ok.scenario.departure.valeur.preference_mediane == std::array{1.2, 1.4});
    CHECK(ok.scenario.legislation.date_annonce == std::nullopt);
    CHECK(has_error(resolve_err(f, {"departure.valeur.aversion=1.0"}), ScenarioErrorKind::InvalidValue,
                    "departure.valeur.aversion"));

    // Annoncée le jour de son effet, au plus tard ; un jour quelconque avant lui.
    CHECK(resolve_ok(f, avec(kAnnonce + "=2028-01-01")).scenario.legislation.date_annonce ==
          Date{std::chrono::year{2028} / std::chrono::January / 1});
    CHECK(resolve_ok(f, avec(kAnnonce + "=2025-07-14")).scenario.legislation.date_annonce ==
          Date{std::chrono::year{2025} / std::chrono::July / 14});
    CHECK(has_error(resolve_err(f, avec(kAnnonce + "=2028-01-02")), ScenarioErrorKind::InvalidValue, kAnnonce));
}

TEST_CASE("réforme de l'âge d'ouverture : champ d'application et date d'effet (tâche 11)", "[fast][scenario]") {
    const TempDir dir;
    const auto f = dir.write("s.toml", "name = \"x\"\n" + required_keys());
    const std::string kDecalage = "legislation.reforme_rg.decalage_age_ouverture_droits=12";
    const std::string kNes = "legislation.reforme_rg.decalage_aod_nes_a_partir_du=";
    const std::string kEffet = "legislation.reforme_rg.decalage_aod_effet_a_partir_du=";
    const std::string kEffetKey = "legislation.reforme_rg.decalage_aod_effet_a_partir_du";

    // Réforme complète : dates relues telles quelles.
    const auto ok = resolve_ok(f, {kDecalage, kNes + "1965-01-01", kEffet + "2028-01-01"});
    CHECK(ok.scenario.legislation.reforme_rg.decalage_aod_nes_a_partir_du ==
          Date{std::chrono::year{1965} / std::chrono::January / 1});
    CHECK(ok.scenario.legislation.reforme_rg.decalage_aod_effet_a_partir_du ==
          Date{std::chrono::year{2028} / std::chrono::January / 1});
    // Génération facultative.
    CHECK(resolve_ok(f, {kDecalage, kEffet + "2021-01-01"}).scenario.legislation.reforme_rg.decalage_aod_nes_a_partir_du ==
          std::nullopt);

    // Date d'effet obligatoire avec le décalage.
    CHECK(has_error(resolve_err(f, {kDecalage}), ScenarioErrorKind::MissingKey, kEffetKey));
    // Un 1er janvier (propriété P de TauxPlein).
    CHECK(has_error(resolve_err(f, {kDecalage, kEffet + "2028-07-01"}), ScenarioErrorKind::InvalidValue, kEffetKey));
    // Après T0 (2020) : le rejeu planifie les départs de 2020 avec le droit en vigueur.
    CHECK(has_error(resolve_err(f, {kDecalage, kEffet + "2020-01-01"}), ScenarioErrorKind::InvalidValue, kEffetKey));
    CHECK(resolve_ok(f, {kDecalage, kEffet + "2021-01-01"}).scenario.legislation.reforme_rg.decalage_aod_effet_a_partir_du
              .has_value());
    // Champ d'application sans décalage.
    CHECK(has_error(resolve_err(f, {kEffet + "2028-01-01"}), ScenarioErrorKind::MissingKey,
                    "legislation.reforme_rg.decalage_age_ouverture_droits"));
    // Type : date locale TOML seulement.
    CHECK(has_error(resolve_err(f, {kDecalage, kEffet + "\"2028-01-01\""}), ScenarioErrorKind::WrongType, kEffetKey));
    CHECK(has_error(resolve_err(f, {kDecalage, kEffet + "2028"}), ScenarioErrorKind::WrongType, kEffetKey));
}

TEST_CASE("réforme de la durée requise : date d'effet obligatoire (J5, tâche 0)", "[fast][scenario]") {
    const TempDir dir;
    const auto f = dir.write("s.toml", "name = \"x\"\n" + required_keys());
    const std::string kDecalage = "legislation.reforme_rg.decalage_duree_requise=4";
    const std::string kEffetKey = "legislation.reforme_rg.decalage_duree_effet_a_partir_du";

    const auto ok = resolve_ok(f, {kDecalage, kEffetKey + "=2028-01-01"});
    CHECK(ok.scenario.legislation.reforme_rg.decalage_duree_requise == Trimestres{4});
    CHECK(ok.scenario.legislation.reforme_rg.decalage_duree_effet_a_partir_du ==
          Date{std::chrono::year{2028} / std::chrono::January / 1});
    CHECK(has_error(resolve_err(f, {kDecalage}), ScenarioErrorKind::MissingKey, kEffetKey));
    CHECK(has_error(resolve_err(f, {kEffetKey + "=2028-01-01"}), ScenarioErrorKind::MissingKey,
                    "legislation.reforme_rg.decalage_duree_requise"));
    // Un 1er janvier, après T0 (2020).
    CHECK(has_error(resolve_err(f, {kDecalage, kEffetKey + "=2028-07-01"}), ScenarioErrorKind::InvalidValue, kEffetKey));
    CHECK(has_error(resolve_err(f, {kDecalage, kEffetKey + "=2020-01-01"}), ScenarioErrorKind::InvalidValue, kEffetKey));
}

TEST_CASE("réforme de la réversion : leviers et date d'effet (J2, tâche 8)", "[fast][scenario]") {
    const TempDir dir;
    const auto f = dir.write("s.toml", "name = \"x\"\n" + required_keys());
    const std::string kPrefixe = "legislation.reforme_rg.";
    const std::string kSupprime = kPrefixe + "plafond_ressources_reversion=\"supprime\"";
    const std::string kEffetKey = kPrefixe + "reversion_effet_a_partir_du";

    const auto ok = resolve_ok(f, {kSupprime, kEffetKey + "=2028-01-01"});
    const legislation::ReformeRg& r = ok.scenario.legislation.reforme_rg;
    CHECK(r.plafond_ressources_reversion == legislation::PlafondRessources::Supprime);
    CHECK(r.reversion_effet_a_partir_du == Date{std::chrono::year{2028} / std::chrono::January / 1});
    CHECK(ok.canonical.find(kPrefixe + "plafond_ressources_reversion = \"supprime\"\n") != std::string::npos);

    // Chaque levier exige la date d'effet.
    for (const char* levier : {"plafond_ressources_reversion=\"supprime\"", "taux_reversion=60000", "age_reversion=600",
                               "heures_smic_plafond_reversion=1820", "coefficient_menage_reversion=150000",
                               "abattement_activite_reversion=0", "taux_majoration_reversion=0"}) {
        CAPTURE(levier);
        CHECK(has_error(resolve_err(f, {kPrefixe + levier}), ScenarioErrorKind::MissingKey, kEffetKey));
        static_cast<void>(resolve_ok(f, {kPrefixe + levier, kEffetKey + "=2021-01-01"}));  // REQUIRE interne
    }
    // Un 1er janvier, après T0 ; pas de date sans levier ; valeur inconnue.
    CHECK(has_error(resolve_err(f, {kSupprime, kEffetKey + "=2028-07-01"}), ScenarioErrorKind::InvalidValue, kEffetKey));
    CHECK(has_error(resolve_err(f, {kSupprime, kEffetKey + "=2020-01-01"}), ScenarioErrorKind::InvalidValue, kEffetKey));
    CHECK(has_error(resolve_err(f, {kEffetKey + "=2028-01-01"}), ScenarioErrorKind::MissingKey,
                    kPrefixe + "plafond_ressources_reversion"));
    CHECK(has_error(resolve_err(f, {kPrefixe + "plafond_ressources_reversion=\"non\"", kEffetKey + "=2028-01-01"}),
                    ScenarioErrorKind::InvalidValue, kPrefixe + "plafond_ressources_reversion"));
}

TEST_CASE("réforme du minimum contributif : leviers et date d'effet (J3, tâche 7)", "[fast][scenario]") {
    const TempDir dir;
    const auto f = dir.write("s.toml", "name = \"x\"\n" + required_keys());
    const std::string kPrefixe = "legislation.reforme_rg.";
    const std::string kEffetKey = kPrefixe + "minimum_effet_a_partir_du";
    const std::string kMajore = kPrefixe + "coefficient_minimum_majore=113405";

    const auto ok = resolve_ok(f, {kMajore, kEffetKey + "=2028-01-01"});
    CHECK(ok.scenario.legislation.reforme_rg.coefficient_minimum_majore == Taux{113'405});
    for (const char* levier : {"coefficient_minimum_simple=110000", "coefficient_minimum_majore=110000",
                               "seuil_minimum_majore=100", "coefficient_plafond_minimum=110000"}) {
        CAPTURE(levier);
        CHECK(has_error(resolve_err(f, {kPrefixe + levier}), ScenarioErrorKind::MissingKey, kEffetKey));
        static_cast<void>(resolve_ok(f, {kPrefixe + levier, kEffetKey + "=2021-01-01"}));  // REQUIRE interne
    }
    CHECK(has_error(resolve_err(f, {kMajore, kEffetKey + "=2028-07-01"}), ScenarioErrorKind::InvalidValue, kEffetKey));
    CHECK(has_error(resolve_err(f, {kMajore, kEffetKey + "=2020-01-01"}), ScenarioErrorKind::InvalidValue, kEffetKey));
    CHECK(has_error(resolve_err(f, {kEffetKey + "=2028-01-01"}), ScenarioErrorKind::MissingKey,
                    kPrefixe + "coefficient_minimum_majore"));
}

TEST_CASE("réforme de l'Agirc-Arrco : leviers et date d'effet (J3, tâche 6)", "[fast][scenario]") {
    const TempDir dir;
    const auto f = dir.write("s.toml", "name = \"x\"\n" + required_keys());
    const std::string kPrefixe = "legislation.reforme_agirc_arrco.";
    const std::string kEffetKey = kPrefixe + "effet_a_partir_du";

    const auto ok = resolve_ok(f, {kPrefixe + "coefficient_valeur_service=95000", kEffetKey + "=2028-01-01"});
    const legislation::ReformeAgircArrco& r = ok.scenario.legislation.reforme_agirc_arrco;
    CHECK(r.coefficient_valeur_service == Taux{95'000});
    CHECK(r.effet_a_partir_du == Date{std::chrono::year{2028} / std::chrono::January / 1});
    CHECK_FALSE(r.active(Year{2027}));
    CHECK(r.active(Year{2028}));

    for (const char* levier : {"taux_tranche_1=7000", "taux_tranche_2=18000", "coefficient_valeur_achat=110000",
                               "coefficient_valeur_service=95000", "sous_indexation=500"}) {
        CAPTURE(levier);
        CHECK(has_error(resolve_err(f, {kPrefixe + levier}), ScenarioErrorKind::MissingKey, kEffetKey));
        static_cast<void>(resolve_ok(f, {kPrefixe + levier, kEffetKey + "=2021-01-01"}));  // REQUIRE interne
    }
    const std::string kSousIndexation = kPrefixe + "sous_indexation=500";
    CHECK(has_error(resolve_err(f, {kSousIndexation, kEffetKey + "=2028-11-01"}), ScenarioErrorKind::InvalidValue,
                    kEffetKey));
    CHECK(has_error(resolve_err(f, {kSousIndexation, kEffetKey + "=2020-01-01"}), ScenarioErrorKind::InvalidValue,
                    kEffetKey));
    CHECK(has_error(resolve_err(f, {kEffetKey + "=2028-01-01"}), ScenarioErrorKind::MissingKey,
                    kPrefixe + "coefficient_valeur_service"));
    CHECK(has_error(resolve_err(f, {kPrefixe + "coefficient_valeur_achat=0", kEffetKey + "=2028-01-01"}),
                    ScenarioErrorKind::InvalidValue, kPrefixe + "coefficient_valeur_achat"));
}

TEST_CASE("réforme de la pension publique : levier et date d'effet (J4, tâche 11)", "[fast][scenario]") {
    const TempDir dir;
    const auto f = dir.write("s.toml", "name = \"x\"\n" + required_keys());
    const std::string kPrefixe = "legislation.reforme_fp.";
    const std::string kEffetKey = kPrefixe + "effet_a_partir_du";
    const std::string kAnneesKey = kPrefixe + "annees_traitement_reference";
    const std::string kEn2028 = kEffetKey + "=2028-01-01";

    CHECK(resolve_ok(f).scenario.legislation.reforme_fp == legislation::ReformeFp{});
    const auto ok = resolve_ok(f, {kAnneesKey + "=25", kEn2028});
    const legislation::ReformeFp& r = ok.scenario.legislation.reforme_fp;
    CHECK(r.annees_traitement_reference == std::chrono::years{25});
    CHECK(r.effet_a_partir_du == Date{std::chrono::year{2028} / std::chrono::January / 1});

    // L'un ne va pas sans l'autre.
    CHECK(has_error(resolve_err(f, {kAnneesKey + "=25"}), ScenarioErrorKind::MissingKey, kEffetKey));
    CHECK(has_error(resolve_err(f, {kEn2028}), ScenarioErrorKind::MissingKey, kAnneesKey));
    // Un 1er janvier, après T0.
    for (const char* date : {"2028-07-01", "2020-01-01"}) {
        CAPTURE(date);
        CHECK(has_error(resolve_err(f, {kAnneesKey + "=25", kEffetKey + "=" + date}), ScenarioErrorKind::InvalidValue,
                        kEffetKey));
    }
    static_cast<void>(resolve_ok(f, {kAnneesKey + "=1", kEffetKey + "=2021-01-01"}));  // REQUIRE interne
    static_cast<void>(resolve_ok(f, {kAnneesKey + "=100", kEn2028}));
    for (const char* annees : {"0", "-1", "101"}) {
        CAPTURE(annees);
        CHECK(has_error(resolve_err(f, {kAnneesKey + "=" + annees, kEn2028}), ScenarioErrorKind::InvalidValue,
                        kAnneesKey));
    }
}

TEST_CASE("réforme du cumul d'un emploi et d'une retraite : leviers (J4 bis, tâche 6)", "[fast][scenario]") {
    const TempDir dir;
    const auto f = dir.write("s.toml", "name = \"x\"\n" + required_keys());
    const std::string kPrefixe = "legislation.reforme_cumul.";
    const auto en_vigueur = resolve_ok(f);
    CHECK(en_vigueur.scenario.legislation.reforme_cumul == legislation::ReformeCumul{});

    const auto ok = resolve_ok(f, {kPrefixe + "date_application=2030-01-01", kPrefixe + "coefficient_seuil=150000",
                                   kPrefixe + "part_avant_age_legal=80000", kPrefixe + "part_apres_age_legal=25000"});
    const legislation::ReformeCumul& r = ok.scenario.legislation.reforme_cumul;
    CHECK(r.date_application == Date{std::chrono::year{2030} / std::chrono::January / 1});
    CHECK(r.coefficient_seuil == Taux{150'000});
    CHECK(r.part_avant_age_legal == Taux{80'000});
    CHECK(r.part_apres_age_legal == Taux{25'000});

    // Chaque levier vaut seul, et entre dans le hash. Écrire la valeur en vigueur change aussi le
    // hash : une clé présente se distingue d'une clé absente.
    for (const char* levier : {"date_application=2027-01-01", "coefficient_seuil=0", "part_avant_age_legal=0",
                               "part_apres_age_legal=100000"}) {
        CAPTURE(levier);
        CHECK(resolve_ok(f, {kPrefixe + levier}).sha256 != en_vigueur.sha256);
    }
    for (const char* date : {"2026-01-01", "2028-07-01", "2028-01-02"}) {
        CAPTURE(date);
        CHECK(has_error(resolve_err(f, {kPrefixe + "date_application=" + date}), ScenarioErrorKind::InvalidValue,
                        kPrefixe + "date_application"));
    }
    for (const auto& [cle, valeur] :
         {std::pair{"coefficient_seuil", "-1"}, std::pair{"part_avant_age_legal", "100001"},
          std::pair{"part_avant_age_legal", "-1"}, std::pair{"part_apres_age_legal", "100001"}}) {
        CAPTURE(cle, valeur);
        CHECK(has_error(resolve_err(f, {kPrefixe + cle + "=" + valeur}), ScenarioErrorKind::InvalidValue,
                        kPrefixe + cle));
    }
    // Le rejeu suit le droit en vigueur : T0 ne peut pas dépasser l'entrée en vigueur.
    const std::string kLevier = kPrefixe + "coefficient_seuil=150000";
    static_cast<void>(resolve_ok(f, {kLevier, "synthetic.t0=2027"}));  // REQUIRE interne
    CHECK(has_error(resolve_err(f, {kLevier, "synthetic.t0=2028"}), ScenarioErrorKind::InvalidValue, "synthetic.t0"));
}

TEST_CASE("réforme de l'ASPA : leviers et date d'effet (J3, tâche 10)", "[fast][scenario]") {
    const TempDir dir;
    const auto f = dir.write("s.toml", "name = \"x\"\n" + required_keys());
    const std::string kPrefixe = "legislation.reforme_aspa.";
    const std::string kEffetKey = kPrefixe + "effet_a_partir_du";

    const auto ok = resolve_ok(f, {kPrefixe + "coefficient_montant_seul=110000", kEffetKey + "=2028-01-01"});
    CHECK(ok.scenario.legislation.reforme_aspa.coefficient_montant_seul == Taux{110'000});
    CHECK(ok.scenario.legislation.reforme_aspa.effet_a_partir_du ==
          Date{std::chrono::year{2028} / std::chrono::January / 1});
    for (const char* levier : {"coefficient_montant_seul=110000", "coefficient_montant_couple=110000", "age=720"}) {
        CAPTURE(levier);
        CHECK(has_error(resolve_err(f, {kPrefixe + levier}), ScenarioErrorKind::MissingKey, kEffetKey));
        static_cast<void>(resolve_ok(f, {kPrefixe + levier, kEffetKey + "=2021-01-01"}));  // REQUIRE interne
    }
    CHECK(has_error(resolve_err(f, {kPrefixe + "age=780", kEffetKey + "=2028-07-01"}), ScenarioErrorKind::InvalidValue,
                    kEffetKey));
    CHECK(has_error(resolve_err(f, {kPrefixe + "age=780", kEffetKey + "=2020-01-01"}), ScenarioErrorKind::InvalidValue,
                    kEffetKey));
    CHECK(has_error(resolve_err(f, {kEffetKey + "=2028-01-01"}), ScenarioErrorKind::MissingKey,
                    kPrefixe + "coefficient_montant_seul"));
    // Le modèle n'examine pas les foyers de moins de 60 ans.
    CHECK(has_error(resolve_err(f, {kPrefixe + "age=719", kEffetKey + "=2028-01-01"}), ScenarioErrorKind::InvalidValue,
                    kPrefixe + "age"));
}

TEST_CASE("scénario : module de départ HasardCale et ses paramètres", "[fast][scenario]") {
    const TempDir dir;
    const auto f = dir.write("min.toml", required_keys());
    CHECK(resolve_ok(f, {"name=\"x\""}).scenario.departure.module == DepartureModule::TauxPlein);
    const ResolvedScenario r = resolve_ok(f, {"name=\"x\"", "departure.module=\"hasard_cale\"",
                                              "departure.hasard.risque_surcote=0.25", "departure.hasard.age_certain=68"});
    CHECK(r.scenario.departure.module == DepartureModule::HasardCale);
    CHECK(r.scenario.departure.hasard.risque_surcote == 0.25);
    CHECK(r.scenario.departure.hasard.age_certain == std::chrono::years{68});
    CHECK(has_error(resolve_err(f, {"name=\"x\"", "departure.module=\"hasard\""}), ScenarioErrorKind::InvalidValue,
                    "departure.module"));
}

TEST_CASE("scénario : emploi des retraités, paramètres et hash", "[fast][scenario]") {
    const TempDir dir;
    const auto f = dir.write("min.toml", required_keys());
    const ResolvedScenario defaut = resolve_ok(f, {"name=\"x\""});
    const ResolvedScenario r = resolve_ok(
        f, {"name=\"x\"", "engine.cumul_emploi.reprise_annual_rates=[0.1, 0.2, 0.3, 0.4]",
            "engine.cumul_emploi.quotite_partielle.min=40"});
    const EngineParams p = engine_params(r.scenario);
    CHECK(p.cumul_emploi.reprise_annual_rates == std::array{0.1, 0.2, 0.3, 0.4});
    CHECK(p.cumul_emploi.quotite_partielle.min == Quotite{40});
    CHECK(p.cumul_emploi.quotite_partielle.max == CumulEmploiParams{}.quotite_partielle.max);
    CHECK(r.sha256 != defaut.sha256);
    CHECK(has_error(resolve_err(f, {"name=\"x\"", "engine.cumul_emploi.quotite_partielle.max=100"}),
                    ScenarioErrorKind::InvalidValue, "engine.cumul_emploi.quotite_partielle"));
}

TEST_CASE("scénario : inaptes et ex-invalides, interrupteur booléen et départs", "[fast][scenario]") {
    const TempDir dir;
    const auto f = dir.write("min.toml", required_keys() + "[engine.labour.inaptitude]\nactive = false\n");
    const ResolvedScenario coupe = resolve_ok(f, {"name=\"x\""});
    CHECK_FALSE(engine_params(coupe.scenario).labour.inaptitude.active);
    const ResolvedScenario defaut = resolve_ok(f, {"name=\"x\"", "engine.labour.inaptitude.active=true"});
    CHECK(engine_params(defaut.scenario).labour.inaptitude.active);
    CHECK(defaut.sha256 != coupe.sha256);

    // Un booléen s'écrit true ou false, sans guillemets : ni 0 ou 1, ni texte.
    for (const char* v : {"0", "1", "1.0", "\"true\""}) {
        INFO(v);
        CHECK(has_error(resolve_err(f, {"name=\"x\"", std::string{"engine.labour.inaptitude.active="} + v}),
                        ScenarioErrorKind::WrongType, "engine.labour.inaptitude.active"));
    }

    // Parts des départs par année de délai : des probabilités, de somme au plus 1.
    const ResolvedScenario r = resolve_ok(f, {"name=\"x\"", "departure.delai_inaptes=[0.5, 0.5, 0, 0, 0]"});
    CHECK(engine_params(r.scenario).departure.delai_inaptes == std::array{0.5, 0.5, 0.0, 0.0, 0.0});
    CHECK(has_error(resolve_err(f, {"name=\"x\"", "departure.delai_inaptes=[0.9, 0.2, 0, 0, 0]"}),
                    ScenarioErrorKind::InvalidValue, "departure.delai_inaptes"));
}

TEST_CASE("scénario : immigration, absente par défaut, fichier obligatoire quand elle ne l'est pas", "[fast][scenario]") {
    const TempDir dir;
    const auto f = dir.write("min.toml", required_keys());
    const ResolvedScenario defaut = resolve_ok(f, {"name=\"x\""});
    CHECK(defaut.scenario.immigration.source == ImmigrationSource::None);
    const std::string fichier = "immigration.file=\"" MICROSIM_PARAMS_DIR "/cibles/population_insee.csv\"";
    // Sans immigration, le fichier est sans objet : il ne change pas le hash.
    CHECK(resolve_ok(f, {"name=\"x\"", fichier}).sha256 == defaut.sha256);
    const ResolvedScenario r = resolve_ok(f, {"name=\"x\"", "immigration.source=\"file\"", fichier});
    CHECK(r.scenario.immigration.source == ImmigrationSource::File);
    CHECK(r.sha256 != defaut.sha256);
    CHECK(has_error(resolve_err(f, {"name=\"x\"", "immigration.source=\"file\""}), ScenarioErrorKind::MissingKey,
                    "immigration.file"));
    CHECK(has_error(resolve_err(f, {"name=\"x\"", "engine.immigration.age_parent.min=10"}),
                    ScenarioErrorKind::InvalidValue, "engine.immigration.age_parent"));
}

TEST_CASE("scénario : calage, désactivé par défaut, contrôlé quand il ne l'est pas", "[fast][scenario]") {
    const TempDir dir;
    const auto f = dir.write("min.toml", required_keys());
    const ResolvedScenario defaut = resolve_ok(f, {"name=\"x\""});
    CHECK(defaut.scenario.calage.params.marges.empty());
    // Sans marge, la section est sans objet : elle ne change pas le hash.
    CHECK(resolve_ok(f, {"name=\"x\"", "calage.rapport_max=9.0"}).sha256 == defaut.sha256);

    const std::string population = "calage.population=\"" MICROSIM_PARAMS_DIR "/cibles/population_insee.csv\"";
    const std::string moments = "calage.moments=\"" MICROSIM_PARAMS_DIR "/cibles/moments.csv\"";
    const std::string marges = "calage.marges=[\"population\", \"pensions\"]";
    const ResolvedScenario r =
        resolve_ok(f, {"name=\"x\"", marges, population, moments, "calage.rapport_max=9.0", "calage.personnes=5000"});
    CHECK(r.scenario.calage.params.marges == std::vector{FamilleMarges::Population, FamilleMarges::Pensions});
    CHECK(r.scenario.calage.params.rapport_max == 9.0);
    CHECK(r.scenario.calage.params.personnes == 5000);
    CHECK(r.sha256 != defaut.sha256);

    const auto erreurs = [&](std::vector<std::string> sets) {
        sets.insert(sets.begin(), "name=\"x\"");
        return resolve_err(f, sets);
    };
    CHECK(has_error(erreurs({marges, moments}), ScenarioErrorKind::MissingKey, "calage.population"));
    CHECK(has_error(erreurs({marges, population}), ScenarioErrorKind::MissingKey, "calage.moments"));
    CHECK(has_error(erreurs({"calage.marges=[\"durees\", \"durees\"]", population, moments}),
                    ScenarioErrorKind::InvalidValue, "calage.marges"));
    CHECK(has_error(erreurs({marges, population, moments, "calage.rapport_min=1.0"}),
                    ScenarioErrorKind::InvalidValue, "calage.rapport_min"));
}

TEST_CASE("schéma : le scénario par défaut commenté est figé et se relit", "[fast][scenario]") {
    // Référence : tests/golden/scenario-defaut.toml (microsim schema), réécrite par
    // scripts/regen-golden.sh : seulement sur décision explicite, expliquée dans le commit.
    const std::string golden = read_bytes(MICROSIM_TESTS_DIR "/golden/scenario-defaut.toml");
    CHECK(schema_text() == golden);

    // Relu avec les clés obligatoires, il donne exactement les défauts.
    const TempDir dir;
    const auto full = dir.write("full.toml", golden);
    const auto minimal = dir.write("min.toml", required_keys());
    const std::vector<std::string> sets{
        "name=\"x\"", "legislation.baremes=\"" MICROSIM_LEGISLATION_DIR "/baremes\"",
        "legislation.hypotheses_macro=\"" MICROSIM_PARAMS_DIR "/hypotheses_macro.csv\"",
        "legislation.fonction_publique=\"" MICROSIM_PARAMS_DIR "/fonction_publique.csv\"",
        "legislation.carriere_longue=\"" MICROSIM_PARAMS_DIR "/carriere_longue.csv\"",
        "legislation.duree_requise_avant_2023=\"" MICROSIM_PARAMS_DIR "/duree_requise_avant_2023.csv\"",
        "legislation.cumul_emploi_retraite=\"" MICROSIM_PARAMS_DIR "/cumul_emploi_retraite.csv\"",
        "legislation.retraite_progressive=\"" MICROSIM_PARAMS_DIR "/retraite_progressive.csv\"",
        "legislation.taux_emploi=\"" MICROSIM_PARAMS_DIR "/taux_emploi.csv\"",
        "legislation.demographie=\"" MICROSIM_PARAMS_DIR "/demographie\""};
    CHECK(resolve_ok(full, sets).sha256 == resolve_ok(minimal, {"name=\"x\""}).sha256);
}

TEST_CASE("forme canonique : flottants au plus court aller-retour", "[fast][scenario]") {
    CHECK(toml_text::format_double(1.0) == "1.0");
    CHECK(toml_text::format_double(0.1) == "0.1");
    CHECK(toml_text::format_double(5e-5) == "5e-05");
    CHECK(toml_text::format_double(-0.0) == "-0.0");
    CHECK(toml_text::quote("a\"b\\c\n") == "\"a\\\"b\\\\c\\u000A\"");
    rc::check("format_double relu donne le même double", [](double x) {
        RC_PRE(std::isfinite(x));
        const std::string s = toml_text::format_double(x);
        double y = 0.0;
        std::from_chars(s.data(), s.data() + s.size(), y);
        RC_ASSERT(std::bit_cast<std::uint64_t>(x) == std::bit_cast<std::uint64_t>(y));
        RC_ASSERT(s.find_first_of(".e") != std::string::npos);
    });
}
