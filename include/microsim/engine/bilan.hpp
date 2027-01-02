#pragma once

// Bilan annuel (SPEC.md § 3.1 et § 6) : frontière entre le moteur et la couche
// d'adaptation légale.
//
// Fonction pure : (épisodes d'une personne, fenêtre [début, fin)) → constat typé
// de ce qui s'est passé dans la fenêtre. Le bilan ne contient AUCUNE notion de
// droit : ni trimestres, ni plafond, ni régime. La couche d'adaptation
// (legislation/adaptation_rg.hpp) le traduit en entrées législatives.
//
// Trois usages, trois fenêtres :
//   - l'année civile t, après l'étape a (acquisition annuelle, étape e) ;
//   - [1er janvier, arrêt du compte) l'année du départ : premier jour du trimestre
//     civil de la date d'effet (legislation::fenetre_acquisition) ;
//   - la même, pour chaque date candidate, pour projeter l'acquisition de l'année à venir
//     (module TauxPlein) : un épisode ouvert (fin absente) court jusqu'à la fin de
//     la fenêtre, ce qui prolonge la situation en cours sans code particulier.
//
// Conventions du modèle (pas du droit) :
//   - un épisode qui déborde de la fenêtre est découpé à la fenêtre, et un
//     morceau qui couvre plusieurs années civiles est découpé par année ;
//   - salaire annuel d'un épisode, une année donnée = Wage × profil à l'âge atteint cette année × structure de l'année
//     (population/carriere.hpp, SalaireParams), au centime le plus proche ;
//   - salaire d'un morceau = ce salaire × jours du morceau / jours de son année civile
//     (365 ou 366), arrondi au centime le plus proche, égalité loin de zéro, une
//     fois par morceau. Wage est un salaire annuel en euros de l'année de base
//     (macro/hypotheses.hpp) : le bilan aussi.

#include "microsim/population/carriere.hpp"
#include "microsim/population/enums.hpp"
#include "microsim/population/schema.hpp"
#include "microsim/table/table.hpp"
#include "microsim/types.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <span>

namespace microsim {

/// Fenêtre [debut, fin).
struct Fenetre {
    Date debut;
    Date fin;
};

/// Année civile t : [1er janvier t, 1er janvier t+1).
[[nodiscard]] Fenetre annee_civile(Year t) noexcept;

/// Emplois salariés distingués par le bilan.
enum class Emploi : std::uint8_t { Prive = 0, FpSedentaire = 1, FpActive = 2 };
inline constexpr std::size_t kEmploiCount = 3;

struct BilanAnnuel {
    /// Salaire perçu dans la fenêtre, par emploi, en euros de l'année de base.
    std::array<Cents, kEmploiCount> salaire{};
    /// Jours passés dans chaque état (indice state_index).
    std::array<Jours, kEpisodeStateCount> jours{};
    // Emploi public (sédentaire et actif) ramené au temps complet (J4 bis, tâche 9) : ce qu'il
    // aurait rapporté, et ses jours pondérés par la quotité. À temps plein, la somme des salaires
    // publics, et cent fois les jours.
    Cents salaire_public_temps_plein{};
    CentiJours jours_publics_ponderes{};

    [[nodiscard]] Cents salaire_de(Emploi e) const noexcept { return salaire[static_cast<std::size_t>(e)]; }
    [[nodiscard]] Jours jours_en(EpisodeState s) const noexcept { return jours[state_index(s)]; }
    /// Au moins un jour hors retraite dans la fenêtre.
    [[nodiscard]] bool actif() const noexcept;

