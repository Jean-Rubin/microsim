#pragma once

// Lots d'appels au régime général, partagés par le module LegislationRg (étape e),
// la planification des départs (étape f), le rejeu des droits à T0 et l'audit.
//
// Un lot possède ses colonnes (entrées et sorties) et les réutilise d'un appel à
// l'autre : on le vide (clear) puis on le remplit, sans réallocation une fois la
// capacité atteinte. Le remplissage se fait en série. L'exécution découpe le lot
// en tranches de lignes consécutives, envoyées au backend depuis les threads
// OpenMP (un appel par tranche, jamais par individu) ; les échecs sont rendus
// dans l'ordre du lot, et les sorties ne dépendent pas du nombre de threads.
// Le backend doit donc accepter des appels simultanés (LegislationBackend).
//
// La conversion du bilan (euros de l'année de base) en euros courants de l'année
// se fait ici, à l'ajout dans le lot d'acquisition (EAD-015) : c'est la couche
// d'adaptation (adaptation_rg.hpp) qui la définit.

#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/adaptation_rg.hpp"
#include "microsim/legislation/backend.hpp"
#include "microsim/macro/hypotheses.hpp"
#include "microsim/population/schema.hpp"
#include "microsim/table/table.hpp"
#include "microsim/types.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace microsim::legislation {

/// Ce qu'il faut pour calculer des droits du régime général : le backend, et les
/// indices macro qui convertissent les salaires du bilan en euros courants. Les
/// deux doivent survivre au contexte et être cohérents (barèmes construits avec
/// ces indices : baremes_depuis_hypotheses).
struct ContexteRg {
    LegislationBackendRef backend;
    const macro::IndicesMacro* indices;
};

/// Colonnes de DroitsRg lues pour reconstituer une carrière.
struct DroitsRgColumns {
    ColumnView<const Year, DroitsRgId> annee;
    ColumnView<const Cents, DroitsRgId> salaire_porte_au_compte;
    ColumnView<const Trimestres, DroitsRgId> trimestres_cotises;
    ColumnView<const Trimestres, DroitsRgId> trimestres_assimiles;
};

// --- Acquisition ---------------------------------------------------------------

class LotAcquisitionRg {
public:
    /// Vide le lot et fixe son année. Une année hors des indices fait échouer
    /// tout le lot (MissingBareme) : aucune extrapolation.
    void commencer(const ContexteRg& ctx, Year annee);
    /// Ajoute une personne, avec le bilan de sa fenêtre (en euros de l'année de base).
    void ajouter(PersonId p, const BilanAnnuel& b);

    /// Appelle le backend sur tout le lot, par tranches (voir en tête).
    [[nodiscard]] BatchResult executer(const ContexteRg& ctx);

    [[nodiscard]] std::size_t size() const noexcept { return person_.size(); }
    [[nodiscard]] Year annee() const noexcept { return annee_; }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return person_[i]; }
    [[nodiscard]] Cents salaire_porte_au_compte(std::size_t i) const noexcept { return spc_[i]; }
    [[nodiscard]] Trimestres trimestres_cotises(std::size_t i) const noexcept { return cotises_[i]; }
    [[nodiscard]] Trimestres trimestres_assimiles(std::size_t i) const noexcept { return assimiles_[i]; }

private:
    Year annee_{};
    double indice_salaire_ = 1.0;
    bool couvert_ = true;
    std::vector<PersonId> person_;
    std::vector<Cents> salaire_;
    std::vector<Jours> chomage_;
    std::vector<Cents> spc_;
    std::vector<Trimestres> cotises_;
    std::vector<Trimestres> assimiles_;
};

// --- Trimestres pour enfants (J2, tâche 6) ----------------------------------------

/// Total des enfants d'une personne : trimestres de majoration, et nombre d'enfants
/// au titre desquels elle en a au moins un (R. 173-3-2 CSS).
struct MajorationsEnfantsRg {
    Trimestres trimestres;
    NombreEnfants nombre;

    friend bool operator==(const MajorationsEnfantsRg&, const MajorationsEnfantsRg&) = default;
};

/// Un appel au backend par (parent, enfant), puis un total par personne. L'indice i
/// est celui de la personne, dans l'ordre des ajouts.
class LotEnfantsRg {
public:
    void clear() noexcept;
    /// Ajoute une personne et tous ses enfants, pour une pension à la date `effet`.
    void ajouter(const FamillesRg& familles, PersonId p, Date effet);

