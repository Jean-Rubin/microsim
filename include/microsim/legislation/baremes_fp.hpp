#pragma once

// Barèmes de la fonction publique (SRE, CNRACL, RAFP) : données et non droit, comme baremes_rg.hpp.
// Chargés depuis legislation/baremes/*.csv, et params/fonction_publique.csv pour les parts des
// versants. Règles, sources et projection : docs/sources-J4.md, § 2 à 4 et 7.
// Les parts des versants et des primes servent à l'acquisition (fonction_publique.hpp, J4,
// tâche 3) ; les âges, les durées et le minimum garanti, à la liquidation (tâches 6 et 8), et la
// RAFP (tâche 7), à ses points : ils se lisent dans BaremesRg.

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
    std::vector<MontantDateRg> minimum_garanti;  ///< annuel, pour 40 ans de services ; aussi dans BaremesRg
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
    /// Fonctionnaires d'un régime et d'un diplôme : part de ceux qui sont dans le groupe, et part des
    /// primes dans leur salaire brut.
    struct Groupe {
        Taux part;
        Taux primes;
        friend bool operator==(const Groupe&, const Groupe&) = default;
    };
    static constexpr std::size_t kDiplomes = 2;  // sans diplôme du supérieur, avec

    /// Part des fonctionnaires civils affiliés au SRE (État), par diplôme ; les autres à la CNRACL.
    std::array<Taux, kDiplomes> sre{};
    /// Multiplicateurs de la cote du SRE par génération, dans l'ordre ; vide : aucun.
    struct Cote {
        int generation;
        Coefficient multiplicateur;  // millièmes
        friend bool operator==(const Cote&, const Cote&) = default;
    };
    std::vector<Cote> cotes_sre{};
    /// [versant_index][diplôme] : deux groupes, du moins payé au mieux payé ; le second peut être vide.
    std::array<std::array<std::array<Groupe, 2>, kDiplomes>, 2> groupes{};

    /// Probabilité d'être affilié au SRE, pour un diplôme et une génération.
    [[nodiscard]] double part_sre(Diploma d, int generation) const noexcept;
    [[nodiscard]] static constexpr std::size_t versant_index(VersantFp v) noexcept {
        return v == VersantFp::Etat ? 0U : 1U;
    }
    [[nodiscard]] static constexpr std::size_t diplome_index(Diploma d) noexcept {
        return d == Diploma::Higher ? 1U : 0U;
    }
    /// Mêmes parts pour tous les diplômes, un seul groupe par régime.
    [[nodiscard]] static PartsFp uniformes(Taux sre, Taux primes_sre, Taux primes_cnracl) noexcept;

    friend bool operator==(const PartsFp&, const PartsFp&) = default;
};

/// Charge params/fonction_publique.csv : une ou deux lignes par régime et diplôme, dans l'ordre des
/// salaires, et les multiplicateurs par génération.
[[nodiscard]] std::expected<PartsFp, BaremeLoadError> charger_parts_fp(const std::filesystem::path& fichier);

}  // namespace microsim::legislation
