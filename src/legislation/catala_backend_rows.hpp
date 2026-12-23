#pragma once

// Calcul d'une ligne de lot par le backend Catala (en-tête privé de
// src/legislation/, avec catala_glue.hpp). CatalaBackend s'en sert ; les bancs
// d'essai (bench/, tâche 12) aussi, pour mesurer séparément la construction des
// entrées, l'appel du champ d'application et la lecture des sorties, avec le code
// de production lui-même.
//
// Toutes ces fonctions s'appellent sous catala_do (detail::run_rows) : elles ne
// créent aucun objet C++ non trivialement destructible.

#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/decote_rg.hpp"
#include "microsim/legislation/sam_rg.hpp"

#include "catala_glue.hpp"

extern "C" {
#include <Rg_acquisition.h>
#include <Rg_enfants.h>
#include <Rg_liquidation.h>
#include <Rg_reversion.h>
#include <Rg_service.h>
}

#include <cstddef>
#include <optional>

namespace microsim::legislation::detail {

// --- Acquisition ------------------------------------------------------------------

struct AcquisitionBatch {
    const AcquisitionRgIn* in;
    const AcquisitionRgOut* out;
    const ValeursAnnuellesRg* valeurs;
    const ReformeRg* reforme;
};

/// Remplit la structure d'entrée Catala de la ligne i (valeurs dans le tas Catala).
void acquisition_entree(const AcquisitionBatch& b, std::size_t i, RgAcquisition__AcquisitionAnnuelle_in& in);

/// Recopie les résultats Catala de la ligne i dans les colonnes de sortie.
[[nodiscard]] std::optional<LegislationError> acquisition_sortie(const AcquisitionBatch& b, std::size_t i,
                                                                 const RgAcquisition__AcquisitionAnnuelle& r);

/// RowFunction de run_rows : entrée, appel, sortie. `context` : AcquisitionBatch.
[[nodiscard]] std::optional<LegislationError> acquisition_row(const void* context, std::size_t i);

// --- Liquidation ------------------------------------------------------------------

/// Vérifie les barèmes de la ligne i de la carrière (MissingBareme, avant toute
/// allocation Catala), puis construit la liste Catala de ses LigneCarriere.
/// Partagée par LiquidationRg et SamRg.
[[nodiscard]] std::optional<LegislationError> carriere_entree(const CarriereRg& c, std::size_t i, Date date_effet,
                                                              const BaremesRg& baremes,
                                                              const catala_array*& carriere_out);

struct LiquidationBatch {
    const LiquidationRgIn* in;
    const LiquidationRgOut* out;
    const BaremesRg* baremes;
    const ReformeRg* reforme;
};

/// Vérifie les barèmes de la ligne i (MissingBareme, avant toute allocation
/// Catala), puis remplit la structure d'entrée : carrière et `contexte`.
[[nodiscard]] std::optional<LegislationError> liquidation_entree(const LiquidationBatch& b, std::size_t i,
                                                                 RgLiquidation__LiquidationRg_in& in);

[[nodiscard]] std::optional<LegislationError> liquidation_sortie(const LiquidationBatch& b, std::size_t i,
                                                                 const RgLiquidation__LiquidationRg& res);

/// RowFunction de run_rows. `context` : LiquidationBatch.
[[nodiscard]] std::optional<LegislationError> liquidation_row(const void* context, std::size_t i);

// --- Décote seule (DecoteRg, tâche 12) -----------------------------------------------

struct DecoteBatch {
    const DecoteRgIn* in;
    const DecoteRgOut* out;
};

void decote_entree(const DecoteBatch& b, std::size_t i, RgLiquidation__DecoteRg_in& in);

[[nodiscard]] std::optional<LegislationError> decote_sortie(const DecoteBatch& b, std::size_t i,
                                                            const RgLiquidation__DecoteRg& r);

/// RowFunction de run_rows. `context` : DecoteBatch.
[[nodiscard]] std::optional<LegislationError> decote_row(const void* context, std::size_t i);

// --- SAM seul (SamRg, tâche 12) ----------------------------------------------------

struct SamBatch {
    const SamRgIn* in;
    const SamRgOut* out;
};

[[nodiscard]] std::optional<LegislationError> sam_entree(const SamBatch& b, std::size_t i, RgLiquidation__SamRg_in& in);

[[nodiscard]] std::optional<LegislationError> sam_sortie(const SamBatch& b, std::size_t i,
                                                         const RgLiquidation__SamRg& r);

/// RowFunction de run_rows. `context` : SamBatch.
[[nodiscard]] std::optional<LegislationError> sam_row(const void* context, std::size_t i);

}  // namespace microsim::legislation::detail
