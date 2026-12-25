#pragma once

// Barèmes des transitions entre emploi et retraite (J4 bis, tâche 1) : carrières longues, cumul
// emploi-retraite, retraite progressive. Données et non droit, comme baremes_rg.hpp ; chargées
// depuis params/{carriere_longue,duree_requise_avant_2023,cumul_emploi_retraite,
// retraite_progressive}.csv. Règles, sources, projection et cas types : docs/sources-J4bis.md.
// La simulation ne les lit pas encore : les tâches 2, 6, 7 et 8 de J4 bis les branchent.

#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/macro/hypotheses.hpp"
#include "microsim/types.hpp"

#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <vector>

namespace microsim::legislation {

/// Condition de début d'activité (D. 351-1-3 CSS, D. 16-3 CPCMR) : cinq trimestres à la fin de
/// l'année du 16e, 18e, 20e ou 21e anniversaire, quatre pour une naissance d'octobre à décembre.
/// Qui remplit une condition remplit aussi les suivantes.
enum class DebutAvant : std::uint8_t { Ans16, Ans18, Ans20, Ans21 };

/// Départ anticipé ouvert par un début d'activité.
struct RegleCarriereLongue {
    std::chrono::months age;         ///< âge abaissé
    Trimestres trimestres_en_plus;  ///< à ajouter à la durée requise ; la durée cotisée doit atteindre le total

    friend bool operator==(const RegleCarriereLongue&, const RegleCarriereLongue&) = default;
};

/// Règle des pensions prenant effet à compter de `effet_debut`, pour les assurés nés à partir de
/// `ne_a_partir_du`, jusqu'à la ligne suivante de la même rédaction et du même début.
struct LigneCarriereLongue {
    Date effet_debut;
    DebutAvant debut;
    Date ne_a_partir_du;
    RegleCarriereLongue regle;
};

/// Règle propre à un début d'activité ; absente si la rédaction en vigueur à `effet` ne prévoit
/// rien pour ce début ou cette génération. L'âge peut dépasser l'âge légal de la génération
/// (voie « 21 ans ») : l'appelant garde le plus petit des deux. Un assuré essaie toutes les
/// conditions qu'il remplit, et pas seulement la plus stricte : avant le 01/09/2023, un début
/// avant 16 ans demande huit trimestres de plus qu'un début avant 20 ans.
[[nodiscard]] std::optional<RegleCarriereLongue> regle_carriere_longue(std::span<const LigneCarriereLongue> lignes,
                                                                       DebutAvant debut, Date naissance,
                                                                       Date effet) noexcept;

/// Durée requise d'une pension prenant effet avant le 01/09/2023 (L. 161-17-3 CSS, rédaction de
/// 2014), pour les assurés nés à partir de `ne_a_partir_du`, jusqu'à la ligne suivante.
struct DureeRequise {
    Date ne_a_partir_du;
    Trimestres duree;
};

/// Durée de la génération ; absente avant la première ligne (EAD-011).
[[nodiscard]] std::optional<Trimestres> duree_requise_avant_2023(std::span<const DureeRequise> lignes,
                                                                 Date naissance) noexcept;

/// Année de la valeur publiée du seuil de cumul (D. 161-2-8 CSS).
inline constexpr Year kReferenceSeuilCumul{2027};

struct ParametresCumul {
    Date nouvelles_regles_debut;  ///< date d'effet de la première pension de base, à partir de laquelle elles valent
    Cents seuil_annuel;           ///< en kReferenceSeuilCumul
    Taux part_avant_age_legal;    ///< du revenu, sans seuil
    Taux part_apres_age_legal;    ///< du revenu au-delà du seuil
    // Anciennes règles.
    Taux plafond_smic;                       ///< du SMIC mensuel, plancher du plafond de cumul
    std::chrono::hours plafond_smic_heures;  ///< par an, pour convertir le SMIC horaire
    Taux part_revenu_csg;                    ///< part du salaire brut comparée au plafond
    // Seconde pension.
    Date droits_nouveaux_debut;               ///< premiers emplois de cumul intégral qui ouvrent des droits
    Date seconde_pension_debut;               ///< première date d'effet possible au régime de base
    Taux seconde_pension_plafond;             ///< du PASS annuel, par pension de base
    Date seconde_pension_plafond_abrogation;  ///< pas de plafond pour un effet à cette date ou après
};

struct ParametresRetraiteProgressive {
    std::chrono::months age_minimum;
    Date age_minimum_debut;  ///< première date d'effet où cet âge s'applique
    Trimestres duree_minimale;  ///< tous régimes de base
    Taux quotite_minimale;
    Taux quotite_maximale;
    Taux minoration_maximale;  ///< du taux plein
};

struct BaremesTransitions {
    std::vector<LigneCarriereLongue> carriere_longue;  ///< par rédaction, début, puis naissance croissants
    std::vector<DureeRequise> duree_avant_2023;        ///< naissances strictement croissantes
    ParametresCumul cumul;
    ParametresRetraiteProgressive progressive;
};

/// Charge les quatre fichiers depuis `dossier` (params/).
[[nodiscard]] std::expected<BaremesTransitions, BaremeLoadError> charger_baremes_transitions(
    const std::filesystem::path& dossier);

/// Seuil annuel de cumul au 1er janvier de chaque année de [premiere, derniere], sans valeur avant
/// kReferenceSeuilCumul : le seuil n'existait pas. Il suit le PASS du modèle, donc I_w (EAD-015) :
/// valeur publiée × I_w(y) / I_w(2027), au centime. Erreur si les indices ne couvrent pas la plage
/// ou l'année de référence.
[[nodiscard]] std::expected<std::vector<MontantDateRg>, BaremeLoadError> projeter_seuil_cumul(
    Cents seuil_annuel, const macro::IndicesMacro& indices, Year premiere, Year derniere);

}  // namespace microsim::legislation
