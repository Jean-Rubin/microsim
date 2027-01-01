#pragma once

// Couche d'adaptation légale du régime général (SPEC.md § 6) : du bilan annuel,
// constat du moteur, aux entrées de l'acquisition. Rien ici n'est propre à
// Catala ; tout ce qui s'écarte du droit est inscrit au registre :
//   - EAD-015 : le bilan est en euros de l'année de base, converti en euros
//     courants de l'année par l'indice du salaire moyen ;
//   - EAD-016 : un agent public contractuel compte comme fonctionnaire, donc hors du régime
//     général ;
//   - EAD-008 : seul le chômage indemnisé donne des trimestres assimilés ;
//   - EAD-088 : les parents au foyer affiliés à l'assurance vieillesse sont imputés (avpf.hpp).
//   - EAD-021 : attribution des trimestres pour enfants. Ici, une seule
//     imputation : la mère qui a accouché est la première femme inscrite parmi les
//     parents de l'enfant (Births et le générateur l'inscrivent en premier).

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/backend.hpp"
#include "microsim/population/enums.hpp"
#include "microsim/population/schema.hpp"
#include "microsim/table/group_index.hpp"
#include "microsim/table/table.hpp"
#include "microsim/types.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <span>

namespace microsim::legislation {

struct EntreeAcquisitionRg {
    Cents salaire_annuel;           ///< emploi privé seul, euros courants de l'année
    Jours jours_chomage_indemnise;

    friend bool operator==(const EntreeAcquisitionRg&, const EntreeAcquisitionRg&) = default;
};

/// Entrées d'acquisition d'un bilan ; `indice_salaire` = I_w de l'année du bilan. L'emploi
/// public n'y entre pas : il donne des services (fonction_publique.hpp), que
/// carriere_effective.hpp rétablit au besoin.
[[nodiscard]] EntreeAcquisitionRg entree_acquisition_rg(const BilanAnnuel& b, double indice_salaire) noexcept;

/// Revenus d'activité d'un bilan, tous employeurs, primes comprises, en euros courants :
/// ressources de la réversion et de l'ASPA.
[[nodiscard]] Cents revenus_d_activite(const BilanAnnuel& b, double indice_salaire) noexcept;

// --- Arrêt du compte (J2, tâche 7) ---------------------------------------------------

/// Arrêt du compte pour une pension prenant effet à `effet` : le compte retient les
/// périodes antérieures à cette date, fin exclue. Article R. 351-1, 1° CSS
/// (LEGIARTI000006749339) : jusqu'au « dernier jour du trimestre civil » qui précède
/// l'entrée en jouissance. Vaut pour les cotisés et les assimilés, et pour la
/// surcote (circulaire CNAV n° 2018-04, § 2.1.2). Même règle pour un assuré décédé
/// sans pension, avec la date du décès (circulaire n° 2018-04, § 5).
[[nodiscard]] constexpr Date arret_du_compte(Date effet) noexcept { return first_of_quarter(effet); }

/// Trimestres civils de `annee` entièrement antérieurs à l'arrêt d'un compte clos par un fait du
/// `cloture` : l'année ne peut en valider davantage (circulaire CNAV n° 2018-04, § 3.2). Quatre si
/// le compte reste ouvert toute l'année, aucun après sa clôture.
[[nodiscard]] constexpr Trimestres trimestres_avant_arret(Year annee, const std::optional<Date>& cloture) noexcept {
    if (!cloture || year_of(*cloture) > annee) {
        return Trimestres{4};
    }
    if (year_of(*cloture) < annee) {
        return Trimestres{0};
    }
    const auto mois = static_cast<unsigned>(std::chrono::year_month_day{arret_du_compte(*cloture)}.month());
    return Trimestres{static_cast<Trimestres::rep>((mois - 1U) / 3U)};
}

/// Date à partir de laquelle les revenus d'activité d'un bénéficiaire de réversion sont
/// retenus après abattement (RessourcesRg::activite_abattable) : premier jour du mois
/// qui suit son 55e anniversaire. Article R. 353-1 CSS (LEGIARTI000038790257) ;
/// circulaire CNAV n° 2005-17, § 1442.
[[nodiscard]] constexpr Date debut_abattement_activite(Date naissance) noexcept {
    return first_of_month_plus(add_years(naissance, std::chrono::years{55}), std::chrono::months{1});
}

/// Part de la fenêtre `f` qui précède le départ (persons::DateDepart) : vide s'il la précède.
/// Seuls ces jours donnent des droits, dans tous les régimes : une personne partie n'en acquiert
/// plus par un emploi, sauf en cumul intégral, dont les droits sont à part (article L. 161-22-1
/// CSS, LEGIARTI000047453688).
[[nodiscard]] constexpr Fenetre avant_le_depart(Fenetre f, const std::optional<Date>& depart) noexcept {
    return depart && *depart < f.fin ? Fenetre{f.debut, std::max(f.debut, *depart)} : f;
}

/// Fait qui clôt le compte d'une personne au régime général : l'effet de sa pension ou, à
/// défaut, son décès (la réversion se calcule alors sur ce compte). Le départ seul ne le
/// clôt pas : si l'effet le suit, l'année du départ compte jusqu'à la veille du départ.
[[nodiscard]] constexpr std::optional<Date> cloture_du_compte(const std::optional<Date>& effet_rg,
                                                              const std::optional<Date>& deces) noexcept {
    return effet_rg ? effet_rg : deces;
}

/// Période de l'année portée au compte : l'année civile, ou [1er janvier, arrêt du
/// compte) l'année de sa clôture. Elle est vide pour une clôture de janvier à mars. Jamais rien
/// après le départ.
[[nodiscard]] Fenetre fenetre_acquisition(Year annee, const std::optional<Date>& cloture,
                                          const std::optional<Date>& depart) noexcept;

// --- Trimestres pour enfants (J2, tâche 6) ------------------------------------------

/// Colonnes lues pour établir les liens entre un parent et ses enfants.
struct FamillesColumns {
    ColumnView<const Sex, PersonId> sex;
    ColumnView<const Date, PersonId> birth;
    ColumnView<const std::optional<Date>, PersonId> death;
    ColumnView<const PersonId, FiliationId> parent;
    ColumnView<const PersonId, FiliationId> child;
    ColumnView<const Upbringing, FiliationId> upbringing;
    ColumnView<const Taux, PersonId> rang_avpf;  ///< persons::RangAvpf
    ColumnView<const Inaptitude, PersonId> inaptitude;
    ColumnView<const std::optional<Date>, PersonId> debut_inaptitude;
};

/// Ce que DroitsEnfants demande sur un couple (parent, enfant), date d'effet à part.
struct EntreeEnfantRg {
    Date naissance_enfant;
    QualiteParent qualite;
    Upbringing upbringing;
    std::optional<Date> deces_autre_parent;