    friend bool operator==(const BilanAnnuel&, const BilanAnnuel&) = default;
};

/// Ce que le salaire d'un épisode doit à la personne. `params` nul : aucun profil par âge.
struct SalarieColumns {
    const SalaireParams* params = nullptr;
    ColumnView<const PersonId, EpisodeId> person{};
    ColumnView<const Date, PersonId> birth{};
    // Part des primes d'un fonctionnaire (legislation/fonction_publique.hpp).
    ColumnView<const Diploma, PersonId> diploma{};
    ColumnView<const MilliLog, PersonId> effet{};
};

/// Colonnes d'épisodes lues par le bilan.
struct EpisodeColumns {
    ColumnView<const Date, EpisodeId> start;
    ColumnView<const std::optional<Date>, EpisodeId> end;
    ColumnView<const EpisodeState, EpisodeId> state;
    ColumnView<const Cents, EpisodeId> wage;  ///< à la quotité, hors profil par âge : voir salaire_annuel
    ColumnView<const Quotite, EpisodeId> quotite;
    SalarieColumns salarie{};
};

/// Salaire de l'emploi `ep`, à sa quotité, pour l'année civile `annee` entière, en euros de l'année de base.
[[nodiscard]] Cents salaire_annuel(const EpisodeColumns& cols, EpisodeId ep, Year annee) noexcept;

/// Salaire d'un emploi à temps complet, d'après celui d'un emploi à la quotité `q` : au centime
/// le plus proche. À temps plein, le salaire lui-même. `salaire` ≥ 0, q > 0.
[[nodiscard]] constexpr Cents salaire_au_temps_complet(Cents salaire, Quotite q) noexcept {
    return Cents{(2 * salaire.value() * kTempsPlein.value() + q.value()) / (2 * q.value())};
}
/// L'inverse : salaire à la quotité `q` d'un emploi payé `salaire` à temps complet.
[[nodiscard]] constexpr Cents salaire_a_la_quotite(Cents salaire, Quotite q) noexcept {
    return Cents{(salaire.value() * q.value() + kTempsPlein.value() / 2) / kTempsPlein.value()};
}

/// Bilan des épisodes `eps` (ceux d'une personne, dans n'importe quel ordre) sur
/// la fenêtre `f`. Sans allocation.
[[nodiscard]] BilanAnnuel bilan(const EpisodeColumns& cols, std::span<const EpisodeId> eps, Fenetre f) noexcept;

/// Chômage indemnisé d'une fenêtre, et salaire de l'emploi qui le précède.
struct ChomageIndemnise {
    Jours jours{};
    /// Ce que cet emploi aurait rapporté pendant ces jours, en euros de l'année de base.
    Cents salaire_reference{};

    friend bool operator==(const ChomageIndemnise&, const ChomageIndemnise&) = default;
};

/// Jours de chômage indemnisé de la fenêtre `f` dont le dernier emploi est de type `e`.
/// `eps` : TOUS les épisodes de la personne, dans l'ordre chronologique, car le dernier
/// emploi peut précéder la fenêtre de plusieurs années. Un chômage sans emploi antérieur
/// ne compte pas. Sans allocation.
[[nodiscard]] ChomageIndemnise chomage_apres_emploi(const EpisodeColumns& cols, std::span<const EpisodeId> eps,
                                                    Emploi e, Fenetre f) noexcept;

/// Suffixe de `eps` (épisodes d'une personne, dans l'ordre chronologique) qui
/// touche [debut, +∞) : les épisodes en cours ou terminés après `debut`. Les
/// carrières étant contiguës, c'est tout ce que le bilan d'une fenêtre qui
/// commence à `debut` peut lire ; la recherche part de la fin.
[[nodiscard]] std::span<const EpisodeId> episodes_depuis(const EpisodeColumns& cols, std::span<const EpisodeId> eps,
                                                         Date debut) noexcept;

/// Emploi de la retraite progressive d'une personne, s'il y en a eu une : le premier emploi à
/// temps partiel commencé avant le départ (absent : pas encore partie). Le modèle ne connaît pas
/// d'autre temps partiel avant le départ (ProgressiveInconsistent). `eps` : tous ses épisodes,
/// dans l'ordre chronologique. Sans allocation.
[[nodiscard]] std::optional<EpisodeId> emploi_progressif(const EpisodeColumns& cols, std::span<const EpisodeId> eps,
                                                         std::optional<Date> depart) noexcept;

/// Salaire d'un morceau [debut, fin) d'un emploi de salaire annuel `wage`, inclus
/// dans une seule année civile. Exposé pour les tests.
[[nodiscard]] Cents salaire_morceau(Cents wage, Date debut, Date fin) noexcept;

}  // namespace microsim
