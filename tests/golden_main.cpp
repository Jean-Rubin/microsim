// microsim_golden : réécrit les sorties de référence de tests/golden/.
// À lancer par scripts/regen-golden.sh, seulement quand la tâche en cours change
// les sorties, et en expliquant l'écart dans le message de commit
// (.claude/rules/tests.md). Le test ne lance jamais cette commande.

#include "support/golden.hpp"

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>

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
        const fs::path path = golden_dir() / f.name;
        std::ofstream os{path, std::ios::binary};
        os << f.text;
        os.close();
        if (!os) {
            std::cerr << "écriture impossible : " << path.string() << '\n';
            return 1;
        }
        std::cout << f.name << " : " << f.text.size() << " octets\n";
    }
    return 0;
}
