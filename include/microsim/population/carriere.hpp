#pragma once

// Loi de carrière (J5, tâche 7) : diplôme, transitions du marché du travail, salaires. Une seule loi pour le
// passé, que tire le générateur (population/synthetic.hpp), et pour la simulation (module
// Transitions, engine/transitions.hpp).
//
// Risques proportionnels, annuels :
//
//   risque(i → j) = annual_rates[i][j] × âge × diplôme × sexe × ancienneté × enfants(situation, année)
//                   × inaptitude(état, année) × accès(sexe, année, âge)
//
// Le dernier facteur ne porte que sur l'accès à l'emploi. Il est calculé au chargement
// (population/acces_emploi.hpp) pour que les taux d'emploi suivent ceux de l'enquête Emploi, par sexe
// et par âge, jusqu'en 2019 ; il est constant ensuite. Celui des enfants (J5, tâche 10 bis) ne vaut que pour
// les mères : il freine leur accès à l'emploi et hâte leur passage à l'inactivité. L'accès calculé en tient
// compte : il répartit l'emploi entre les femmes, sans en changer le total. De même pour les inaptes et les
// ex-invalides (J5, tâche 13 ter), dont l'emploi plus rare est compensé par celui des autres ; une fois la pension
// d'invalidité ouverte, les risques de l'invalide lui sont propres (InaptitudeParams::taux_invalide).

#include "microsim/population/enums.hpp"
#include "microsim/population/inaptitude.hpp"
#include "microsim/population/synthetic_params.hpp"
#include "microsim/types.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <optional>
#include <vector>

namespace microsim {

/// Diplôme le plus élevé, par sexe et génération : poids de None (aucun, brevet), Secondary (CAP, BEP,
/// baccalauréat) et Higher (bac + 2 et au-delà). Insee, enquête Emploi 2020, et recensement de 2021 pour
/// les 65 ans et plus (docs/sources-J5.md, § 10).
struct DiplomeParams {
    static constexpr std::size_t kCuts = 4;
    using Poids = std::array<double, 3>;

    /// Première génération de chaque tranche, à partir de la deuxième.
    std::array<int, kCuts> generation_cuts{1956, 1966, 1976, 1986};
    std::array<std::array<Poids, kCuts + 1>, 2> poids{{
        {{{0.389, 0.403, 0.208}, {0.264, 0.480, 0.256}, {0.201, 0.458, 0.341}, {0.149, 0.427, 0.424}, {0.131, 0.411, 0.458}}},
        {{{0.530, 0.319, 0.151}, {0.301, 0.428, 0.271}, {0.179, 0.413, 0.408}, {0.137, 0.354, 0.509}, {0.109, 0.363, 0.528}}},
    }};

    [[nodiscard]] const Poids& de(Sex s, int generation) const noexcept {
        std::size_t k = 0;
        while (k < kCuts && generation >= generation_cuts[k]) {
            ++k;
        }
        return poids[sex_index(s)][k];
    }
};

/// Loi normale centrée réduite, à partir de deux uniformes de ]0, 1[ (Box-Muller).
[[nodiscard]] inline double tirer_normale(double u1, double u2) noexcept {
    return std::sqrt(-2.0 * std::log(u1)) * std::cos(2.0 * std::numbers::pi * u2);
}

/// Diplôme de poids `w`, par inversion de u, dans [0, 1).
[[nodiscard]] constexpr Diploma tirer_diplome(const DiplomeParams::Poids& w, double u) noexcept {
    const double cible = u * (w[0] + w[1] + w[2]);
    if (cible < w[0]) {
        return Diploma::None;
    }
    return cible < w[0] + w[1] || w[2] <= 0.0 ? Diploma::Secondary : Diploma::Higher;
}

/// Multiplicateur de l'accès à l'emploi par sexe, année et âge atteint dans l'année. Vide : 1 partout.
class AccesEmploi {
public:
    static constexpr int kAgeMin = 14;
    static constexpr int kAgeMax = 54;  // au-delà, valeur de cet âge : les départs brouillent les taux
    static constexpr std::size_t kAges = kAgeMax - kAgeMin + 1;

