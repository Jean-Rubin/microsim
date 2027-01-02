#pragma once

// Démographie observée et projetée par l'Insee (J5, tâche 8) : mortalité, fécondité, situation
// conjugale au 1er janvier 2020. Sources et choix : docs/sources-J5.md, § 11 ; écarts : EAD-083 à 086.
//
// Un taux est défini pour l'âge atteint dans l'année (année − année de naissance), comme les projections
// de l'Insee et comme l'alignement (engine/alignment.hpp) : le risque est constant du 1er janvier au
// 31 décembre. Sans fichier, les tables sont vides et les lois analytiques des paramètres du moteur valent.

#include "microsim/population/enums.hpp"
#include "microsim/types.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace microsim {

struct DiplomeParams;

/// Risques annuels de décès, par sexe, diplôme, année et âge atteint.
class TauxMortalite {
public:
    static constexpr int kAgeMax = 110;  // vaut aussi au-delà
    static constexpr std::size_t kAges = static_cast<std::size_t>(kAgeMax) + 1;
    using ParAge = std::array<double, kAges>;
    /// [sexe][année − première année] : quotients de l'ensemble de la population.
    using Quotients = std::array<std::vector<ParAge>, 2>;
    /// [sexe][âge atteint][diplôme] : quotients dont seuls les rapports comptent.
    using ParDiplome = std::array<std::array<std::array<double, 3>, kAges>, 2>;

    /// Première année où la part de chaque diplôme suit les décès : avant, elle est celle de DiplomeParams,
    /// tirée d'enquêtes de 2020 et 2021, donc de survivants.
    static constexpr int kAnneeDiplomes = 2020;

    TauxMortalite() = default;
    /// Répartit chaque quotient entre les diplômes d'une génération, selon `par_diplome`, sans changer sa
    /// moyenne : les parts des diplômes parmi les survivants avancent d'année en année.
    TauxMortalite(int premiere_annee, const Quotients& quotients, const ParDiplome& par_diplome,
                  const DiplomeParams& diplomes);

    [[nodiscard]] bool vide() const noexcept { return n_annees_ == 0; }
    /// Les années hors du fichier prennent la première ou la dernière.
    [[nodiscard]] double risque(Sex s, Diploma d, int annee, int age_atteint) const noexcept {
        assert(!vide() && age_atteint >= 0);
        const int y = std::clamp(annee - premiere_, 0, n_annees_ - 1);
        return risques_[indice(sex_index(s), static_cast<std::size_t>(d), static_cast<std::size_t>(y),
                               static_cast<std::size_t>(std::min(age_atteint, kAgeMax)))];
    }

private:
    [[nodiscard]] std::size_t indice(std::size_t s, std::size_t d, std::size_t y, std::size_t a) const noexcept {
        return ((s * 3 + d) * static_cast<std::size_t>(n_annees_) + y) * kAges + a;
    }

    int premiere_ = 0;
    int n_annees_ = 0;
    std::vector<double> risques_;
};

/// Taux de fécondité par année et âge atteint, et risque d'accouchement qui les redonne.
class TauxFecondite {
public:
    static constexpr int kAgeMin = 15;
    static constexpr int kAgeMax = 50;
    static constexpr std::size_t kAges = static_cast<std::size_t>(kAgeMax - kAgeMin) + 1;
    static constexpr std::size_t kRangs = 4;  // déjà 0, 1, 2, 3 enfants ou plus
    using ParAge = std::array<double, kAges>;

    /// Comment le risque dépend de la mère, à taux moyen donné.
    struct Repartition {
        double en_couple;
        double hors_couple;
        std::array<double, kRangs> rang;
        double jumeaux;       // part des accouchements doubles
        double delai_annees;  // délai minimal entre deux accouchements
    };

    TauxFecondite() = default;
    /// `naissances` : enfants par femme, [année − première année][âge]. `part_en_couple` : part des femmes
    /// de chaque âge atteint qui vivent en couple. Pour chaque génération, la répartition des femmes par
    /// nombre d'enfants avance d'année en année ; le risque de base est celui qui redonne le taux.
    TauxFecondite(int premiere_annee, const std::vector<ParAge>& naissances, const ParAge& part_en_couple,
                  const Repartition& repartition);

