#pragma once

// Âge d'ouverture des droits, atteint ou non à une date, sans lire la carrière (J4, tâche 7).
// Le droit reste dans la législation : ce sont les liquidations du régime général et de la
// fonction publique, sans aucune année de carrière, dont seul le statut est lu. L'âge ne dépend
// que de la génération, de la date d'effet, de la réforme et, au régime public, de la
// catégorie.
//
// Carrières longues (J4 bis, tâche 3) : l'âge abaissé dépend aussi du début d'activité et de la
// durée cotisée. Ce lot ne lit que le premier : il suppose quatre trimestres cotisés chaque année
// depuis la naissance, soit 232 à 58 ans, plus qu'aucune durée requise. L'âge atteint ici est donc
// nécessaire, pas suffisant ; la liquidation de la vraie carrière tranche. Cette carrière supposée
// commence au plus tôt la première année des barèmes, comme toute vraie carrière : les salaires
// d'avant n'ont pas de coefficient de revalorisation. Seuls les nés avant 1901 sont concernés ; ils ont
// plus de cent ans quand la loi ouvre le premier départ pour carrière longue, en 2004.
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
    /// Âge légal de droit commun (L. 161-17-2 CSS), ou celui d'un inapte ou d'un invalide depuis
    /// `debut_inaptitude` (L. 351-1-5). `effet` : 1er jour d'un mois.
    void ajouter(PersonId p, Date naissance, Date effet, std::optional<Date> debut_inaptitude = std::nullopt);
    /// Âge légal, ou âge anticipé si `actifs`, jours de services en catégorie active, y donne
    /// droit (L. 24, I, 1° CPCMR).
    void ajouter_agent(PersonId p, Date naissance, Date effet, Jours actifs,
                       std::optional<Date> quinze_ans_actifs = std::nullopt,
                       std::optional<Date> debut_inaptitude = std::nullopt);
    /// Pour la dernière personne ajoutée : son début d'activité peut abaisser son âge.
    void carriere_longue(const ContexteRg& ctx, Date naissance, Date effet, DebutAvant debut);

    /// Au plus un échec par régime et par personne.
    [[nodiscard]] BatchResult executer(const ContexteRg& ctx);

    [[nodiscard]] std::size_t size() const noexcept { return rang_actif_.size(); }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return legal_.person(i); }
    [[nodiscard]] bool atteint(std::size_t i) const noexcept {
        return atteint_sans_carriere_longue(i) || carriere_longue_seule(i);
    }
    /// Seul un départ pour carrière longue est possible à cette date.
    [[nodiscard]] bool carriere_longue_seule(std::size_t i) const noexcept {
        return !atteint_sans_carriere_longue(i) && rang_longue_[i] != kAucun &&
               longue_.statut(rang_longue_[i]) == StatutLiquidation::Liquidee;
    }

private:
    static constexpr std::uint32_t kAucun = 0xFFFF'FFFF;

    [[nodiscard]] bool atteint_sans_carriere_longue(std::size_t i) const noexcept {
        return legal_.statut(i) == StatutLiquidation::Liquidee ||
               (rang_actif_[i] != kAucun && anticipe_.statut(rang_actif_[i]) == StatutLiquidation::Liquidee);
    }

    LotLiquidationRg legal_;
    LotLiquidationFp anticipe_;
    std::vector<std::uint32_t> rang_actif_;  ///< dans `anticipe_`
    LotLiquidationRg longue_;
    std::vector<std::uint32_t> rang_longue_;  ///< dans `longue_`
};

}  // namespace microsim::legislation
