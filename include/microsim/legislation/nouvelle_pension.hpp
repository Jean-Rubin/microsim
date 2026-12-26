#pragma once

// Droits acquis en cumul intégral et nouvelle pension qu'ils ouvrent (J4 bis, tâche 7) : couche
// d'adaptation et lots, partagés par le module LegislationRg, la réversion et l'audit. Règles :
// legislation/regime_general/rg_nouvelle_pension.catala_fr ; à l'Agirc-Arrco, celles des points
// ordinaires. Sources : docs/sources-J4bis.md, § 4 et § 6 d, h et i. Écarts : EAD-062 et EAD-063.
//
// Un seul emploi compte : le premier emploi d'après le départ qui se poursuit au-delà de
// l'ouverture des droits, soit le jour du cumul intégral (ResultatCumul::cumul_integral), au plus
// tôt le 1er janvier 2023. Des emplois qui se suivent sans un jour d'arrêt n'en font qu'un.
//   - Ses droits commencent à l'ouverture s'il est déjà en cours, sinon avec lui. Ils sont dans
//     DroitsCumul, une ligne par année, et nulle part ailleurs.
//   - À sa fin, les deux nouvelles pensions sont demandées aussitôt : effet le premier jour du mois
//     qui suit, sauf s'il finit la veille d'un tel jour. Ensuite, plus aucun droit, quel que soit
//     l'emploi repris (L. 161-22-1-2 CSS).
//   - Régime général : le compte s'arrête au trimestre civil de l'effet, comme pour une première
//     pension (arret_du_compte). Agirc-Arrco : tout l'emploi compte, sur la tranche 1.
//   - Décès avant l'effet : la pension n'est jamais servie. Pour la réversion, elle est liquidée
//     fictivement au premier jour du mois qui suit le décès ; le compte s'arrête au décès.

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/agirc_arrco.hpp"
#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/population/schema.hpp"
#include "microsim/table/group_index.hpp"
#include "microsim/table/table.hpp"
#include "microsim/types.hpp"

#include <chrono>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace microsim::legislation {

// Dates d'application, pour dater les appels ; la règle, qui les lit dans
// params/cumul_emploi_retraite.csv, refuse une pension du régime général trop précoce. Un test
// vérifie que les deux premières sont celles du fichier.

/// Premiers droits (loi n° 2023-270 du 14 avril 2023, article 26 ; L. 161-22-1 CSS).
inline constexpr Date kOuvertureDroitsCumul = std::chrono::sys_days{std::chrono::year{2023} / 1 / 1};
/// Première nouvelle pension au régime général.
inline constexpr Date kPremiereNouvellePensionRg = std::chrono::sys_days{std::chrono::year{2023} / 9 / 1};
/// Première nouvelle pension Agirc-Arrco (ANI, article 91).
inline constexpr Date kPremiereNouvellePensionAgircArrco = std::chrono::sys_days{std::chrono::year{2024} / 1 / 1};

// --- Dates -----------------------------------------------------------------------------

/// Partie d'un emploi qui donne des droits : [debut, fin).
struct EmploiDeCumul {
    Date debut;
    std::optional<Date> fin;  ///< absente : emploi en cours

    friend bool operator==(const EmploiDeCumul&, const EmploiDeCumul&) = default;
};

/// Premier emploi privé commencé après le départ qui se poursuit après `ouverture` ; absent s'il
/// n'y en a pas. `eps` : épisodes de la personne, dans l'ordre chronologique. Une fois des droits
/// acquis, leur premier jour (droits_cumul::Debut) redonne le même emploi.
[[nodiscard]] std::optional<EmploiDeCumul> emploi_de_cumul(const EpisodeColumns& ep, std::span<const EpisodeId> eps,
                                                           Date depart, Date ouverture) noexcept;

/// Dates d'effet des deux nouvelles pensions ; absentes si l'emploi continue, ou si la personne ne
/// vit pas au-delà.
struct EffetsNouvellePension {
    std::optional<Date> rg;
    std::optional<Date> agirc_arrco;

    friend bool operator==(const EffetsNouvellePension&, const EffetsNouvellePension&) = default;
};
[[nodiscard]] EffetsNouvellePension effets_nouvelle_pension(const EmploiDeCumul& e,
                                                            const std::optional<Date>& deces) noexcept;

/// Effet d'une pension liquidée pour la seule réversion ; absent si le droit n'existait pas encore.
[[nodiscard]] constexpr std::optional<Date> effet_apres_deces(Date deces, Date premier_effet) noexcept {
    const Date x = first_of_month_plus(deces, std::chrono::months{1});
    return x >= premier_effet ? std::optional{x} : std::nullopt;
}

