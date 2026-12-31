#include "microsim/population/immigration.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <variant>

namespace microsim {

std::vector<double> arrivees_positives(std::span<const double> soldes) {
    // Régression monotone du cumul : les blocs voisins qui décroissent prennent leur moyenne commune.
    struct Bloc {
        double somme;
        std::size_t n;
        [[nodiscard]] double moyenne() const noexcept { return somme / static_cast<double>(n); }
    };
    std::vector<Bloc> blocs;
    double cumul = 0.0;
    for (const double x : soldes) {
        cumul += x;
        Bloc b{cumul, 1};
        while (!blocs.empty() && blocs.back().moyenne() >= b.moyenne()) {
            b.somme += blocs.back().somme;
            b.n += blocs.back().n;
            blocs.pop_back();
        }
        blocs.push_back(b);
    }
    std::vector<double> out(soldes.size(), 0.0);
    double avant = 0.0;
    std::size_t i = 0;
    for (const Bloc& b : blocs) {
        const double niveau = std::max(0.0, b.moyenne());
        out[i] = niveau - avant;
        avant = niveau;
        i += b.n;
    }
    return out;
}

FluxMigratoires::FluxMigratoires(Year t0, double population_t0, const std::vector<Annee>& soldes)
    : t0_{t0}, population_t0_{population_t0} {
    assert(!soldes.empty() && population_t0 > 0.0);
    // Au-delà de la dernière année publiée, une génération née après elle a toute sa vie sous le même profil :
    // les arrivées ne changent plus une fois ces générations arrivées à l'âge maximal.
    const std::size_t n_annees = soldes.size() + kAges;
    arrivees_.assign(n_annees, Annee{});
    const auto solde = [&](std::size_t annee, std::size_t sexe, std::size_t age) {
        return soldes[std::min(annee, soldes.size() - 1)][sexe][age];
    };
    std::vector<double> vie;
    for (std::size_t s = 0; s < 2; ++s) {
        // Une génération : les couples (année, âge) de même différence, à partir de t0 ou de la naissance.
        const auto generation = [&](std::size_t annee, std::size_t age) {
            vie.clear();
            for (std::size_t a = age; a < kAges; ++a) {
                vie.push_back(solde(annee + a - age, s, a));
            }
            const std::vector<double> x = arrivees_positives(vie);
            for (std::size_t k = 0; k < x.size() && annee + k < n_annees; ++k) {
                arrivees_[annee + k][s][age + k] = x[k];
            }
        };
        for (std::size_t age = kAges - 1; age > 0; --age) {
            generation(0, age);
        }
        for (std::size_t annee = 0; annee < n_annees; ++annee) {
            generation(annee, 0);
        }
    }
}

std::expected<FluxMigratoires, std::string> flux_migratoires(std::span<const Moment> cibles, Year t0) {
    using Annee = FluxMigratoires::Annee;
    const auto an = [](Year y) { return std::to_string(static_cast<int>(y)); };
    double population = 0.0;
    std::map<Year, double> totaux;
    std::map<Year, Annee> details;
    for (const Moment& m : cibles) {
        const Count* n = std::get_if<Count>(&m.valeur);
        if (m.nom == "population_1er_janvier" && m.annee == t0 && m.sexe && n != nullptr) {
            population += static_cast<double>(n->value());
        }
        if (m.nom != "solde_migratoire") {
            continue;
        }
        if (n == nullptr) {
            return std::unexpected("solde_migratoire " + an(m.annee) + " : effectif attendu");
        }
        const auto x = static_cast<double>(n->value());
        if (!m.sexe) {
            totaux[m.annee] = x;
            continue;
        }
        if (m.age_min != m.age_max || m.age_max > FluxMigratoires::kAgeMax) {
            return std::unexpected("solde_migratoire " + an(m.annee) + " : une ligne par âge, de 0 à " +
                                   std::to_string(FluxMigratoires::kAgeMax) + " ans");
        }
        details.try_emplace(m.annee, Annee{})
            .first->second[sex_index(*m.sexe)][static_cast<std::size_t>(m.age_min)] = x;
    }
    if (population <= 0.0) {
        return std::unexpected("population_1er_janvier " + an(t0) + " absente");
    }
    if (details.empty()) {
        return std::unexpected("solde_migratoire par sexe et âge absent");
    }
    const Annee& profil = details.begin()->second;
    double total_profil = 0.0;
    for (const auto& par_age : profil) {
        for (const double x : par_age) {
            total_profil += x;
        }
    }
    std::vector<Annee> soldes;
    for (Year y = t0; y <= std::max(t0, details.rbegin()->first); y += std::chrono::years{1}) {
        if (const auto d = details.find(y); d != details.end()) {
            soldes.push_back(d->second);
        } else if (const auto t = totaux.find(y); t != totaux.end() && total_profil > 0.0) {
            Annee a = profil;
            for (auto& par_age : a) {
                for (double& x : par_age) {
                    x *= t->second / total_profil;
                }
            }
            soldes.push_back(a);
        } else {
            return std::unexpected("solde_migratoire " + an(y) + " absent");
        }
    }
    return FluxMigratoires{t0, population, soldes};
}

}  // namespace microsim
