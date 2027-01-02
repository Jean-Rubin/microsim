#pragma once

// Assurance vieillesse des parents au foyer (AVPF, article L. 381-1 CSS) : qui en relève, et combien
// de mois par an (J5, tâche 10 bis).
//
// La population ne connaît ni les prestations familiales, ni les ressources du ménage, ni les aidants.
// L'affiliation est donc imputée (EAD-088, docs/sources-J5.md, § 14), à partir de ce qu'elle connaît :
// les enfants et leur âge, l'emploi, l'âge et le sexe. Une personne relève de l'AVPF le premier
// jour d'un mois si :
//   - elle a un enfant de moins de trois ans, ou une famille nombreuse ;
//   - elle n'a pas d'emploi, ou elle a un emploi privé mais n'en avait pas deux ans plus tôt : le
//     plafond de ressources se juge sur une année de référence passée ;
//   - son rang (persons::RangAvpf) est inférieur à la part des familles éligibles qui sont affiliées,
//     observée par la Cnaf.
//
// Ce que ces mois valent (trimestres, salaire porté au compte) est du droit : Rg_acquisition.

#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/adaptation_rg.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/types.hpp"

#include <chrono>
#include <cstdint>
#include <span>

namespace microsim::legislation {

/// Le levier : sans affiliation, l'AVPF n'existe ni dans le passé, ni ensuite.
enum class AffiliationAvpf : std::uint8_t { Aucune, Imputee };

/// Parts des personnes éligibles qui sont affiliées, en cent-millièmes. Réglées sur les effectifs de la
/// Cnaf, jamais sur les moments de la population (docs/sources-J5.md, § 14).
struct AvpfParams {
    AffiliationAvpf affiliation = AffiliationAvpf::Imputee;
    Taux part_meres_avant_1978{75'000};         ///< allocation de la mère au foyer, puis salaire unique majoré
    Taux part_jeune_enfant{87'700};             ///< mères d'un enfant de moins de trois ans, depuis 1978
    Taux part_famille_nombreuse{100'000};       ///< mères d'au moins trois enfants, depuis 1978
    Taux part_peres{22'000};                    ///< pères, dans les deux cas, depuis 1985

    /// Ces paramètres, ou nul si personne n'est affilié (ContexteRg::avpf).
    [[nodiscard]] const AvpfParams* actifs() const noexcept {
        return affiliation == AffiliationAvpf::Imputee ? this : nullptr;
    }

    friend bool operator==(const AvpfParams&, const AvpfParams&) = default;
};

/// Mois civils de la fenêtre `f` dont le premier jour remplit ces conditions, pour la personne `p`.
/// `eps` : tous ses épisodes, dans l'ordre chronologique. Zéro si `ctx.avpf` est nul. Sans allocation.
[[nodiscard]] std::chrono::months mois_avpf(const ContexteRg& ctx, const FamillesRg& familles, PersonId p,
                                            const EpisodeColumns& ep, std::span<const EpisodeId> eps,
                                            Fenetre f) noexcept;

}  // namespace microsim::legislation
