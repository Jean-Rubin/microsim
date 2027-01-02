#include "microsim/calibration/poids.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace microsim {

namespace {

constexpr int kIterationsMax = 200;
/// Écart relatif toléré, rapporté à la somme des |z| de la marge : bien en deçà de toute tolérance publiée.
constexpr double kPrecision = 1e-10;
/// Une étape de Newton plus courte que ce facteur n'avance plus.
constexpr double kPasMin = 1e-12;

/// F, sa dérivée et sa primitive G, pour la distance logit.
class Logit {
public:
    explicit Logit(const BornesRapport& b) noexcept
        : min_{b.min}, etendue_{b.max - b.min}, pente_{etendue_ / ((1.0 - b.min) * (b.max - 1.0))},
          origine_{std::log((1.0 - b.min) / (b.max - 1.0))} {}

    [[nodiscard]] double rapport(double x) const noexcept { return min_ + etendue_ * sigma(x); }
    [[nodiscard]] double derivee(double x) const noexcept {
        const double s = sigma(x);
        return etendue_ * pente_ * s * (1.0 - s);
    }
    [[nodiscard]] double primitive(double x) const noexcept {
        const double y = pente_ * x + origine_;
        const double softplus = y > 0.0 ? y + std::log1p(std::exp(-y)) : std::log1p(std::exp(y));
        return min_ * x + etendue_ / pente_ * softplus;
    }

private:
    [[nodiscard]] double sigma(double x) const noexcept { return 1.0 / (1.0 + std::exp(-(pente_ * x + origine_))); }

    double min_;
    double etendue_;
    double pente_;
    double origine_;
};

/// Somme compensée (Neumaier). Une somme simple de 43 000 termes se trompe de plus que la baisse attendue du
/// dernier pas : la recherche linéaire le refusait, et le calage échouait à un cheveu de la solution.
class Somme {
public:
    void ajouter(double x) noexcept {
        const double t = total_ + x;
        reste_ += std::abs(total_) >= std::abs(x) ? (total_ - t) + x : (x - t) + total_;
        total_ = t;
    }
    [[nodiscard]] double valeur() const noexcept { return total_ + reste_; }

private:
    double total_ = 0.0;
    double reste_ = 0.0;
};

/// Matrice symétrique pleine, rangée par lignes.
struct Carree {
    std::size_t n;
    std::vector<double> a;

    explicit Carree(std::size_t taille) : n{taille}, a(taille * taille, 0.0) {}
    [[nodiscard]] double& operator()(std::size_t i, std::size_t j) noexcept { return a[i * n + j]; }
};

/// Résout (h + ridge · I) x = b par Cholesky ; faux si la matrice n'est pas définie positive.
bool resoudre(Carree h, double ridge, std::vector<double>& x) {
    const std::size_t n = h.n;
    for (std::size_t j = 0; j < n; ++j) {
        double d = h(j, j) + ridge;
        for (std::size_t k = 0; k < j; ++k) {
            d -= h(j, k) * h(j, k);
        }
        if (!(d > 0.0)) {
            return false;
        }
        h(j, j) = std::sqrt(d);
        for (std::size_t i = j + 1; i < n; ++i) {
            double s = h(i, j);
            for (std::size_t k = 0; k < j; ++k) {
                s -= h(i, k) * h(j, k);
            }
            h(i, j) = s / h(j, j);
        }
    }
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t k = 0; k < i; ++k) {
            x[i] -= h(i, k) * x[k];
        }
        x[i] /= h(i, i);
    }
    for (std::size_t i = n; i-- > 0;) {
        for (std::size_t k = i + 1; k < n; ++k) {
            x[i] -= h(k, i) * x[k];
        }
        x[i] /= h(i, i);
    }
    return true;
}

}  // namespace

bool bornes_valides(const BornesRapport& b) noexcept {
    return b.min >= 0.0 && b.min < 1.0 && b.max > 1.0 && std::isfinite(b.max);
}

