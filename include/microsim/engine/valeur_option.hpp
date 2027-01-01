#pragma once

// Valeur d'un départ à chaque date candidate (module ValeurOption, SPEC.md § 5.3 ; J5, tâche 11),
// d'après le modèle de Stock et Wise tel que l'écrivent Bachelet, Beffy et Blanchet (« Projeter
// l'impact des réformes des retraites sur l'activité des 55 ans et plus », Économie et Statistique
// n° 441-442, 2011, p. 128 et 132). Vue du jour a, la valeur d'un départ le jour R est
//
//   U(a, R) = ∫[a, R[ e^(−ρ(u−a)) s(u|a) w(u)^(1−γ) du + ∫[R, ω[ e^(−ρ(u−a)) s(u|a) (κ(u) p(u))^(1−γ) du
//
// w : revenu d'avant le départ (salaire, allocation de chômage, ou rien) ; p : pensions ; s : survie ;
// ρ : escompte ; γ : aversion ; κ : préférence pour le loisir, qui croît avec l'âge. Le facteur commun
// 1/(1−γ) est omis : il ne change aucun classement, puisque γ < 1.
//
// Calculs exacts, sans pas de temps : le risque de décès est constant par année civile (comme celui de
// la table de mortalité), les revenus aussi, et les pensions par morceaux.
//
// Ce fichier ne connaît ni le droit, ni la population : le module (departure.cpp) lui donne des revenus
// et des pensions en euros constants.

#include "microsim/engine/transition_params.hpp"
#include "microsim/rng/philox.hpp"
#include "microsim/types.hpp"

#include <array>
#include <cstddef>
#include <vector>

namespace microsim {

/// κ de la personne à 60 ans : loi log-normale, de médiane et de premier centile donnés par sexe. Un seul
/// tirage, permanent (flux ValeurOption, année 0).
[[nodiscard]] double preference_loisir(const ValeurOptionParams& params, rng::Seed seed, rng::Replication replication,
                                       PersonId p, Sex sexe) noexcept;

/// Pensions mensuelles d'un départ, en euros constants : des montants qui s'ajoutent, chacun de `debut`
/// (inclus) à `fin` (exclue), en années depuis l'origine du calcul.
class FluxPensions {
public:
    /// Au plus kMax montants. Un montant nul, ou une période vide, est ignoré.
    void ajouter(double debut, double montant) noexcept { ajouter(debut, kSansFin, montant); }
    void ajouter(double debut, double fin, double montant) noexcept;

    struct Montant {
        double debut;
        double fin;
        double valeur;
    };
    [[nodiscard]] std::size_t size() const noexcept { return n_; }
    [[nodiscard]] const Montant& operator[](std::size_t i) const noexcept { return montants_[i]; }

    static constexpr double kSansFin = 1e9;

private:
    static constexpr std::size_t kMax = 4;
    std::array<Montant, kMax> montants_{};
    std::size_t n_ = 0;
};

/// Valeurs des départs d'une personne, vues d'une origine fixe (un 1er janvier). Réutilisable d'une
/// personne à l'autre, sans allocation une fois ses tableaux établis.
class ValeurDepart {
public:
    /// `kappa` : préférence pour le loisir à 60 ans.
    void preparer(const ValeurOptionParams& params, const MortalityParams& mortalite, Sex sexe, Diploma diplome,
                  Date naissance, Year origine, double kappa);

    /// Revenu mensuel moyen de l'année `origine` + i, en euros constants, tant que la personne n'est pas
    /// partie. Années dans l'ordre, à partir de i = 0.
    void revenu(double mensuel);

    /// Utilité actualisée des revenus de l'origine à l'instant x, dans une année dont le revenu est donné
    /// ou au 1er janvier qui suit la dernière.
    [[nodiscard]] double avant(double x) const noexcept;
    /// Utilité actualisée des pensions.
    [[nodiscard]] double apres(const FluxPensions& pensions) const noexcept;
    /// Valeur d'un départ à l'instant x.
    [[nodiscard]] double valeur(double x, const FluxPensions& pensions) const noexcept {
        return avant(x) + apres(pensions);
    }

private:
    /// Poids d'un euro d'utilité touché sans cesse de l'instant x à la mort, κ compris.
    [[nodiscard]] double rente(double x) const noexcept;

    double exposant_ = 0.5;   // 1 − γ
    double poids_loisir_ = 0.0;  // κ(60)^(1−γ)
    // Par année i : taux d'extinction (décès et escompte), et facteur au 1er janvier.
    std::vector<double> taux_;
    std::vector<double> facteur_;
    // Les mêmes pour les pensions, que la hausse de κ avec l'âge augmente, et la rente au 1er janvier.
    std::vector<double> taux_loisir_;
    std::vector<double> facteur_loisir_;
    std::vector<double> rente_;
    // Revenus : utilité d'une année, et cumul actualisé au 1er janvier.
    std::vector<double> utilite_;
    std::vector<double> cumul_;
};

}  // namespace microsim