/// Jours de [debut, fin), dans une même année civile, en trentièmes de mois : 30 pour un mois
/// entier, 360 pour l'année.
[[nodiscard]] Jours trentiemes(Fenetre f) noexcept;

// --- Acquisition -----------------------------------------------------------------------

/// Une ligne de DroitsCumul.
struct DroitsDeCumul {
    Date debut;
    Cents salaire_porte_au_compte;
    Trimestres trimestres;
    Jours jours;
    CentiPoints points;

    friend bool operator==(const DroitsDeCumul&, const DroitsDeCumul&) = default;
};

/// Droits d'une année. Usage : commencer, ajouter chaque personne, executer.
class LotDroitsCumul {
public:
    void commencer(const ContexteRg& ctx, Year annee);
    /// Sans effet si aucun jour de l'année ne compte.
    void ajouter(PersonId p, const EmploiDeCumul& e, const std::optional<Date>& deces, const EpisodeColumns& ep,
                 std::span<const EpisodeId> eps);
    [[nodiscard]] BatchResult executer(const ContexteRg& ctx);

    [[nodiscard]] std::size_t size() const noexcept { return debut_.size(); }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return rg_.person(i); }
    [[nodiscard]] DroitsDeCumul droits(std::size_t i) const noexcept {
        return {debut_[i], rg_.salaire_porte_au_compte(i), rg_.trimestres_cotises(i), jours_[i],
                aa_.points(i).tranche_1};
    }

private:
    LotAcquisitionRg rg_;
    LotAcquisitionAgircArrco aa_;
    std::vector<Date> debut_;
    std::vector<Jours> jours_;
};

// --- Liquidation -----------------------------------------------------------------------

/// Colonnes de DroitsCumul lues par la nouvelle pension.
struct DroitsCumulColumns {
    ColumnView<const Year, DroitsCumulId> annee;
    ColumnView<const Cents, DroitsCumulId> salaire_porte_au_compte;
    ColumnView<const Trimestres, DroitsCumulId> trimestres;
    ColumnView<const Jours, DroitsCumulId> jours;
    ColumnView<const CentiPoints, DroitsCumulId> points;
};

/// Faits lus par la liquidation. Les vues et les index doivent survivre à la valeur.
struct FaitsNouvellePension {
    ColumnView<const Date, PersonId> birth;
    DroitsCumulColumns cumul;
    const GroupIndex<PersonId, DroitsCumulId>& cumul_de;
    /// Compte de la première pension : lu pour la seule année où elle a pris effet, dont ses
    /// trimestres réduisent ceux que la nouvelle peut retenir.
    DroitsRgColumns dr;
    const GroupIndex<PersonId, DroitsRgId>& droits_de;
};

struct DemandeNouvellePension {
    PersonId person;
    Date effet;
    std::optional<Date> deces;           ///< liquidation fictive, pour la réversion
    std::optional<Date> effet_premiere;  ///< première pension du régime général, s'il y en a une
};

struct NouvellePensionLiquidee {
    Trimestres trimestres;
    Cents pension;  ///< mensuelle ; nulle sans aucun trimestre

    friend bool operator==(const NouvellePensionLiquidee&, const NouvellePensionLiquidee&) = default;
};

/// Nouvelles pensions du régime général, dans l'ordre des demandes.
[[nodiscard]] BatchResult liquider_nouvelles_pensions(const ContexteRg& ctx, const FaitsNouvellePension& faits,
                                                      std::span<const DemandeNouvellePension> demandes,
                                                      std::vector<NouvellePensionLiquidee>& out);

/// Points acquis en cumul intégral, sur les lignes `rows` d'une personne. La pension Agirc-Arrco les
/// garde tels quels : coefficient de 1, aucune majoration.
[[nodiscard]] CentiPoints points_de_cumul(const DroitsCumulColumns& cols, std::span<const DroitsCumulId> rows) noexcept;

[[nodiscard]] constexpr PensionAgircArrco nouvelle_pension_agirc_arrco(CentiPoints points) noexcept {
    return {points, Taux{100'000}, CentiPoints{0}};
}

/// Montants d'une nouvelle pension du régime général : ni surcote, ni décote, ni minimum.
[[nodiscard]] constexpr MontantsPensionRg montants_nouvelle_pension(Cents pension) noexcept {
    return {.total = pension, .base = pension, .surcote = Cents{0}, .base_taux_plein = pension, .minimum = Cents{0}};
}

}  // namespace microsim::legislation