std::expected<RapportsCales, EchecPoids> caler_rapports(const Contributions& z, std::span<const double> cibles,
                                                        const BornesRapport& bornes) {
    assert(bornes_valides(bornes));
    const std::size_t m = cibles.size();
    const std::size_t n = z.unites();

    // Valeurs extrêmes de chaque marge, tous les poids étant aux bornes. Échelle : somme des |z|.
    std::vector<double> bas(m, 0.0), haut(m, 0.0), echelle(m, 0.0);
    for (std::size_t u = 0; u < n; ++u) {
        for (const auto& [marge, v] : z.de(u)) {
            assert(marge < m);
            bas[marge] += v * (v > 0.0 ? bornes.min : bornes.max);
            haut[marge] += v * (v > 0.0 ? bornes.max : bornes.min);
            echelle[marge] += std::abs(v);
        }
    }
    std::vector<std::uint32_t> fautives;
    for (std::uint32_t j = 0; j < m; ++j) {
        if (!(echelle[j] > 0.0) || !(cibles[j] > bas[j]) || !(cibles[j] < haut[j])) {
            fautives.push_back(j);
        }
    }
    if (!fautives.empty()) {
        return std::unexpected(EchecPoids{EchecPoidsKind::MargeImpossible, std::move(fautives)});
    }

    // Inconnues : λ, chaque marge étant divisée par son échelle.
    const Logit f{bornes};
    std::vector<double> lambda(m, 0.0), essai(m), pas(m), gradient(m);
    const auto x_de = [&](std::size_t u, const std::vector<double>& l) {
        double x = 0.0;
        for (const auto& [marge, v] : z.de(u)) {
            x += l[marge] * (v / echelle[marge]);
        }
        return x;
    };
    const auto objectif = [&](const std::vector<double>& l) {
        Somme s;
        for (std::size_t u = 0; u < n; ++u) {
            s.ajouter(f.primitive(x_de(u, l)));
        }
        for (std::size_t j = 0; j < m; ++j) {
            s.ajouter(-l[j] * (cibles[j] / echelle[j]));
        }
        return s.valeur();
    };

    double valeur = objectif(lambda);
    for (int iteration = 0; iteration <= kIterationsMax; ++iteration) {
        std::ranges::fill(gradient, 0.0);
        Carree h{m};
        for (std::size_t u = 0; u < n; ++u) {
            const double x = x_de(u, lambda);
            const double g = f.rapport(x);
            const double d = f.derivee(x);
            const auto termes = z.de(u);
            for (const auto& [i, vi] : termes) {
                const double zi = vi / echelle[i];
                gradient[i] += g * zi;
                for (const auto& [j, vj] : termes) {
                    h(i, j) += d * zi * (vj / echelle[j]);
                }
            }
        }
        fautives.clear();
        for (std::uint32_t j = 0; j < m; ++j) {
            gradient[j] -= cibles[j] / echelle[j];
            if (!(std::abs(gradient[j]) <= kPrecision)) {
                fautives.push_back(j);
            }
        }
        if (fautives.empty()) {
            RapportsCales out{.rapports = std::vector<double>(n), .iterations = iteration};
            for (std::size_t u = 0; u < n; ++u) {
                out.rapports[u] = f.rapport(x_de(u, lambda));
            }
            return out;
        }

        // Pas de Newton. Des marges redondantes rendent h singulière : on ajoute ce qu'il faut de diagonale.
        double diagonale = 0.0;
        for (std::size_t j = 0; j < m; ++j) {
            diagonale = std::max(diagonale, h(j, j));
        }
        bool resolu = false;
        for (double ridge = 1e-13 * diagonale; !resolu && ridge <= diagonale; ridge *= 100.0) {
            std::ranges::transform(gradient, pas.begin(), [](double g) { return -g; });
            resolu = resoudre(h, ridge, pas);
        }
        if (!resolu) {
            break;
        }
        double pente = 0.0;
        for (std::size_t j = 0; j < m; ++j) {
            pente += pas[j] * gradient[j];
        }
        // Au voisinage de la solution, la baisse attendue passe sous la précision de l'objectif : la marge
        // d'arrondi évite de refuser le dernier pas.
        const double arrondi = 1e-14 * (std::abs(valeur) + static_cast<double>(n));
        bool avance = false;
        for (double t = 1.0; t >= kPasMin; t *= 0.5) {
            for (std::size_t j = 0; j < m; ++j) {
                essai[j] = lambda[j] + t * pas[j];
            }
            const double v = objectif(essai);
            if (std::isfinite(v) && v <= valeur + 1e-4 * t * pente + arrondi) {
                valeur = v;
                lambda.swap(essai);
                avance = true;
                break;
            }
        }
        if (!avance) {
            break;
        }
    }
    return std::unexpected(EchecPoids{EchecPoidsKind::NonConvergence, std::move(fautives)});
}

std::vector<std::uint32_t> arrondi_systematique(std::span<const double> poids, std::span<const std::uint32_t> ordre,
                                                double u) {
    assert(poids.size() == ordre.size() && u > 0.0 && u < 1.0);
    constexpr double kUnite = 0x1p32;
    std::vector<std::uint32_t> copies(poids.size());
    // Cumul des poids en virgule fixe : entier, donc sans dérive.
    auto cumul = static_cast<std::uint64_t>(u * kUnite);
    for (const std::uint32_t i : ordre) {
        assert(poids[i] >= 0.0 && poids[i] < kUnite);
        const std::uint64_t avant = cumul >> 32U;
        cumul += static_cast<std::uint64_t>(std::llround(poids[i] * kUnite));
        copies[i] = static_cast<std::uint32_t>((cumul >> 32U) - avant);
    }
    return copies;
}

}  // namespace microsim
