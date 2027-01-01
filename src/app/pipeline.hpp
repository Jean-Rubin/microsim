#pragma once

// Briques communes à `microsim run` (tâche 10) et `microsim compare` (tâche 11) :
// législation construite pour une exécution, préparation d'un scénario, dossier
// d'exécution, écriture des fichiers, options de simulation, population initiale.
// En-tête privé de microsim_app.

#include "microsim/app/manifest.hpp"
#include "microsim/calibration/calage.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/baremes_fp.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/native_backend.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/macro/hypotheses.hpp"
#include "microsim/output/table_data.hpp"
#include "microsim/population/population.hpp"
#include "microsim/rng/philox.hpp"
#include "microsim/scenario/load.hpp"

#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <vector>

namespace microsim::app::pipeline {

/// Législation construite pour une exécution : indices macro, barèmes de
/// simulation et backend. Non copiable : le contexte pointe sur ses membres.
class Legislation {
public:
    Legislation(const macro::HypothesesMacro& h, Year first, Year last) : indices_{h, first, last} {}
    Legislation(const Legislation&) = delete;
    Legislation& operator=(const Legislation&) = delete;

    /// Barèmes de [first + 1, last] (les indices doivent couvrir l'année précédente).
    std::expected<void, std::string> build(const legislation::BaremesRg& publies, legislation::ReformeRg reforme,
                                           legislation::ReformeAgircArrco reforme_aa,
                                           legislation::ReformeAspa reforme_aspa, legislation::ReformeFp reforme_fp,
                                           legislation::ReformeCumul reforme_cumul,
                                           const legislation::PartsFp& parts_fp, const SalaireParams& salaires,
                                           const legislation::AvpfParams& avpf,
                                           const legislation::NonRecoursAspaParams& non_recours_aspa,
                                           scenario::BackendKind kind);

    /// Les réformes de cette législation ne sont connues que le jour `annonce` ; avant, c'est `avant`, qui
    /// doit lui survivre (ContexteRg::connu_le).
    void annoncer(Date annonce, const legislation::ContexteRg& avant) noexcept {
        ctx_->avant_annonce = &avant;
        ctx_->annonce = annonce;
    }

    [[nodiscard]] const legislation::ContexteRg& context() const noexcept { return *ctx_; }
    [[nodiscard]] const macro::IndicesMacro& indices() const noexcept { return indices_; }
    [[nodiscard]] const legislation::BaremesRg& baremes() const noexcept {
        return catala_ ? catala_->baremes() : native_->baremes();
    }

private:
    macro::IndicesMacro indices_;
    SalaireParams salaires_;
    legislation::AvpfParams avpf_;
    legislation::NonRecoursAspaParams non_recours_aspa_;
    // Un seul des deux est construit, selon le scénario.
    std::unique_ptr<legislation::CatalaBackend> catala_;
    std::unique_ptr<legislation::NativeBackend> native_;
    std::unique_ptr<legislation::ContexteRg> ctx_;
};

/// Ce que l'exécution prépare avant de simuler. Toute erreur ici est une erreur
/// de scénario (code 2).
struct Prepared {
    std::unique_ptr<Legislation> reference;  ///< rejeu du passé : toujours le droit en vigueur
    std::unique_ptr<Legislation> simulated;  ///< simulation : avec la réforme du scénario
    EngineParams engine;
    SituationConjugale situation;  ///< population de départ (synthetic.situation)
    std::vector<Marge> marges;     ///< du calage ; vide : ni calage, ni duplication
};

[[nodiscard]] std::expected<Prepared, std::string> prepare(const scenario::Scenario& s);

[[nodiscard]] std::string describe_failure(const YearFailure& f);

/// Réserve <out>/<base>, ou -2, -3… si le nom est pris : jamais d'écrasement.
[[nodiscard]] std::expected<std::filesystem::path, std::string> claim_run_dir(const std::filesystem::path& out,
                                                                             const std::string& base);

[[nodiscard]] std::expected<void, std::string> write_text(const std::filesystem::path& file, const std::string& text);

/// Réglages d'écriture communs à tous les fichiers d'une exécution.
struct WriterConfig {
    scenario::Compression compression = scenario::Compression::Zstd;
    std::uint32_t row_group_rows = 1U << 20U;
    std::string scenario_sha256;  ///< métadonnée de chaque fichier Parquet
};

class Writer {
public:
    Writer(std::filesystem::path dir, WriterConfig config) : dir_{std::move(dir)}, config_{std::move(config)} {}

    std::expected<void, std::string> table(const std::string& relative, const output::TableData& t,
                                           const std::string& table_name);
    std::expected<void, std::string> text(const std::string& relative, const std::string& content);

    [[nodiscard]] const std::vector<OutputFile>& outputs() const noexcept { return outputs_; }

private:
    std::expected<void, std::string> record(const std::string& relative, std::uint64_t rows);

    std::filesystem::path dir_;
    WriterConfig config_;
    std::vector<OutputFile> outputs_;
};

/// Numéro de réplication sur 4 chiffres (rep-0001).
[[nodiscard]] std::string rep_suffix(std::uint32_t r);

/// Options de simulation du scénario (contrôles, audit, réplication) ; last_year
/// est la dernière année du scénario.
[[nodiscard]] SimulationOptions simulation_options(const scenario::Scenario& s, const Prepared& p,
                                                   rng::Replication rep);

/// Population synthétique de la réplication, droits rejoués avec le droit en vigueur, calée et dupliquée si
/// le scénario le demande ; le compte rendu du calage va alors dans `rapport`. Erreur : message (code 3).
[[nodiscard]] std::expected<Population, std::string> initial_population(
    const scenario::Scenario& s, const Prepared& p, rng::Replication rep,
    std::optional<RapportCalage>* rapport = nullptr);

/// Comptes rendus de calage des réplications : une ligne sur `out`, et le texte de calage.csv.
class JournalCalage {
public:
    void ajouter(rng::Replication rep, const RapportCalage& r, std::ostream& out);
    [[nodiscard]] bool vide() const noexcept { return lignes_.empty(); }
    [[nodiscard]] std::string csv() const;

private:
    std::string lignes_;
};

/// Replanifie les départs et les effets de T0 avec le droit simulé, s'il est réformé : le rejeu
/// les a planifiés avec le droit en vigueur. Un levier sans date (durée requise, acquisition,
/// trimestres pour enfants) vaut dès T0 et peut fermer un départ pour carrière longue, que la
/// liquidation refuserait. Un levier daté d'après T0 ne change rien : mêmes lois, mêmes tirages.
void replanifier_t0(Population& pop, const scenario::Scenario& s, const Prepared& p, rng::Replication rep);

}  // namespace microsim::app::pipeline
