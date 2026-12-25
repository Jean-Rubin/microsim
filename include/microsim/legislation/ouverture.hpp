#pragma once

// Âge d'ouverture des droits, atteint ou non à une date, sans lire la carrière (J4, tâche 7).
// Le droit reste dans la législation : ce sont les liquidations du régime général et de la
// fonction publique, sans aucune année de carrière, dont seul le statut est lu. L'âge ne dépend
// que de la génération, de la date d'effet, de la réforme et, au régime public, de la
// catégorie.
//
// Usages : le module de départ, pour ne préparer la carrière que des personnes qui peuvent
// liquider ; la RAFP, due à l'âge légal de droit commun (rafp.hpp).

#include "microsim/legislation/lots_rg.hpp"
#include "microsim/legislation/pension_publique.hpp"
#include "microsim/types.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace microsim::legislation {

class LotOuverture {
public:
    void clear() noexcept;
    /// Âge légal de droit commun (L. 161-17-2 CSS). `effet` : 1er jour d'un mois.
    void ajouter(PersonId p, Date naissance, Date effet);
    /// Âge légal, ou âge anticipé si `actifs`, jours de services en catégorie active, y donne
    /// droit (L. 24, I, 1° CPCMR).
    void ajouter_agent(PersonId p, Date naissance, Date effet, Jours actifs);

    /// Au plus un échec par régime et par personne.
    [[nodiscard]] BatchResult executer(const ContexteRg& ctx);

    [[nodiscard]] std::size_t size() const noexcept { return rang_actif_.size(); }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return legal_.person(i); }
    [[nodiscard]] bool atteint(std::size_t i) const noexcept {
        return legal_.statut(i) == StatutLiquidation::Liquidee ||
               (rang_actif_[i] != kAucun && anticipe_.statut(rang_actif_[i]) == StatutLiquidation::Liquidee);
    }

private:
    static constexpr std::uint32_t kAucun = 0xFFFF'FFFF;

    LotLiquidationRg legal_;
    LotLiquidationFp anticipe_;
    std::vector<std::uint32_t> rang_actif_;  ///< dans `anticipe_`
};

}  // namespace microsim::legislation
