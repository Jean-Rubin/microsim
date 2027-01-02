#pragma once

// Scénario d'exécution (SPEC.md § 10, tâche 10).
//
// Un scénario est une chaîne de fichiers TOML (base + surcouches, clé `extends`)
// suivie des `--set` de la ligne de commande, fusionnés puis décodés dans la
// structure Scenario. Sémantique de la fusion : docs/scenarios.md.
//
// Source unique de vérité (SPEC.md § 8.2) : les structures C++ ci-dessous et
// celles des paramètres (SyntheticParams, EngineParams, ReformeRg). Leurs
// initialiseurs de membres sont les valeurs par défaut ; leurs descripteurs
// (scenario/describe.hpp) listent chaque champ une fois, et servent à la
// lecture, à l'écriture canonique et à l'export du schéma (`microsim schema`).

#include "microsim/calibration/calage.hpp"
#include "microsim/engine/alignment.hpp"
#include "microsim/engine/transition_params.hpp"
#include "microsim/legislation/avpf.hpp"
#include "microsim/legislation/non_recours_aspa.hpp"
#include "microsim/legislation/backend.hpp"
#include "microsim/population/synthetic_params.hpp"
#include "microsim/types.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace microsim::scenario {

/// Backend de la législation (SPEC.md § 7.3) : Catala, ou liquidation native
/// (décision de la tâche 12), identique à Catala au centime près et plus rapide.
enum class BackendKind : std::uint8_t { Catala, Native };
/// Origine des cibles d'alignement démographique.
enum class AlignmentSource : std::uint8_t {
    None,     ///< aucune cible : risques de base seuls
    Fictive,  ///< cibles fictives de phase 1 (fictive_alignment)
    File,     ///< fichier CSV (alignment.file)
};
/// Conduite face à une cellule d'alignement impossible (SimulationOptions).
/// Volume de l'immigration nette : aucune, ou le solde migratoire de l'Insee.
enum class ImmigrationSource : std::uint8_t { None, File };

enum class AlignmentCheckMode : std::uint8_t { Report, Fail };
/// validate après chaque année : selon le build (Debug oui, Release non), oui, non.
enum class ValidateMode : std::uint8_t { Auto, Yes, No };
/// Audit des droits et pensions de l'année (legislation/audit.hpp).
enum class AuditMode : std::uint8_t { None, Yearly };
/// Compression des fichiers Parquet. Le niveau est fixé dans le code.
enum class Compression : std::uint8_t { Zstd, None };
/// Tables de l'état du monde que le panel individuel peut contenir.
enum class PanelTable : std::uint8_t {
    Persons,
    Unions,
    Filiations,
    Episodes,
    DroitsRg,
    DroitsAgircArrco,
    DroitsFp,
    Pensions,
    DroitsReversion,
    Allocations,
    ReductionsCumul,
    DroitsCumul,
};

/// Fichier d'entrée. Écrit relatif au fichier de scénario qui le déclare (au
/// dossier courant pour un --set) ; chemin absolu après résolution. Vide : absent.
struct InputFile {
    std::string path;
};

/// Dossier d'entrée (barèmes) : son empreinte couvre ses fichiers ordinaires.
struct InputDir {
    std::string path;
};

struct RunSection {
    std::uint32_t seed = 20201;
    /// Taille de population : foyers d'origine du générateur. Le nombre de
    /// personnes à T0 en découle (environ 2,3 vivantes par foyer) et figure au manifeste.
    std::uint32_t households = 1000;
    std::uint32_t replications = 1;
    /// Dernière année simulée, incluse. La première est synthetic.t0.
    Year last_year{2070};
};

struct LegislationSection {
    BackendKind backend = BackendKind::Catala;
    InputDir baremes;           ///< obligatoire : legislation/baremes
    InputFile hypotheses_macro; ///< obligatoire : params/hypotheses_macro.csv
    InputFile fonction_publique; ///< obligatoire : params/fonction_publique.csv
    InputFile carriere_longue;   ///< obligatoire : params/carriere_longue.csv
    InputFile duree_requise_avant_2023;  ///< obligatoire : params/duree_requise_avant_2023.csv
    InputFile cumul_emploi_retraite;     ///< obligatoire : params/cumul_emploi_retraite.csv
    InputFile retraite_progressive;      ///< obligatoire : params/retraite_progressive.csv
    InputFile taux_emploi;               ///< obligatoire : params/taux_emploi.csv
    InputDir demographie;                ///< obligatoire : params/demographie
    legislation::ReformeRg reforme_rg;
    legislation::ReformeAgircArrco reforme_agirc_arrco;
    legislation::ReformeAspa reforme_aspa;
    legislation::ReformeFp reforme_fp;
    legislation::ReformeCumul reforme_cumul;
    /// Jour où ces réformes sont annoncées : avant, un départ se décide d'après le droit en vigueur. Lue par le
    /// module ValeurOption seul, le seul à regarder au-delà de l'année qui vient. Absente : connues depuis
    /// toujours.
    std::optional<Date> date_annonce;
    legislation::AvpfParams avpf;  ///< imputation, commune au passé et à la simulation : pas une réforme
    legislation::NonRecoursAspaParams non_recours_aspa;  ///< de même
};

struct AlignmentSection {
    AlignmentSource source = AlignmentSource::None;
    InputFile file;  ///< obligatoire si source = file
    ThetaBounds theta;
};

/// Immigration nette (engine/immigration.hpp). Aucune par défaut ; scenarios/base.toml l'active.
struct ImmigrationSection {
    ImmigrationSource source = ImmigrationSource::None;
    InputFile file;  ///< obligatoire si source = file : params/cibles/population_insee.csv
};

/// Calage de la population de départ et duplication (calibration/calage.hpp). Désactivé par défaut.
struct CalageSection {
    CalageParams params;   ///< clés à plat dans [calage]
    InputFile population;  ///< obligatoire si des marges sont demandées : params/cibles/population_insee.csv
    InputFile moments;     ///< idem : params/cibles/moments.csv
};

struct ChecksSection {
    AlignmentCheckMode alignment = AlignmentCheckMode::Report;
    ValidateMode validate_each_year = ValidateMode::Auto;
    AuditMode audit = AuditMode::None;
};

struct OutputSection {
    std::vector<PanelTable> panel;  ///< vide : pas de panel individuel
    Compression compression = Compression::Zstd;
    std::uint32_t row_group_rows = 1U << 20U;
};

struct Scenario {
    /// Nom ([a-z0-9_-], 1 à 64 caractères) : préfixe du dossier d'exécution.
    std::string name;
    RunSection run;
    DepartureParams departure;
    LegislationSection legislation;
    AlignmentSection alignment;
    ImmigrationSection immigration;
    CalageSection calage;
    ChecksSection checks;
    OutputSection output;
    SyntheticParams synthetic;
    /// Moteur ; ses membres alignment et departure viennent des sections
    /// [alignment] et [departure] (engine_params()).
    EngineParams engine;
};

}  // namespace microsim::scenario