    [[nodiscard]] bool vide() const noexcept { return base_.empty(); }
    /// Risque annuel, à multiplier par ceux de la vie en couple et du rang ; nul hors des âges féconds.
    [[nodiscard]] double base(int annee, int age_atteint) const noexcept {
        if (age_atteint < kAgeMin || age_atteint > kAgeMax) {
            return 0.0;
        }
        const auto y = std::clamp(annee - premiere_, 0, static_cast<int>(base_.size()) - 1);
        return base_[static_cast<std::size_t>(y)][static_cast<std::size_t>(age_atteint - kAgeMin)];
    }

private:
    int premiere_ = 0;
    std::vector<ParAge> base_;
};

/// Population par sexe, âge révolu et situation conjugale à T0.
struct SituationConjugale {
    static constexpr int kAgeMax = 105;  // « 105 ans ou plus »
    static constexpr std::size_t kAges = static_cast<std::size_t>(kAgeMax) + 1;

    struct Effectifs {
        double maries = 0.0;  // et pacsés
        double union_libre = 0.0;
        double veufs = 0.0;
        double divorces = 0.0;
        double celibataires = 0.0;

        [[nodiscard]] double en_couple() const noexcept { return maries + union_libre; }
        [[nodiscard]] double total() const noexcept { return en_couple() + veufs + divorces + celibataires; }
    };
    std::array<std::array<Effectifs, kAges>, 2> par_sexe{};  // Male, Female

    /// Effectifs inventés, qui donnent toutes les situations à tous les âges adultes : pour les essais.
    constexpr SituationConjugale() {
        for (std::size_t s = 0; s < 2; ++s) {
            for (int a = 0; a <= kAgeMax; ++a) {
                const double adulte = a >= 18 ? 1.0 : 0.0;
                // Autant de personnes à chaque âge jusqu'à 60 ans, puis de moins en moins.
                const double poids = a <= 60 ? 1.0 : a < 100 ? 1.0 - 0.0245 * (a - 60) : 0.02;
                const double veufs = adulte * (a < 50 ? 0.02 : 0.02 + 0.008 * (a - 50)) * (s == 0 ? 0.5 : 1.0);
                const double union_libre = adulte * 0.15;
                const double maries = adulte * (0.60 - 0.9 * veufs);
                const double divorces = adulte * (s == 0 ? 0.08 : 0.14);  // des divorcés se sont remariés
                par_sexe[s][static_cast<std::size_t>(a)] = {
                    .maries = poids * maries,
                    .union_libre = poids * union_libre,
                    .veufs = poids * veufs,
                    .divorces = poids * divorces,
                    .celibataires = poids * (1.0 - maries - union_libre - veufs - divorces),
                };
            }
        }
    }

    [[nodiscard]] const Effectifs& de(Sex s, int age) const noexcept {
        return par_sexe[sex_index(s)][static_cast<std::size_t>(std::clamp(age, 0, kAgeMax))];
    }
};

/// Contenu du dossier params/demographie.
struct Demographie {
    int premiere_annee = 0;  // des quotients et des taux de fécondité
    TauxMortalite::Quotients quotients;
    TauxMortalite::ParDiplome par_diplome{};
    std::vector<TauxFecondite::ParAge> naissances;
    SituationConjugale situation;

    /// Part des femmes de chaque âge atteint qui vivent en couple, selon `situation`.
    [[nodiscard]] TauxFecondite::ParAge part_en_couple() const noexcept;
};

struct DemographieError {
    std::filesystem::path fichier;
    std::size_t ligne = 0;
    std::string message;
};

/// Lit mortalite.csv, mortalite_diplome.csv, fecondite.csv et situation_conjugale.csv.
[[nodiscard]] std::expected<Demographie, DemographieError> charger_demographie(const std::filesystem::path& dossier);

/// Fécondité qui répartit les femmes selon leurs enfants. Sans année, aucune femme n'a d'enfant.
struct Maternites {
    int premiere_annee = 0;
    /// Enfants par femme, [année − première année][âge atteint − TauxFecondite::kAgeMin].
    std::vector<TauxFecondite::ParAge> naissances;
    std::array<double, TauxFecondite::kRangs> rang{};  // risque relatif selon les enfants déjà nés
    double jumeaux = 0.0;
};

struct EngineParams;
/// Fécondité de `d`, répartie entre les femmes comme le fait le moteur.
[[nodiscard]] Maternites maternites(const Demographie& d, const EngineParams& params);
/// Branche les tables de `d` dans les paramètres du moteur.
void brancher_demographie(EngineParams& params, const Demographie& d);

}  // namespace microsim