    /// Au plus un échec par personne.
    [[nodiscard]] BatchResult executer(const ContexteRg& ctx);

    [[nodiscard]] std::size_t size() const noexcept { return person_.size(); }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return person_[i]; }
    [[nodiscard]] const MajorationsEnfantsRg& total(std::size_t i) const noexcept { return total_[i]; }

private:
    std::vector<PersonId> person_;
    std::vector<std::uint32_t> offsets_{0};  ///< lignes (parent, enfant) de chaque personne
    std::vector<PersonId> parent_;
    std::vector<Date> effet_;
    std::vector<Date> naissance_;
    std::vector<QualiteParent> qualite_;
    std::vector<Upbringing> upbringing_;
    std::vector<std::optional<Date>> deces_;
    std::vector<Trimestres> trimestres_;
    std::vector<MajorationsEnfantsRg> total_;
};

// --- Liquidation ---------------------------------------------------------------

class LotLiquidationRg {
public:
    void clear() noexcept;
    /// Ouvre la personne suivante du lot ; ses lignes de carrière suivent, par
    /// année croissante (ligne, carriere), puis fermer().
    void ouvrir(PersonId p, Date naissance, Date effet, const MajorationsEnfantsRg& enfants);
    void ligne(Year annee, Cents spc, Trimestres cotises, Trimestres assimiles);
    /// Ajoute les lignes DroitsRg `rows` (celles d'une personne, dans l'ordre des années).
    void carriere(const DroitsRgColumns& cols, std::span<const DroitsRgId> rows);
    void fermer();

    [[nodiscard]] BatchResult executer(const ContexteRg& ctx);

    [[nodiscard]] std::size_t size() const noexcept { return person_.size(); }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return person_[i]; }
    [[nodiscard]] Date effet(std::size_t i) const noexcept { return effet_[i]; }
    [[nodiscard]] StatutLiquidation statut(std::size_t i) const noexcept { return statut_[i]; }
    [[nodiscard]] Trimestres trimestres_decote(std::size_t i) const noexcept { return decote_[i]; }
    [[nodiscard]] Trimestres duree_assurance(std::size_t i) const noexcept { return duree_assurance_[i]; }
    [[nodiscard]] Trimestres duree_requise(std::size_t i) const noexcept { return duree_requise_[i]; }
    [[nodiscard]] Cents pension_mensuelle(std::size_t i) const noexcept { return pension_[i]; }

private:
    std::vector<PersonId> person_;
    std::vector<Date> naissance_;
    std::vector<Date> effet_;
    std::vector<Trimestres> trimestres_enfants_;
    std::vector<NombreEnfants> nombre_enfants_;
    std::vector<std::uint32_t> offsets_{0};
    std::vector<std::uint32_t> offsets_tranches_;  ///< offsets de chaque tranche, ramenés à 0
    std::vector<Year> annee_;
    std::vector<Cents> spc_;
    std::vector<Trimestres> cotises_;
    std::vector<Trimestres> assimiles_;

    std::vector<StatutLiquidation> statut_;
    std::vector<Date> ouverture_;
    std::vector<Trimestres> duree_requise_;
    std::vector<Trimestres> duree_assurance_;
    std::vector<Cents> sam_;
    std::vector<Trimestres> decote_;
    std::vector<Trimestres> surcote_;
    std::vector<Taux> taux_;
    std::vector<Cents> pension_;
};

// --- Service -------------------------------------------------------------------

class LotServiceRg {
public:
    void clear() noexcept;
    void ajouter(PersonId p, Cents pension_mensuelle, Date effet);
    /// Revalorisation au 1er janvier de `annee`.
    [[nodiscard]] BatchResult executer(const ContexteRg& ctx, Year annee);

    [[nodiscard]] std::size_t size() const noexcept { return person_.size(); }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return person_[i]; }
    [[nodiscard]] Cents pension_mensuelle(std::size_t i) const noexcept { return apres_[i]; }

private:
    std::vector<PersonId> person_;
    std::vector<Cents> avant_;
    std::vector<Date> effet_;
    std::vector<Cents> apres_;
};

/// Personne vivante à la date x : pas de décès, ou décès le jour x ou après. Une
/// pension est revalorisée au 1er janvier t si son titulaire est vivant ce jour-là.
[[nodiscard]] constexpr bool vivant_le(const std::optional<Date>& death, Date x) noexcept {
    return !death || *death >= x;
}

}  // namespace microsim::legislation
