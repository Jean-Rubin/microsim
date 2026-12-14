// Point d'entrée de la CLI (SPEC.md § 10, tâche 10). La logique vit dans
// microsim_app (src/app/), appelée aussi par les tests.

#include "microsim/app/cli.hpp"

#include <cstddef>
#include <iostream>
#include <span>
#include <string>
#include <vector>

int main(int argc, char* argv[]) {
    const std::span<char*> raw{argv, static_cast<std::size_t>(argc)};
    std::vector<std::string> args;
    for (std::size_t i = 1; i < raw.size(); ++i) {
        args.emplace_back(raw[i]);
    }
    return microsim::app::main(args, std::cout, std::cerr);
}