    AccesEmploi() = default;
    AccesEmploi(int premiere, int derniere)
        : premiere_{premiere},
          derniere_{derniere},
          valeurs_(2 * kAges * static_cast<std::size_t>(derniere - premiere + 1), 1.0) {}

    [[nodiscard]] double operator()(Sex s, int annee, int age) const noexcept {
        return valeurs_.empty() ? 1.0 : valeurs_[indice(s, annee, age)];
    }
    void fixer(Sex s, int annee, int age, double m) noexcept { valeurs_[indice(s, annee, age)] = m; }
    [[nodiscard]] bool vide() const noexcept { return valeurs_.empty(); }

private:
    [[nodiscard]] std::size_t indice(Sex s, int annee, int age) const noexcept {
        const auto y = static_cast<std::size_t>(std::clamp(annee, premiere_, derniere_) - premiere_);
        const auto a = static_cast<std::size_t>(std::clamp(age, kAgeMin, kAgeMax) - kAgeMin);
        return (y * 2U + sex_index(s)) * kAges + a;
    }

    int premiere_ = 0;
    int derniere_ = 0;
    std::vector<double> valeurs_;
};

/// Enfants d'une mère au 1er janvier : combien en a-t-elle eus (1, 2, 3 ou plus), et quel âge a le plus jeune
/// (moins de 3 ans, 3 à 5, 6 à 17). Sans enfant, ou le plus jeune majeur : `kSans`. Vaut toute l'année.
class SituationEnfants {
public:
    static constexpr std::size_t kSans = 0;
    static constexpr std::size_t kNombre = 10;  // kSans compris

    constexpr SituationEnfants() = default;
    /// `enfants` : nés avant le 1er janvier ; `age_dernier` : âge du plus jeune ce jour-là.
    constexpr SituationEnfants(int enfants, int age_dernier) noexcept
        : v_{enfants <= 0 || age_dernier >= 18
                 ? kSans
                 : 1U + 3U * static_cast<std::size_t>(std::min(enfants, 3) - 1) +
                       (age_dernier < 3 ? 0U : age_dernier < 6 ? 1U : 2U)} {}

    [[nodiscard]] constexpr std::size_t index() const noexcept { return v_; }
    [[nodiscard]] static constexpr SituationEnfants de_index(std::size_t i) noexcept {
        SituationEnfants e;
        e.v_ = i;
        return e;
    }

private:
    std::size_t v_ = kSans;
};

/// Multiplicateurs de l'accès à l'emploi et du passage à l'inactivité.
struct FacteurEnfants {
    double acces = 1.0;
    double retrait = 1.0;
};

/// Effet des enfants sur l'activité de leur mère. `chances` : rapport des chances d'être active, à
/// caractéristiques données, d'une mère et d'une femme sans enfant, de 25 à 49 ans (Dares Analyses n° 2010-027,
/// enquêtes Emploi ; docs/sources-J5.md, § 14). Les exposants et les facteurs d'âge en font des risques : réglés
/// sur les taux d'activité que la même source publie par situation, de 1975 à 2008.
struct EffetEnfants {
    static constexpr std::size_t kAnnees = 5;
    /// Linéaire entre ces années, constant en dehors.
    std::array<int, kAnnees> annees{1976, 1985, 1994, 1998, 2007};
    /// Par année ; dans l'ordre de SituationEnfants, sans kSans : 1, 2, 3 enfants ou plus × âge du plus jeune.
    std::array<std::array<double, SituationEnfants::kNombre - 1>, kAnnees> chances{{
        {0.565, 0.762, 0.809, 0.223, 0.288, 0.435, 0.079, 0.126, 0.245},
        {0.601, 0.743, 0.858, 0.270, 0.388, 0.522, 0.089, 0.122, 0.224},
        {0.659, 0.829, 0.951, 0.352, 0.555, 0.695, 0.083, 0.173, 0.322},
        {0.623, 0.895, 0.938, 0.164, 0.408, 0.700, 0.075, 0.179, 0.304},
        {0.463, 0.789, 0.948, 0.157, 0.474, 0.743, 0.063, 0.197, 0.341},
    }};
    double exposant_acces = 0.8;
    double exposant_retrait = 1.0;
    /// Multiplicateurs de ces deux risques selon l'âge du plus jeune : moins de 3 ans, 3 à 5, 6 à 17.
    std::array<double, 3> acces_age{1.0, 2.6, 0.36};
    std::array<double, 3> retrait_age{2.5, 0.8, 0.55};

