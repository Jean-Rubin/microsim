#pragma once

// Début d'activité des assurés (persons::DebutActivite ; J4 bis, tâche 2), partagé par le module
// LegislationRg et par l'audit. Le rejeu des droits passe par le premier.
//
// La règle est DebutActivite, dans rg_carriere_longue.catala_fr (D. 351-1-3 CSS, D. 16-3 CPCMR).
// Elle compte les trimestres de tous les régimes jusqu'à la fin de l'année du 21e anniversaire :
// passé cette date, le résultat ne change plus.

#include "microsim/calendar.hpp"
#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/carriere_effective.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/population/enums.hpp"
#include "microsim/types.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace microsim::legislation {

/// Année à la fin de laquelle le début d'activité est connu : celle du 21e anniversaire.
[[nodiscard]] constexpr Year annee_du_debut_d_activite(Date naissance) noexcept {
    return year_of(naissance) + std::chrono::years{static_cast<int>(DebutAvant::Ans21)};
}

/// Un appel au backend, une ligne par personne : une génération par an, donc peu de lignes.
class LotDebutActivite {
public:
    void clear() noexcept;
    /// `droits`, `services` : lignes de la personne, par année croissante. Celles d'après
    /// annee_du_debut_d_activite sont ignorées. Les trimestres d'une même année s'ajoutent d'une
    /// table à l'autre ; la règle les limite à quatre.
    void ajouter(PersonId p, Date naissance, const DroitsRgColumns& rg, std::span<const DroitsRgId> droits,
                 const DroitsFpColumns& fp, std::span<const DroitsFpId> services);

    [[nodiscard]] BatchResult executer(const ContexteRg& ctx);

    [[nodiscard]] std::size_t size() const noexcept { return person_.size(); }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return person_[i]; }
    [[nodiscard]] std::optional<DebutAvant> debut(std::size_t i) const noexcept { return debut_[i]; }

private:
    std::vector<PersonId> person_;
    std::vector<Date> naissance_;
    std::vector<std::uint32_t> offsets_{0};
    LignesCarriere lignes_;
    std::vector<std::optional<DebutAvant>> debut_;
};

}  // namespace microsim::legislation
