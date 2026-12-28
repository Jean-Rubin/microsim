#include "microsim/app/cli.hpp"

#include "microsim/app/compare.hpp"
#include "microsim/app/run.hpp"
#include "microsim/scenario/load.hpp"

#include <charconv>
#include <ostream>
#include <string_view>
#include <vector>

namespace microsim::app {

namespace {

void print_usage(std::ostream& out) {
    out << "Usage :\n"
           "  microsim run <scenario.toml> [--out DIR] [--threads N] [--set clé=valeur]...\n"
           "  microsim compare <reference.toml> <reforme.toml> [--out DIR] [--threads N] [--set clé=valeur]...\n"
           "  microsim resolve <scenario.toml> [--set clé=valeur]...\n"
           "  microsim schema\n"
           "  microsim --version | --help\n"
           "\n"
           "  run      simule le scénario ; sorties dans DIR/<nom>-<hash>/ (DIR = runs par défaut)\n"
           "  compare  simule la référence et la réforme sur la même population (nombres\n"
           "           aléatoires communs) ; écarts appariés dans DIR/<ref>-vs-<reforme>-<hash>/paired/.\n"
           "           Les deux scénarios ne diffèrent que par name et les clés\n"
           "           legislation.reforme_{rg,agirc_arrco,aspa,fp,cumul}.* ;\n"
           "           les --set s'appliquent aux deux\n"
           "  resolve  affiche le scénario résolu sous forme canonique, puis son hash\n"
           "  schema   affiche le scénario par défaut complet, commenté\n"
           "\n"
           "  --set clé=valeur  surcouche d'une clé, valeur en TOML (chaîne entre guillemets)\n"
           "\n"
           "Codes de retour : 0 succès, 1 usage, 2 scénario, 3 simulation, 4 écriture.\n";
}

int code(ExitCode c) {
    return static_cast<int>(c);
}

struct ParsedArgs {
    std::string scenario;
    std::string second;  ///< compare : scénario de réforme
    std::vector<std::string> sets;
    std::optional<std::string> out;
    std::optional<int> threads;
};

/// Arguments de run et resolve. Erreur : message.
std::expected<ParsedArgs, std::string> parse_args(std::span<const std::string> args, bool allow_run_options,
                                                  bool two_scenarios = false) {
    ParsedArgs p;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        auto value = [&]() -> std::optional<std::string> {
            if (i + 1 >= args.size()) {
                return std::nullopt;
            }
            return args[++i];
        };
        if (a == "--set") {
            auto v = value();
            if (!v) {
                return std::unexpected("--set attend clé=valeur");
            }
            p.sets.push_back(*v);
        } else if (allow_run_options && a == "--out") {
            auto v = value();
            if (!v) {
                return std::unexpected("--out attend un dossier");
            }
            p.out = *v;
        } else if (allow_run_options && a == "--threads") {
            auto v = value();
            int n = 0;
            if (!v || std::from_chars(v->data(), v->data() + v->size(), n).ec != std::errc{} || n < 1) {
                return std::unexpected("--threads attend un entier >= 1");
            }
            p.threads = n;
        } else if (a.starts_with("--")) {
            return std::unexpected("option inconnue : " + a);
        } else if (p.scenario.empty()) {
            p.scenario = a;
        } else if (two_scenarios && p.second.empty()) {
            p.second = a;
        } else {
            return std::unexpected("un seul fichier de scénario : " + a);
        }
    }
    if (p.scenario.empty() || (two_scenarios && p.second.empty())) {
        return std::unexpected(two_scenarios ? "deux fichiers de scénario attendus : référence et réforme"
                                             : "fichier de scénario manquant");
    }
    return p;
}

}  // namespace

int main(std::span<const std::string> args, std::ostream& out, std::ostream& err) {
    if (args.empty()) {
        print_usage(err);
        return code(ExitCode::Usage);
    }
    const std::string_view command{args[0]};
    const auto rest = args.subspan(1);
    if (command == "--version") {
        out << "microsim " << MICROSIM_VERSION << '\n';
        return code(ExitCode::Ok);
    }
    if (command == "--help") {
        print_usage(out);
        return code(ExitCode::Ok);
    }
    if (command == "schema") {
        if (!rest.empty()) {
            print_usage(err);
            return code(ExitCode::Usage);
        }
        out << scenario::schema_text();
        return code(ExitCode::Ok);
    }
    if (command == "resolve" || command == "run") {
        auto parsed = parse_args(rest, command == "run");
        if (!parsed) {
            err << "Erreur : " << parsed.error() << "\n\n";
            print_usage(err);
            return code(ExitCode::Usage);
        }
        if (command == "resolve") {
            auto resolved = scenario::resolve_scenario(parsed->scenario, parsed->sets);
            if (!resolved) {
                for (const auto& e : resolved.error()) {
                    err << scenario::describe(e) << '\n';
                }
                return code(ExitCode::Scenario);
            }
            out << resolved->canonical << "# sha256 " << resolved->sha256 << '\n';
            return code(ExitCode::Ok);
        }
        RunRequest req;
        req.scenario = parsed->scenario;
        req.sets = parsed->sets;
        if (parsed->out) {
            req.out_dir = *parsed->out;
        }
        req.threads = parsed->threads;
        const RunResult r = run(req, out, err);
        return code(r.code);
    }
    if (command == "compare") {
        auto parsed = parse_args(rest, true, true);
        if (!parsed) {
            err << "Erreur : " << parsed.error() << "\n\n";
            print_usage(err);
            return code(ExitCode::Usage);
        }
        CompareRequest req;
        req.reference = parsed->scenario;
        req.reform = parsed->second;
        req.sets = parsed->sets;
        if (parsed->out) {
            req.out_dir = *parsed->out;
        }
        req.threads = parsed->threads;
        const RunResult r = compare(req, out, err);
        return code(r.code);
    }
    err << "Commande inconnue : " << command << "\n\n";
    print_usage(err);
    return code(ExitCode::Usage);
}

}  // namespace microsim::app