    [[nodiscard]] FacteurEnfants facteur(Sex s, SituationEnfants e, int annee) const noexcept {
        if (s != Sex::Female || e.index() == SituationEnfants::kSans) {
            return {};
        }
        std::size_t k = 0;
        while (k < kAnnees && annee >= annees[k]) {
            ++k;
        }
        const std::size_t i = e.index() - 1;
        double c = chances[k == 0 ? 0 : k - 1][i];
        if (k > 0 && k < kAnnees) {
            const double f = static_cast<double>(annee - annees[k - 1]) / (annees[k] - annees[k - 1]);
            c = (1.0 - f) * c + f * chances[k][i];
        }
        return {acces_age[i % 3] * std::pow(c, exposant_acces), retrait_age[i % 3] * std::pow(c, -exposant_retrait)};
    }
};

/// Une ligne par état d'origine, une colonne par état de destination (indices career_index). La
/// retraite est hors matrice : on n'en revient pas par ce marché.
using RateMatrix = std::array<TransitionRow, kCareerStateCount>;

struct LabourParams {
    /// Risque annuel de base de l'état i vers l'état j. La diagonale est un
    /// changement d'emploi (nouvel épisode, nouveau salaire) : nulle hors emploi.
    /// Le chômage indemnisé ne suit qu'un emploi (colonne nulle hors emploi).
    /// Un fonctionnaire quitte rarement son emploi, et ne change pas de catégorie.
    RateMatrix annual_rates{{
        // Priv  FpSed  FpAct  UnCmp  UnUnc  Sick   Stud   Inact
        {0.080, 0.0008, 0.0002, 0.050, 0.010, 0.010, 0.000, 0.020},  // EmploymentPrivate
        {0.002, 0.030, 0.000, 0.001, 0.0005, 0.002, 0.000, 0.003},   // EmploymentFpSedentaire
        {0.002, 0.000, 0.030, 0.001, 0.0005, 0.002, 0.000, 0.003},   // EmploymentFpActive
        {0.900, 0.032, 0.008, 0.000, 0.050, 0.020, 0.010, 0.050},    // UnemploymentCompensated
        {0.600, 0.032, 0.008, 0.000, 0.000, 0.020, 0.010, 0.150},    // UnemploymentUncompensated
        {0.800, 0.032, 0.008, 0.000, 0.100, 0.000, 0.000, 0.200},    // SicknessDisability
        {0.500, 0.032, 0.008, 0.000, 0.080, 0.000, 0.000, 0.030},    // Studies
        {0.120, 0.0064, 0.0016, 0.000, 0.030, 0.005, 0.005, 0.000},    // Inactivity
    }};

    /// Multiplicateur par tranche d'âge : [.., cut0), [cut0, cut1), [cut1, cut2), [cut2, ..).
    std::array<int, 3> age_cuts{25, 50, 60};
    std::array<double, 4> age_multiplier{1.3, 1.0, 0.8, 0.6};

