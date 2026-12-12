// Point d'entrée de la CLI. Pour l'instant : version et aide.
// La commande `run scenario.toml` arrive à la tâche 10 de docs/plan-J1.md.

#include <cstdlib>
#include <iostream>
#include <span>
#include <string_view>

namespace {

void print_usage(std::ostream& out) {
    out << "Usage : microsim <commande>\n"
           "\n"
           "Commandes :\n"
           "  --version   affiche la version\n"
           "  --help      affiche cette aide\n"
           "  run <scenario.toml>   (à venir)\n";
}

}  // namespace

int main(int argc, char* argv[]) {
    const std::span<char*> args{argv, static_cast<std::size_t>(argc)};

    if (args.size() < 2) {
        print_usage(std::cerr);
        return EXIT_FAILURE;
    }

    const std::string_view command{args[1]};
    if (command == "--version") {
        std::cout << "microsim " << MICROSIM_VERSION << '\n';
        return EXIT_SUCCESS;
    }
    if (command == "--help") {
        print_usage(std::cout);
        return EXIT_SUCCESS;
    }

    std::cerr << "Commande inconnue : " << command << "\n\n";
    print_usage(std::cerr);
    return EXIT_FAILURE;
}
