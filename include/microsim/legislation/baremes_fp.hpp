#pragma once

// Barèmes de la fonction publique (SRE, CNRACL, RAFP) : données et non droit, comme baremes_rg.hpp.
// Chargés depuis legislation/baremes/*.csv, et params/fonction_publique.csv pour les parts des
// versants. Règles, sources et projection : docs/sources-J4.md, § 2 à 4 et 7.
// Les parts des versants et des primes servent à l'acquisition (fonction_publique.hpp, J4,
// tâche 3) ; les âges et durées, à la liquidation (tâche 6), et la RAFP (tâche 7), à ses points :
// les deux se lisent dans BaremesRg. Les autres barèmes ne servent pas encore : tâche 8.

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

struct BaremesFp {
    std::vector<LigneParametresFp> parametres;  ///< par catégorie, rédaction, puis génération croissantes
    std::vector<MontantDateRg> minimum_garanti;  ///< annuel, pour 40 ans de services (L. 17 CPCMR)
    std::vector<MontantDateRg> point_indice;     ///< traitement annuel de l'indice majoré 100
    BaremesRafp rafp;
};

/// Charge les seuls âges et durées (fp_ages_durees.csv), que charger_baremes_rg lit aussi, comme
/// ceux de la RAFP.
[[nodiscard]] std::expected<std::vector<LigneParametresFp>, BaremeLoadError> charger_parametres_fp(
    const std::filesystem::path& fichier);

/// Charge rafp_valeurs_point.csv et rafp_coefficients.csv depuis `dossier`.
[[nodiscard]] std::expected<BaremesRafp, BaremeLoadError> charger_baremes_rafp(const std::filesystem::path& dossier);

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