    /// Multiplicateurs par diplôme (None, Secondary, Higher) : accès à l'emploi privé, sauf au sortir des
    /// études, et perte d'emploi.
    std::array<double, 3> acces_prive_diplome{0.7, 1.0, 1.3};
    std::array<double, 3> perte_diplome{1.4, 1.0, 0.7};
    /// Accès à l'emploi public, par sexe et diplôme ; multiplicateur à partir de `age_public`.
    std::array<std::array<double, 3>, 2> acces_public{{{0.7, 0.7, 1.4}, {1.2, 1.2, 2.4}}};
    int age_public = 35;
    double acces_public_tardif = 0.15;
    /// Sortie de l'emploi vers l'inactivité, par sexe.
    std::array<double, 2> inactivite_sexe{0.5, 1.5};
    /// Mères : accès à l'emploi et retrait selon leurs enfants.
    EffetEnfants enfants;
    /// Inaptes au travail et ex-invalides : parts, début, carrière, délai du départ.
    InaptitudeParams inaptitude;
    /// Accès à l'emploi par sexe, année et âge (calculé, population/acces_emploi.hpp).
    AccesEmploi acces;

    /// Seuil d'ancienneté dans l'état d'origine (0 : aucun) et multiplicateur par
    /// destination au-delà. Par défaut : fin d'indemnisation du chômage à 730 jours
    /// (EAD-002), le passage au chômage non indemnisé devient 20 fois plus probable.
    std::array<std::chrono::days, kCareerStateCount> duration_threshold{
        std::chrono::days{0}, std::chrono::days{0}, std::chrono::days{0}, std::chrono::days{730},
        std::chrono::days{0}, std::chrono::days{0}, std::chrono::days{0}, std::chrono::days{0}};
    RateMatrix after_threshold{{
        {1, 1, 1, 1, 1, 1, 1, 1},
        {1, 1, 1, 1, 1, 1, 1, 1},
        {1, 1, 1, 1, 1, 1, 1, 1},
        {1, 1, 1, 1, 20, 1, 1, 1},
        {1, 1, 1, 1, 1, 1, 1, 1},
        {1, 1, 1, 1, 1, 1, 1, 1},
        {1, 1, 1, 1, 1, 1, 1, 1},
        {1, 1, 1, 1, 1, 1, 1, 1},
    }};

    /// Âge minimal de sortie des études, par diplôme, et au plus tôt à la fin de la scolarité
    /// obligatoire : 14 ans, puis 16 ans pour les nés depuis 1953.
    std::array<int, 3> age_min_fin_etudes{14, 17, 20};
    int generation_seize_ans = 1953;

    /// Ce qui ne change pas pendant la vie d'une personne.
    struct Profil {
        Sex sex;
        Diploma diploma;
        int generation;
    };

    [[nodiscard]] int age_fin_etudes(const Profil& p) const noexcept {
        return std::max(p.generation < generation_seize_ans ? 14 : 16,
                        age_min_fin_etudes[static_cast<std::size_t>(p.diploma)]);
    }

    /// Ce que les enfants multiplient : l'accès à l'emploi, et le passage de l'emploi ou du chômage à l'inactivité.
    [[nodiscard]] static constexpr double effet_enfants(EpisodeState from, EpisodeState to,
                                                        const FacteurEnfants& f) noexcept {
        if (!is_employment(from) && is_employment(to)) {
            return f.acces;
        }
        const bool active = is_employment(from) || from == EpisodeState::UnemploymentCompensated ||
                            from == EpisodeState::UnemploymentUncompensated;
        return active && to == EpisodeState::Inactivity ? f.retrait : 1.0;
    }

