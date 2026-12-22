// Non-régression (SPEC.md § 12, point 6) : sorties de `microsim run` et de
// `microsim compare` sur une petite population, comparées à tests/golden/ avec
// les deux backends législatifs. Le test ne fait que lire tests/golden/ ; la
// régénération est une commande à part (support/golden.hpp, kRegenCommand).

#include "support/golden.hpp"
#include "support/temp_dir.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
namespace fs = std::filesystem;

/// Trois pensions, comme les écrit le panel, et une colonne flottante.
output::TableData pensions_table() {
    output::TableData t;
    t.columns.push_back({"scenario", output::DictData{{0, 0, 0}, {"reference"}}, {}});
    t.columns.push_back({"person_id", output::Int64Data{{4, 9, 12}}, {}});
    t.columns.push_back({"kind", output::DictData{{0, 0, 0}, {"droit_propre"}}, {}});
    t.columns.push_back({"start", output::Date32Data{{-1, 0, 18'262}}, {1, 0, 1}});
    t.columns.push_back({"monthly_amount", output::Int64Data{{104'167, 0, 98'050}}, {}});
    t.columns.push_back({"theta", output::Float64Data{{0.1, 0.2, 0.3}}, {}});
    return t;
}

std::string text_of(const output::TableData& t) {
    const std::vector<std::string_view> omit{"scenario"};
    const auto text = golden_text(t, omit);
    REQUIRE(text.has_value());
    return *text;
}

std::vector<std::int64_t>& amounts(output::TableData& t) {
    return std::get<output::Int64Data>(t.columns[4].values).v;
}

/// Fichiers présents dans les dossiers régénérés, relatifs à tests/golden/.
std::vector<std::string> files_on_disk() {
    std::vector<std::string> names;
    for (const auto dir : {kGoldenRunDir, kGoldenCompareDir}) {
        REQUIRE(fs::is_directory(golden_dir() / dir));
        for (const auto& e : fs::directory_iterator{golden_dir() / dir}) {
            names.push_back(std::string{dir} + "/" + e.path().filename().string());
        }
    }
    std::ranges::sort(names);
    return names;
}

}  // namespace

TEST_CASE("référence : table en texte", "[fast][app][golden]") {
    // Absente (champ vide) distincte de 0 ; colonne flottante nommée, pas écrite.
    CHECK(text_of(pensions_table()) ==
          "# colonne flottante, non figée : theta\n"
          "person_id;kind;start;monthly_amount\n"
          "4;droit_propre;1969-12-31;104167\n"
          "9;droit_propre;;0\n"
          "12;droit_propre;2020-01-01;98050\n");
    const std::vector<std::string_view> unknown{"replication"};
    CHECK_FALSE(golden_text(pensions_table(), unknown).has_value());
}

TEST_CASE("référence : un centime altéré est détecté, ligne à l'appui", "[fast][app][golden]") {
    const std::string expected = text_of(pensions_table());
    CHECK(golden_diff(expected, expected).empty());

    output::TableData altered = pensions_table();
    ++amounts(altered)[0];
    CHECK(golden_diff(expected, text_of(altered)) ==
          "1 ligne(s) disparue(s), 1 ligne(s) apparue(s)\n"
          "- 3: 4;droit_propre;1969-12-31;104167\n"
          "+ 3: 4;droit_propre;1969-12-31;104168\n");
}

TEST_CASE("référence : lignes insérées, dupliquées, permutées, tronquées", "[fast][app][golden]") {
    // Une insertion ne fait pas ressortir les lignes suivantes, seulement décalées.
    CHECK(golden_diff("a\nb\nc\n", "a\nx\nb\nc\n") == "0 ligne(s) disparue(s), 1 ligne(s) apparue(s)\n+ 2: x\n");
    CHECK(golden_diff("a\nb\n", "a\na\nb\n") == "0 ligne(s) disparue(s), 1 ligne(s) apparue(s)\n+ 2: a\n");
    CHECK(golden_diff("a\nb\nc\n", "a\nc\nb\n") == "mêmes lignes, ordre différent à partir de la ligne 2\n");
    CHECK(golden_diff("a\nb\n", "a\nb") == "mêmes lignes, fin de fichier différente\n");
    CHECK(golden_diff("a\nb\nc\nd\n", "a\n", 2) ==
          "3 ligne(s) disparue(s), 0 ligne(s) apparue(s)\n- 2: b\n- 3: c\n- … 1 autres lignes\n");
}

TEST_CASE("non-régression : run et compare redonnent tests/golden, backends Catala et natif", "[slow][app][golden]") {
    const auto backend = GENERATE(scenario::BackendKind::Catala, scenario::BackendKind::Native);
    INFO("backend " << (backend == scenario::BackendKind::Catala ? "Catala" : "natif"));
    INFO("Écart voulu par la tâche en cours : " << kRegenCommand
                                                << ", puis l'expliquer dans le message de commit.");
    const auto files = golden_outputs(backend);
    if (!files) {
        FAIL(files.error());
    }
    std::vector<std::string> names;
    for (const GoldenFile& f : *files) {
        names.push_back(f.name);
        const std::string diff = golden_diff(read_bytes(golden_dir() / f.name), f.text);
        if (!diff.empty()) {
            FAIL_CHECK(f.name << " : " << diff);
        }
    }
    // Ni fichier de référence orphelin, ni table sans référence.
    std::ranges::sort(names);
    CHECK(names == files_on_disk());
}
