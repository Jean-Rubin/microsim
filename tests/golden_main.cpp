// microsim_golden : réécrit les sorties de référence de tests/golden/.
// À lancer par scripts/regen-golden.sh, seulement quand la tâche en cours change
// les sorties, et en expliquant l'écart dans le message de commit
// (.claude/rules/tests.md). Le test ne lance jamais cette commande.

#include "support/golden.hpp"

#include "microsim/scenario/load.hpp"

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {

bool ecrire(const std::string& name, const std::string& text) {
    const std::filesystem::path path = microsim::testing::golden_dir() / name;
    std::ofstream os{path, std::ios::binary};
    os << text;
    os.close();
    if (!os) {
        std::cerr << "écriture impossible : " << path.string() << '\n';
        return false;
    }
    std::cout << name << " : " << text.size() << " octets\n";
    return true;
}

}  // namespace

int main() {
    using namespace microsim;
    using namespace microsim::testing;
    namespace fs = std::filesystem;

    // Le Catala est la source du droit. Le natif doit donner les mêmes sorties :
    // sinon, rien n'est écrit.
    const auto catala = golden_outputs(scenario::BackendKind::Catala);
    const auto native = golden_outputs(scenario::BackendKind::Native);
    for (const auto* r : {&catala, &native}) {
        if (!*r) {
            std::cerr << r->error() << '\n';
            return 1;
        }
    }
    bool same = catala->size() == native->size();
    for (std::size_t i = 0; same && i < catala->size(); ++i) {
        if (const std::string d = golden_diff((*catala)[i].text, (*native)[i].text); !d.empty()) {
            std::cerr << (*catala)[i].name << ", Catala (-) contre natif (+) : " << d;
            same = false;
        }
    }
    if (!same) {
        std::cerr << "Les deux backends diffèrent : rien n'est écrit.\n";
        return 1;
    }

    for (const auto dir : {kGoldenRunDir, kGoldenCompareDir}) {
        fs::remove_all(golden_dir() / dir);
        fs::create_directories(golden_dir() / dir);
    }
    for (const GoldenFile& f : *catala) {
        if (!ecrire(f.name, f.text)) {
            return 1;
        }
    }
    // Schéma des scénarios (microsim schema), comparé par tests/scenario/test_scenario.cpp.
    if (!ecrire("scenario-defaut.toml", scenario::schema_text())) {
        return 1;
    }
    return 0;
}
