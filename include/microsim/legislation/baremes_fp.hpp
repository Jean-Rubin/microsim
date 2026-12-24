#pragma once

// Barèmes de la fonction publique (SRE, CNRACL, RAFP) : données et non droit, comme baremes_rg.hpp.
// Chargés depuis legislation/baremes/*.csv, et params/fonction_publique.csv pour les parts des
// versants. Règles, sources et projection : docs/sources-J4.md, § 2 à 4 et 7.
// Les parts des versants et des primes servent à l'acquisition (fonction_publique.hpp, J4,
// tâche 3). Aucun module ne lit encore les barèmes légaux : les tâches 4 à 8 les branchent.

#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/types.hpp"

#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <vector>

namespace microsim::legislation {

/// Catégorie de l'emploi public. Les super-actifs et les militaires sont hors champ.
enum class CategorieFp : std::uint8_t { Sedentaire, Active };

/// Paramètres d'une génération. L'âge de surcote est celui à partir duquel un trimestre peut
/// ouvrir droit à la majoration (L. 14, III CPCMR) ; pour un actif, c'est l'âge d'ouverture
/// augmenté de cinq ans (décret n° 2023-435, art. 13, II, D).
struct ParametresFp {
    std::chrono::months age_ouverture;
    Trimestres duree_requise;
    std::chrono::months age_annulation_decote;
    std::chrono::months age_surcote;

    friend bool operator==(const ParametresFp&, const ParametresFp&) = default;
};

/// Paramètres des pensions prenant effet à compter de `effet_debut`, pour les agents nés à
/// partir de `ne_a_partir_du`, jusqu'à la ligne suivante de la même catégorie.
struct LigneParametresFp {
    CategorieFp categorie;
    Date effet_debut;
    Date ne_a_partir_du;
    ParametresFp parametres;
};

/// Valeurs du point de la RAFP en vigueur à compter de `effet`, jusqu'à la ligne suivante.
struct ValeursRafpDatees {
    Date effet;
    ValeurPointRafp acquisition;  ///< prix d'un point (décret n° 2004-569, art. 5)
    ValeurPointRafp service;      ///< rente annuelle d'un point (art. 8)

    friend bool operator==(const ValeursRafpDatees&, const ValeursRafpDatees&) = default;
};

/// Coefficient publié pour un âge entier.
struct CoefficientAge {
    std::chrono::years age;
    Coefficient coefficient;
};

struct BaremesFp {
    std::vector<LigneParametresFp> parametres;  ///< par catégorie, rédaction, puis génération croissantes
    std::vector<MontantDateRg> minimum_garanti;  ///< annuel, pour 40 ans de services (L. 17 CPCMR)
    std::vector<MontantDateRg> point_indice;     ///< traitement annuel de l'indice majoré 100
    std::vector<ValeursRafpDatees> rafp_valeurs;
    std::vector<CoefficientAge> rafp_majoration;        ///< par âge révolu
    std::vector<CoefficientAge> rafp_capital;           ///< conversion de la rente du titulaire
    std::vector<CoefficientAge> rafp_capital_conjoint;  ///< conversion d'une réversion
};

/// Paramètres d'un agent. Avant la première rédaction du barème, la première s'applique : les
/// générations qui pouvaient alors partir y gardent leur barème antérieur. Absent pour une
/// génération antérieure à la première ligne de la catégorie.
[[nodiscard]] std::optional<ParametresFp> parametres_fp(std::span<const LigneParametresFp> lignes,
                                                        CategorieFp categorie, Date naissance, Date effet) noexcept;

/// Valeurs en vigueur à la date `d` ; absentes avant la première ligne.
[[nodiscard]] std::optional<ValeursRafpDatees> valeurs_rafp_en_vigueur(std::span<const ValeursRafpDatees> serie,
                                                                       Date d) noexcept;

/// Majoration de la rente selon l'âge révolu à la date d'effet ; le premier et le dernier
/// âge publiés valent aussi au-dessous et au-dessus. `table` non vide.
[[nodiscard]] Coefficient majoration_rafp(std::span<const CoefficientAge> table, std::chrono::months age) noexcept;

/// Coefficient de conversion en capital : interpolé au mois entre les deux âges publiés qui
/// encadrent `age`, puis arrondi au centième le plus proche, comme l'ERAFP. Mêmes bornes que
/// majoration_rafp. `table` non vide.
[[nodiscard]] Coefficient conversion_rafp(std::span<const CoefficientAge> table, std::chrono::months age) noexcept;

/// Charge fp_ages_durees.csv, minimum_garanti.csv, point_indice.csv, rafp_valeurs_point.csv et
/// rafp_coefficients.csv depuis `dossier`.
[[nodiscard]] std::expected<BaremesFp, BaremeLoadError> charger_baremes_fp(const std::filesystem::path& dossier);

/// Parts à imputer, tirées des statistiques par versant.
struct PartsFp {
    Taux sre;            ///< part des fonctionnaires civils affiliés au SRE (État) ; les autres à la CNRACL
    Taux primes_sre;     ///< part des primes dans le salaire brut des affiliés au SRE
    Taux primes_cnracl;  ///< idem, territoriale et hospitalière pondérées par leurs effectifs

    friend bool operator==(const PartsFp&, const PartsFp&) = default;
};

/// Charge params/fonction_publique.csv : une ligne par versant, chacun une fois.
[[nodiscard]] std::expected<PartsFp, BaremeLoadError> charger_parts_fp(const std::filesystem::path& fichier);

}  // namespace microsim::legislation
