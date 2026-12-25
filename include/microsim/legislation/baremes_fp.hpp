#pragma once

// Barèmes de la fonction publique (SRE, CNRACL, RAFP) : données et non droit, comme baremes_rg.hpp.
// Chargés depuis legislation/baremes/*.csv, et params/fonction_publique.csv pour les parts des
// versants. Règles, sources et projection : docs/sources-J4.md, § 2 à 4 et 7.
// Les parts des versants et des primes servent à l'acquisition (fonction_publique.hpp, J4,
// tâche 3) ; les âges et durées, à la liquidation (tâche 6), qui les lit dans BaremesRg. Les
// autres barèmes ne servent pas encore : tâches 7 et 8.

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

/// Charge les seuls âges et durées (fp_ages_durees.csv), que charger_baremes_rg lit aussi.
[[nodiscard]] std::expected<std::vector<LigneParametresFp>, BaremeLoadError> charger_parametres_fp(
    const std::filesystem::path& fichier);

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