    /// Risque annuel de i vers j, à l'âge, à l'année et à l'ancienneté donnés (hors multiplicateurs du
    /// scénario). Constant entre deux anniversaires d'une même année. `f` : EffetEnfants::facteur de l'année ;
    /// `sante` : InaptitudeParams::facteur de l'année.
    [[nodiscard]] double annual_rate(EpisodeState from, EpisodeState to, const Profil& p, int annee, int age,
                                     bool after_duration_threshold, const FacteurEnfants& f = {},
                                     const FacteurInaptitude& sante = {}) const noexcept {
        const bool emploi_public = is_employment(from) && from != EpisodeState::EmploymentPrivate;
        if (sante.invalide && from != to && !emploi_public) {
            return inaptitude.taux_invalide(from, to);
        }
        const std::size_t i = career_index(from);
        const std::size_t j = career_index(to);
        double r = annual_rates[i][j];
        if (r == 0.0 || (from == EpisodeState::Studies && age < age_fin_etudes(p))) {
            return 0.0;
        }
        std::size_t band = 0;
        while (band < age_cuts.size() && age >= age_cuts[band]) {
            ++band;
        }
        r *= age_multiplier[band] * effet_enfants(from, to, f);
        const auto d = static_cast<std::size_t>(p.diploma);
        const bool public_ = to == EpisodeState::EmploymentFpSedentaire || to == EpisodeState::EmploymentFpActive;
        if (public_ && from != to) {
            r *= acces_public[sex_index(p.sex)][d] * (age >= age_public ? acces_public_tardif : 1.0);
        }
        if (!is_employment(from)) {
            if (is_employment(to)) {
                r *= sante.acces * acces(p.sex, annee, annee - p.generation);
                if (!public_ && from != EpisodeState::Studies) {
                    r *= acces_prive_diplome[d];
                }
            }
        } else if (!is_employment(to)) {
            r *= sante.perte * perte_diplome[d] * (to == EpisodeState::Inactivity ? inactivite_sexe[sex_index(p.sex)] : 1.0);
        }
        return after_duration_threshold ? r * after_threshold[i][j] : r;
    }
};

/// Ce que le salaire d'un nouvel emploi retient du précédent.
struct EmploiPrecedent {
    EpisodeState etat;
    Cents salaire;  // episodes::Wage, à temps complet
};

/// Salaire annuel brut d'un emploi à temps complet, en euros de 2020, à l'âge où le profil vaut 1
/// (episodes::Wage) :
///
///   privé  : volume(sexe) × (plancher + médiane(diplôme) × femmes × exp(α + u))
///   public : volume(sexe) × médiane publique(diplôme) × exp(dispersion(diplôme) × (α + u))
///
/// α est l'écart permanent de la personne (persons::EffetSalaire), u celui de l'emploi, qui garde la
/// part `persistance` de celui de l'emploi précédent. Un plancher et une loi log-normale reproduisent
/// les déciles du secteur privé en 2020 ; les salaires des fonctionnaires, bien moins dispersés, ont une
/// loi log-normale sans plancher (docs/sources-J5.md, § 10). Une personne garde son rang en passant de
/// l'un à l'autre.
///
/// Le bilan annuel applique le profil par âge et la correction de structure (engine/bilan.hpp,
/// salaire_annuel) : un épisode garde un seul salaire, sans coupure aux anniversaires.
///
/// Correction de structure : les salaires du modèle suivent le salaire moyen (macro, SMPT), qui compte
/// déjà la hausse des diplômes et le vieillissement. Sans elle, ces effets compteraient deux fois. Elle
/// vaut salaire moyen du modèle en 2020 / salaire moyen du modèle cette année-là, en euros de 2020. Chaque
/// sexe et chaque âge y pèsent comme dans la population de l'Insee de l'année : les salariés âgés de 1970
/// ne sont plus là en 2020.
/// À recalculer si la loi de carrière ou celle des salaires change (tests/population/test_carriere.cpp).
struct SalaireParams {
    static constexpr std::size_t kPoints = 6;
    static constexpr std::size_t kAnnees = 8;

    Cents plancher{1'770'000};
    /// Médiane de ce qui dépasse le plancher, pour un homme du secteur privé : None, Secondary, Higher.
    std::array<Cents, 3> exces_median{Cents{1'180'000}, Cents{1'490'000}, Cents{3'220'000}};
    double exces_femmes = 0.737;
    /// Fonctionnaires, hommes et femmes : médiane, et dispersion rapportée à celle du privé.
    std::array<Cents, 3> median_public{Cents{3'080'000}, Cents{3'080'000}, Cents{4'350'000}};
    std::array<double, 3> dispersion_public{0.21, 0.21, 0.33};
    /// Temps de travail des femmes, rapporté à celui des hommes.
    double volume_femmes = 0.92;
    double sigma_effet = 0.52;   // écart type de α
    double sigma_emploi = 0.49;  // écart type de u
    double persistance = 0.5;    // corrélation des u de deux emplois successifs
    /// Profil par âge atteint dans l'année : linéaire entre ces points, constant en dehors.
    std::array<int, kPoints> profil_ages{16, 22, 32, 45, 52, 55};
    std::array<double, kPoints> profil{0.60, 0.63, 0.81, 1.0, 1.05, 1.065};
    /// Correction de structure par année : linéaire entre ces points, constante en dehors.
    std::array<int, kAnnees> structure_annees{1970, 1980, 1990, 2000, 2010, 2020, 2030, 2040};
    std::array<double, kAnnees> structure{1.18, 1.16, 1.135, 1.085, 1.045, 1.0, 0.97, 0.955};

