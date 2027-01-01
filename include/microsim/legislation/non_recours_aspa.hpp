#pragma once

// Non-recours à l'ASPA : qui y aurait droit et ne la demande pas (J5, tâche 12 ; EAD-091).
//
// L'allocation n'est versée que sur demande (R. 815-33 CSS). La population ne dit pas qui demande : on l'impute.
// La DREES estime le taux de non-recours des personnes seules fin 2016, selon le montant mensuel auquel elles
// auraient droit (docs/sources-J5.md, § 15). Il baisse quand ce montant monte, puis remonte pour les
// plus élevés. L'imputation le suit, montant compris, en euros de 2016.
//
// Chacun décide pour soi, dans un couple aussi : le droit demande une demande par allocataire, et le plafond
// du couple avec un seul allocataire n'est pas le partage par moitié (L. 815-4). Le montant que chacun
// considère est celui qu'il aurait si les deux demandaient.
//
// Un seul tirage par personne, permanent : son rang. Elle renonce tant que ce rang est inférieur au taux de
// son montant. Le résultat ne dépend donc que de la situation du jour, comme l'allocation elle-même
// (module_aspa.hpp), et pas de l'histoire : aucune colonne n'est nécessaire, et l'audit le recalcule. Deux
// scénarios comparés ont les mêmes rangs.

#include "microsim/rng/philox.hpp"
#include "microsim/types.hpp"

#include <array>
#include <cstddef>

namespace microsim::legislation {

/// Tranches de montant mensuel de 100 €, en euros de 2016 : moins de 100 €, …, 600 à 700 €, 700 € et plus.
inline constexpr std::size_t kTranchesNonRecours = 8;
inline constexpr Cents kLargeurTrancheNonRecours{10'000};
inline constexpr Year kAnneeTauxNonRecours{2016};

using TauxParTranche = std::array<Taux, kTranchesNonRecours>;

/// Taux publiés, pour les personnes seules (DREES, fin 2016).
inline constexpr TauxParTranche kNonRecoursPublie{Taux{77'000}, Taux{55'000}, Taux{45'000}, Taux{37'000},
                                                  Taux{28'000}, Taux{22'000}, Taux{33'000}, Taux{43'000}};

struct NonRecoursAspaParams {
    /// Le levier : multiplie tous les taux. Nul : chacun demande ce à quoi il a droit. 100 000 : taux ci-dessous.
    Taux coefficient{0};
    TauxParTranche personnes_seules = kNonRecoursPublie;
    TauxParTranche couples = kNonRecoursPublie;  ///< hypothèse : aucun taux publié (EAD-091)

    /// Ces paramètres, ou nul si chacun demande (ContexteRg::non_recours_aspa).
    [[nodiscard]] const NonRecoursAspaParams* actifs() const noexcept {
        return coefficient > Taux{0} ? this : nullptr;
    }

    friend bool operator==(const NonRecoursAspaParams&, const NonRecoursAspaParams&) = default;
};

/// Clé des tirages : ceux de la simulation, ou ceux que l'audit refait.
struct CleNonRecours {
    rng::Seed seed;
    rng::Replication replication;
};

/// Probabilité de ne pas demander une allocation mensuelle `montant`. `prix` : niveau des prix de l'année
/// du montant, rapporté à celui de 2016.
[[nodiscard]] double probabilite_non_recours(const NonRecoursAspaParams& params, Cents montant, double prix,
                                             bool en_couple) noexcept;

/// La personne renonce à une allocation de ce montant.
[[nodiscard]] bool renonce_a_l_aspa(const NonRecoursAspaParams& params, const CleNonRecours& cle, PersonId p,
                                    Cents montant, double prix, bool en_couple) noexcept;

}  // namespace microsim::legislation