    friend bool operator==(const EntreeEnfantRg&, const EntreeEnfantRg&) = default;
};

/// Filiations regroupées par parent et par enfant. Valeur dérivée : à reconstruire
/// après tout ajout à Persons ou à Filiations.
class FamillesRg {
public:
    explicit FamillesRg(const FamillesColumns& cols)
        : cols_{cols},
          par_parent_{GroupIndex<PersonId, FiliationId>::from_keys(cols.parent, cols.birth.size())},
          par_enfant_{GroupIndex<PersonId, FiliationId>::from_keys(cols.child, cols.birth.size())} {}

    [[nodiscard]] std::span<const FiliationId> enfants(PersonId parent) const noexcept { return par_parent_[parent]; }
    [[nodiscard]] EntreeEnfantRg entree(FiliationId f) const noexcept;
    [[nodiscard]] const FamillesColumns& colonnes() const noexcept { return cols_; }

private:
    FamillesColumns cols_;
    GroupIndex<PersonId, FiliationId> par_parent_;
    GroupIndex<PersonId, FiliationId> par_enfant_;
};

/// Trimestres civils de la fenêtre où une pension d'invalidité est payée (R. 351-12, 3° CSS) : quatre dès que la
/// pension court au début de la fenêtre, car elle est mensuelle et ne finit qu'à la retraite ; l'arrêt du compte les
/// borne (trimestres_avant_arret). Aucun si la personne est alors dans la fonction publique, dont l'invalidité est hors
/// du modèle (EAD-006).
[[nodiscard]] Trimestres trimestres_invalidite(const FamillesRg& familles, PersonId p, const EpisodeColumns& ep,
                                               std::span<const EpisodeId> eps, Fenetre f) noexcept;

}  // namespace microsim::legislation