    [[nodiscard]] MilliLog effet(double z) const noexcept {
        return MilliLog{static_cast<MilliLog::rep>(std::lround(1000.0 * sigma_effet * z))};
    }

    /// Salaire d'un nouvel emploi dans l'état `etat` ; `z` : tirage normal centré réduit.
    [[nodiscard]] Cents nouvel_emploi(Sex s, Diploma d, MilliLog alpha, const std::optional<EmploiPrecedent>& avant,
                                      EpisodeState etat, double z) const noexcept {
        double u = sigma_emploi * z;
        if (avant) {
            const double u0 = ecart(s, d, *avant) - alpha.value() / 1000.0;
            u = persistance * u0 + std::sqrt(1.0 - persistance * persistance) * u;
        }
        const double x = alpha.value() / 1000.0 + u;
        const std::size_t k = static_cast<std::size_t>(d);
        const double temps_complet = etat == EpisodeState::EmploymentPrivate
                                         ? static_cast<double>(plancher.value()) + mediane_privee(s, k) * std::exp(x)
                                         : static_cast<double>(median_public[k].value()) *
                                               std::exp(dispersion_public[k] * x);
        return Cents{std::llround(volume(s) * temps_complet)};
    }

    [[nodiscard]] Coefficient profil_a(int age) const noexcept { return interpole(profil_ages, profil, age); }
    [[nodiscard]] Coefficient structure_en(int annee) const noexcept {
        return interpole(structure_annees, structure, annee);
    }

private:
    /// Fonction linéaire par morceaux, constante avant le premier point et après le dernier.
    template <std::size_t N>
    [[nodiscard]] static Coefficient interpole(const std::array<int, N>& x, const std::array<double, N>& y,
                                               int en) noexcept {
        std::size_t k = 0;
        while (k < N && en >= x[k]) {
            ++k;
        }
        if (k == 0 || k == N) {
            return milliemes(y[k == 0 ? 0 : N - 1]);
        }
        const double f = static_cast<double>(en - x[k - 1]) / (x[k] - x[k - 1]);
        return milliemes((1.0 - f) * y[k - 1] + f * y[k]);
    }
    [[nodiscard]] static Coefficient milliemes(double x) noexcept {
        return Coefficient{static_cast<Coefficient::rep>(std::lround(1000.0 * x))};
    }
    [[nodiscard]] double volume(Sex s) const noexcept { return s == Sex::Female ? volume_femmes : 1.0; }
    [[nodiscard]] double mediane_privee(Sex s, std::size_t k) const noexcept {
        return static_cast<double>(exces_median[k].value()) * (s == Sex::Female ? exces_femmes : 1.0);
    }
    /// α + u de l'emploi `e` : la loi de nouvel_emploi, à l'envers.
    [[nodiscard]] double ecart(Sex s, Diploma d, const EmploiPrecedent& e) const noexcept {
        const std::size_t k = static_cast<std::size_t>(d);
        const double salaire = static_cast<double>(e.salaire.value()) / volume(s);
        if (e.etat == EpisodeState::EmploymentPrivate) {
            return std::log(std::max(salaire - static_cast<double>(plancher.value()), 1.0) / mediane_privee(s, k));
        }
        return std::log(std::max(salaire, 1.0) / static_cast<double>(median_public[k].value())) / dispersion_public[k];
    }
};

}  // namespace microsim
