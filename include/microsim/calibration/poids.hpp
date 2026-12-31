#pragma once

// Calage sur marges à rapports de poids bornés, et arrondi des poids (SPEC.md § 4.3, phase 2 ; J5, tâche 9).
//
// Calage (Deville et Särndal, 1992, méthode logit) : parmi les rapports g_u de l'intervalle ]min, max[ qui
// vérifient exactement toutes les marges, Σ_u g_u z_um = cible_m, ceux qui s'écartent le moins de 1, au sens
// de la distance logit. La solution s'écrit g_u = F(Σ_m λ_m z_um), F croissante de ]min, max[ et F(0) = 1.
// Les λ minimisent une fonction convexe : Newton, avec recherche linéaire, converge dès que les marges sont
// compatibles, d'où qu'il parte. En série, donc le même résultat quel que soit le nombre de threads.
//
// Arrondi systématique : un seul tirage pour toute la population. Le nombre de copies d'une unité est l'un
// des deux entiers qui encadrent son poids, d'espérance égale à ce poids ; le total est l'un des deux
// entiers qui encadrent la somme des poids. Des unités voisines dans l'ordre donné se compensent : trier par
// âge réduit le bruit sur les effectifs par âge.

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace microsim {

struct TermeMarge {
    std::uint32_t marge;
    double valeur;
};

/// Matrice creuse z : les termes de chaque unité, dans l'ordre des unités.
class Contributions {
public:
    /// Ajoute un terme à l'unité en cours.
    void ajouter(std::uint32_t marge, double valeur) { termes_.push_back({marge, valeur}); }
    void fermer_unite() { fins_.push_back(termes_.size()); }

    [[nodiscard]] std::size_t unites() const noexcept { return fins_.size(); }
    [[nodiscard]] std::span<const TermeMarge> de(std::size_t unite) const noexcept {
        const std::size_t debut = unite == 0 ? 0 : fins_[unite - 1];
        return std::span<const TermeMarge>{termes_}.subspan(debut, fins_[unite] - debut);
    }

private:
    std::vector<TermeMarge> termes_;
    std::vector<std::size_t> fins_;
};

/// Bornes du rapport entre le poids calé et le poids de départ, commun à toutes les unités.
struct BornesRapport {
    double min = 0.0;  ///< dans [0, 1[
    double max = 0.0;  ///< supérieur à 1, fini
};
[[nodiscard]] bool bornes_valides(const BornesRapport& b) noexcept;

enum class EchecPoidsKind : std::uint8_t {
    MargeImpossible,  ///< hors d'atteinte à elle seule, même avec tous les poids aux bornes, ou sans unité
    NonConvergence,   ///< marges incompatibles entre elles dans ces bornes
};
struct EchecPoids {
    EchecPoidsKind kind;
    std::vector<std::uint32_t> marges;  ///< impossibles, ou encore hors de leur cible
};

struct RapportsCales {
    std::vector<double> rapports;  ///< par unité, dans les bornes
    int iterations = 0;
};

/// Précondition : bornes_valides(bornes), marges dans [0, cibles.size()[ (assertions).
[[nodiscard]] std::expected<RapportsCales, EchecPoids> caler_rapports(const Contributions& z,
                                                                      std::span<const double> cibles,
                                                                      const BornesRapport& bornes);

/// Nombre de copies de chaque unité. `ordre` : permutation des unités ; `u` : tirage uniforme dans ]0, 1[.
/// Les poids, positifs, sont lus au 2⁻³² près : la somme et l'espérance sont alors exactes.
[[nodiscard]] std::vector<std::uint32_t> arrondi_systematique(std::span<const double> poids,
                                                              std::span<const std::uint32_t> ordre, double u);

}  // namespace microsim
