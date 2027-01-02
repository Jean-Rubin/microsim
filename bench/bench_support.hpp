#pragma once

// Outils communs aux bancs d'essai du backend Catala (tâche 12,
// docs/mesures-catala-J1.md) :
//   - BenchLegislation : barèmes publiés prolongés par les hypothèses du COR,
//     backend Catala, comme une exécution réelle ;
//   - TimedBackend : décorateur qui chronomètre chaque lot et compte lots et
//     lignes, par famille ; il satisfait LegislationBackend et ne change rien au
//     code de production ;
//   - RecordingBackend : décorateur qui enregistre les entrées réelles des lots
//     (rejeu d'une population synthétique), rejouées ensuite par les bancs.
// Aucun de ces outils n'est lié au binaire microsim.

#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/baremes_fp.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/native_backend.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/macro/hypotheses.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace microsim::bench {

// --- Législation ------------------------------------------------------------------

/// Hypothèses macro du scénario de référence (params/hypotheses_macro.csv).
[[nodiscard]] macro::HypothesesMacro cor_hypotheses();

/// Barèmes publiés (legislation/baremes) prolongés de 1901 à 2100.
[[nodiscard]] legislation::BaremesRg bench_baremes(const macro::IndicesMacro& indices);

/// Versants et primes (params/fonction_publique.csv).
[[nodiscard]] legislation::PartsFp bench_parts_fp();

/// Législation complète pour les bancs. Non copiable : le contexte pointe sur
/// ses membres. Arrête le processus si un fichier manque (outil de mesure).
class BenchLegislation {
public:
    explicit BenchLegislation(legislation::ReformeRg reforme = {}, legislation::ReformeAgircArrco reforme_aa = {},
                              legislation::ReformeAspa reforme_aspa = {}, legislation::ReformeFp reforme_fp = {},
                              legislation::ReformeCumul reforme_cumul = {});
    BenchLegislation(const BenchLegislation&) = delete;
    BenchLegislation& operator=(const BenchLegislation&) = delete;

    [[nodiscard]] const macro::IndicesMacro& indices() const noexcept { return indices_; }
    [[nodiscard]] const legislation::CatalaBackend& backend() const noexcept { return *backend_; }
    /// Backend natif sur les mêmes barèmes et la même réforme.
    [[nodiscard]] const legislation::NativeBackend& native() const noexcept { return *native_; }
    [[nodiscard]] const legislation::ContexteRg& context() const noexcept { return ctx_; }

private:
    macro::IndicesMacro indices_;
    std::unique_ptr<legislation::CatalaBackend> backend_;
    std::unique_ptr<legislation::NativeBackend> native_;
    legislation::ContexteRg ctx_;
};

/// Arrête le processus avec un message (erreurs de préparation des bancs).
[[noreturn]] void die(const std::string& message);

// --- Chronométrage par lot ---------------------------------------------------------

/// Temps, appels et lignes d'une famille. Les lots envoient leurs tranches en
/// parallèle (lots_rg.hpp) : on compte le temps MURAL pendant lequel au moins un
/// appel de la famille est en cours (union des intervalles), et non la somme des
/// durées des appels. `batches` compte les appels, c'est-à-dire les tranches :
/// il ne dépend pas du nombre de threads.
struct FamilyStats {
    std::atomic<std::int64_t> nanoseconds{0};
    std::atomic<std::int64_t> batches{0};
    std::atomic<std::int64_t> rows{0};

    /// Début d'un appel.
    void debut() {
        const auto now = std::chrono::steady_clock::now();
        const std::lock_guard lock{mutex_};
        if (en_cours_++ == 0) {
            depuis_ = now;
        }
    }
    /// Fin d'un appel de `n` lignes.
    void fin(std::size_t n) {
        const auto now = std::chrono::steady_clock::now();
        batches += 1;
        rows += static_cast<std::int64_t>(n);
        const std::lock_guard lock{mutex_};
        if (--en_cours_ == 0) {
            nanoseconds += std::chrono::duration_cast<std::chrono::nanoseconds>(now - depuis_).count();
        }
    }
    [[nodiscard]] double seconds() const noexcept { return static_cast<double>(nanoseconds.load()) * 1e-9; }

private:
    std::mutex mutex_;
    int en_cours_ = 0;
    std::chrono::steady_clock::time_point depuis_{};
};

struct BackendStats {
    FamilyStats acquisition;
    FamilyStats acquisition_aa;  ///< points Agirc-Arrco
    FamilyStats acquisition_fp;  ///< services de la fonction publique
    FamilyStats coordination_fp;  ///< droit, rétablissement et enfants, fonction publique et régime général
    FamilyStats liquidation_fp;
    FamilyStats rafp;  ///< points, prestations et rentes de la retraite additionnelle
    FamilyStats reversion_fp;  ///< réversion publique et de la RAFP, condition de mariage comprise
    FamilyStats liquidation_aa;
    FamilyStats service_aa;
    FamilyStats minimum;
    FamilyStats reversion_aa;
    FamilyStats aspa;
    FamilyStats cumul;  ///< emploi et retraite
    FamilyStats nouvelle_pension;  ///< droits acquis en cumul intégral
    FamilyStats fraction_progressive;  ///< part versée d'une retraite progressive
    FamilyStats enfants;
    FamilyStats liquidation;
    FamilyStats reversion;
    FamilyStats service;
    FamilyStats debut_activite;  ///< une ligne par personne, l'année de ses 21 ans

    [[nodiscard]] double seconds() const noexcept {
        return acquisition.seconds() + acquisition_aa.seconds() + acquisition_fp.seconds() +
               coordination_fp.seconds() + liquidation_fp.seconds() + rafp.seconds() + reversion_fp.seconds() + liquidation_aa.seconds() +
               service_aa.seconds() + minimum.seconds() + reversion_aa.seconds() + aspa.seconds() + cumul.seconds() + nouvelle_pension.seconds() + fraction_progressive.seconds() + enfants.seconds() + liquidation.seconds() +
               reversion.seconds() + service.seconds() + debut_activite.seconds();
    }
};

/// Décorateur chronométré : une lecture de steady_clock avant et après chaque
/// appel (une tranche de lot, jamais un individu). Sûr pour des appels
/// simultanés ; temps mural et appels comptés comme dit FamilyStats.
template <legislation::LegislationBackend B>
class TimedBackend {
public:
    explicit TimedBackend(const B& backend) noexcept : backend_{&backend} {}

    [[nodiscard]] legislation::BatchResult acquisition_rg(Year annee, const legislation::AcquisitionRgIn& in,
                                                          const legislation::AcquisitionRgOut& out) const {
        stats_.acquisition.debut();
        auto r = backend_->acquisition_rg(annee, in, out);
        stats_.acquisition.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult acquisition_agirc_arrco(
        Year annee, const legislation::AcquisitionAgircArrcoIn& in,
        const legislation::AcquisitionAgircArrcoOut& out) const {
        stats_.acquisition_aa.debut();
        auto r = backend_->acquisition_agirc_arrco(annee, in, out);
        stats_.acquisition_aa.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult acquisition_fp(Year annee, const legislation::AcquisitionFpIn& in,
                                                          const legislation::AcquisitionFpOut& out) const {
        stats_.acquisition_fp.debut();
        auto r = backend_->acquisition_fp(annee, in, out);
        stats_.acquisition_fp.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult droit_pension_fp(const legislation::DroitPensionFpIn& in,
                                                      const legislation::DroitPensionFpOut& out) const {
        stats_.coordination_fp.debut();
        auto r = backend_->droit_pension_fp(in, out);
        stats_.coordination_fp.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult retablissement_rg(const legislation::RetablissementRgIn& in,
                                                      const legislation::RetablissementRgOut& out) const {
        stats_.coordination_fp.debut();
        auto r = backend_->retablissement_rg(in, out);
        stats_.coordination_fp.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult enfants_fp(const legislation::EnfantsFpIn& in,
                                                      const legislation::EnfantsFpOut& out) const {
        stats_.coordination_fp.debut();
        auto r = backend_->enfants_fp(in, out);
        stats_.coordination_fp.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult liquidation_fp(const legislation::LiquidationFpIn& in,
                                                          const legislation::LiquidationFpOut& out) const {
        stats_.liquidation_fp.debut();
        auto r = backend_->liquidation_fp(in, out);
        stats_.liquidation_fp.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult acquisition_rafp(Year annee, const legislation::AcquisitionRafpIn& in,
                                                          const legislation::AcquisitionRafpOut& out) const {
        stats_.rafp.debut();
        auto r = backend_->acquisition_rafp(annee, in, out);
        stats_.rafp.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult liquidation_rafp(const legislation::LiquidationRafpIn& in,
                                                          const legislation::LiquidationRafpOut& out) const {
        stats_.rafp.debut();
        auto r = backend_->liquidation_rafp(in, out);
        stats_.rafp.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult service_rafp(Year annee, const legislation::ServiceRafpIn& in,
                                                          const legislation::ServiceRafpOut& out) const {
        stats_.rafp.debut();
        auto r = backend_->service_rafp(annee, in, out);
        stats_.rafp.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult condition_mariage_fp(const legislation::ConditionMariageFpIn& in,
                                                                const legislation::ConditionMariageFpOut& out) const {
        stats_.reversion_fp.debut();
        auto r = backend_->condition_mariage_fp(in, out);
        stats_.reversion_fp.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult reversion_fp(const legislation::ReversionFpIn& in,
                                                        const legislation::ReversionFpOut& out) const {
        stats_.reversion_fp.debut();
        auto r = backend_->reversion_fp(in, out);
        stats_.reversion_fp.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult reversion_rafp(const legislation::ReversionRafpIn& in,
                                                          const legislation::ReversionRafpOut& out) const {
        stats_.reversion_fp.debut();
        auto r = backend_->reversion_rafp(in, out);
        stats_.reversion_fp.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult liquidation_agirc_arrco(
        const legislation::LiquidationAgircArrcoIn& in, const legislation::LiquidationAgircArrcoOut& out) const {
        stats_.liquidation_aa.debut();
        auto r = backend_->liquidation_agirc_arrco(in, out);
        stats_.liquidation_aa.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult minimum_rg(const legislation::MinimumRgIn& in,
                                                      const legislation::MinimumRgOut& out) const {
        stats_.minimum.debut();
        auto r = backend_->minimum_rg(in, out);
        stats_.minimum.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult majoration_exceptionnelle_rg(
        const legislation::MajorationExceptionnelleIn& in, std::span<Cents> majoration) const {
        return backend_->majoration_exceptionnelle_rg(in, majoration);
    }
    [[nodiscard]] legislation::BatchResult reversion_agirc_arrco(
        const legislation::ReversionAgircArrcoIn& in, const legislation::ReversionAgircArrcoOut& out) const {
        stats_.reversion_aa.debut();
        auto r = backend_->reversion_agirc_arrco(in, out);
        stats_.reversion_aa.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult aspa(const legislation::AspaIn& in, const legislation::AspaOut& out) const {
        stats_.aspa.debut();
        auto r = backend_->aspa(in, out);
        stats_.aspa.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult cumul(Year annee, const legislation::CumulIn& in,
                                                 const legislation::CumulOut& out) const {
        stats_.cumul.debut();
        auto r = backend_->cumul(annee, in, out);
        stats_.cumul.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult nouvelle_pension_rg(const legislation::NouvellePensionRgIn& in,
                                                               const legislation::NouvellePensionRgOut& out) const {
        stats_.nouvelle_pension.debut();
        auto r = backend_->nouvelle_pension_rg(in, out);
        stats_.nouvelle_pension.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult fraction_progressive(const legislation::FractionProgressiveIn& in,
                                                                const legislation::FractionProgressiveOut& out) const {
        stats_.fraction_progressive.debut();
        auto r = backend_->fraction_progressive(in, out);
        stats_.fraction_progressive.fin(in.person.size());
        return r;
    }
    /// Déléguée sans mesure ni enregistrement : quelques lignes par an.
    [[nodiscard]] legislation::BatchResult coefficient_temporaire(
        const legislation::CoefficientTemporaireIn& in, const legislation::CoefficientTemporaireOut& out) const {
        return backend_->coefficient_temporaire(in, out);
    }
    [[nodiscard]] legislation::BatchResult service_agirc_arrco(Year annee, const legislation::ServiceAgircArrcoIn& in,
                                                               const legislation::ServiceAgircArrcoOut& out) const {
        stats_.service_aa.debut();
        auto r = backend_->service_agirc_arrco(annee, in, out);
        stats_.service_aa.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult enfants_rg(const legislation::EnfantsRgIn& in,
                                                      const legislation::EnfantsRgOut& out) const {
        stats_.enfants.debut();
        auto r = backend_->enfants_rg(in, out);
        stats_.enfants.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult debut_activite(const legislation::DebutActiviteIn& in,
                                                          const legislation::DebutActiviteOut& out) const {
        stats_.debut_activite.debut();
        auto r = backend_->debut_activite(in, out);
        stats_.debut_activite.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult liquidation_rg(const legislation::LiquidationRgIn& in,
                                                          const legislation::LiquidationRgOut& out) const {
        stats_.liquidation.debut();
        auto r = backend_->liquidation_rg(in, out);
        stats_.liquidation.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult reversion_rg(const legislation::ReversionRgIn& in,
                                                        const legislation::ReversionRgOut& out) const {
        stats_.reversion.debut();
        auto r = backend_->reversion_rg(in, out);
        stats_.reversion.fin(in.person.size());
        return r;
    }
    [[nodiscard]] legislation::BatchResult service_rg(Year annee, const legislation::ServiceRgIn& in,
                                                      const legislation::ServiceRgOut& out) const {
        stats_.service.debut();
        auto r = backend_->service_rg(annee, in, out);
        stats_.service.fin(in.person.size());
        return r;
    }

    [[nodiscard]] const BackendStats& stats() const noexcept { return stats_; }

private:
    const B* backend_;
    mutable BackendStats stats_;
};

// --- Enregistrement des entrées réelles ------------------------------------------------

/// Lignes d'acquisition enregistrées (une par personne-année).
struct AcquisitionRows {
    std::vector<Year> annee;
    std::vector<PersonId> person;
    std::vector<Cents> salaire;
    std::vector<Jours> chomage;
    std::vector<Trimestres> avant_arret;
};

/// Lignes de liquidation enregistrées, carrières au format CSR.
struct LiquidationRows {
    std::vector<PersonId> person;
    std::vector<Date> naissance;
    std::vector<Date> effet;
    std::vector<Trimestres> trimestres_enfants;
    std::vector<NombreEnfants> nombre_enfants;
    std::vector<NombreEnfants> enfants_eus;
    std::vector<Trimestres> enfants_autres_regimes;
    std::vector<std::optional<Date>> deces;
    std::vector<std::optional<DebutAvant>> debut_activite;
    std::vector<std::optional<legislation::TrimestresAnnee>> annee_2023;
    std::vector<std::uint32_t> offsets{0};
    std::vector<Year> annee;
    std::vector<Cents> spc;
    std::vector<Trimestres> cotises;
    std::vector<Trimestres> assimiles;
    std::vector<Trimestres> autres_regimes;

    [[nodiscard]] std::size_t size() const noexcept { return person.size(); }
    [[nodiscard]] std::size_t longueur(std::size_t i) const noexcept { return offsets[i + 1] - offsets[i]; }
    /// Ajoute la ligne i de `from`.
    void push(const LiquidationRows& from, std::size_t i);
    /// Entrée du backend sur toutes les lignes.
    [[nodiscard]] legislation::LiquidationRgIn view() const noexcept;
};

struct ServiceRows {
    std::vector<Year> annee;
    std::vector<PersonId> person;
    std::vector<Cents> pension;
    std::vector<Date> effet;
};

/// Décorateur qui enregistre les entrées (au plus `limit` lignes par famille)
/// avant de déléguer. Appels en série seulement : les lots envoient leurs
/// tranches depuis les threads OpenMP, il faut l'utiliser avec un seul thread
/// (les tranches arrivent alors dans l'ordre du lot).
class RecordingBackend {
public:
    RecordingBackend(const legislation::CatalaBackend& backend, std::size_t limit) noexcept
        : backend_{&backend}, limit_{limit} {}

    [[nodiscard]] legislation::BatchResult acquisition_rg(Year annee, const legislation::AcquisitionRgIn& in,
                                                          const legislation::AcquisitionRgOut& out) const;
    /// Déléguée sans enregistrement : aucun banc ne rejoue cette famille.
    [[nodiscard]] legislation::BatchResult acquisition_agirc_arrco(
        Year annee, const legislation::AcquisitionAgircArrcoIn& in,
        const legislation::AcquisitionAgircArrcoOut& out) const {
        return backend_->acquisition_agirc_arrco(annee, in, out);
    }
    /// Idem.
    [[nodiscard]] legislation::BatchResult acquisition_fp(Year annee, const legislation::AcquisitionFpIn& in,
                                                          const legislation::AcquisitionFpOut& out) const {
        return backend_->acquisition_fp(annee, in, out);
    }
    /// Idem.
    [[nodiscard]] legislation::BatchResult droit_pension_fp(const legislation::DroitPensionFpIn& in,
                                                      const legislation::DroitPensionFpOut& out) const {
        return backend_->droit_pension_fp(in, out);
    }
    /// Idem.
    [[nodiscard]] legislation::BatchResult retablissement_rg(const legislation::RetablissementRgIn& in,
                                                      const legislation::RetablissementRgOut& out) const {
        return backend_->retablissement_rg(in, out);
    }
    /// Idem.
    [[nodiscard]] legislation::BatchResult enfants_fp(const legislation::EnfantsFpIn& in,
                                                      const legislation::EnfantsFpOut& out) const {
        return backend_->enfants_fp(in, out);
    }
    /// Idem.
    [[nodiscard]] legislation::BatchResult liquidation_fp(const legislation::LiquidationFpIn& in,
                                                          const legislation::LiquidationFpOut& out) const {
        return backend_->liquidation_fp(in, out);
    }
    /// Idem.
    [[nodiscard]] legislation::BatchResult acquisition_rafp(Year annee, const legislation::AcquisitionRafpIn& in,
                                                          const legislation::AcquisitionRafpOut& out) const {
        return backend_->acquisition_rafp(annee, in, out);
    }
    /// Idem.
    [[nodiscard]] legislation::BatchResult liquidation_rafp(const legislation::LiquidationRafpIn& in,
                                                          const legislation::LiquidationRafpOut& out) const {
        return backend_->liquidation_rafp(in, out);
    }
    /// Idem.
    [[nodiscard]] legislation::BatchResult service_rafp(Year annee, const legislation::ServiceRafpIn& in,
                                                          const legislation::ServiceRafpOut& out) const {
        return backend_->service_rafp(annee, in, out);
    }
    /// Idem.
    [[nodiscard]] legislation::BatchResult condition_mariage_fp(const legislation::ConditionMariageFpIn& in,
                                                                const legislation::ConditionMariageFpOut& out) const {
        return backend_->condition_mariage_fp(in, out);
    }
    /// Idem.
    [[nodiscard]] legislation::BatchResult reversion_fp(const legislation::ReversionFpIn& in,
                                                        const legislation::ReversionFpOut& out) const {
        return backend_->reversion_fp(in, out);
    }
    /// Idem.
    [[nodiscard]] legislation::BatchResult reversion_rafp(const legislation::ReversionRafpIn& in,
                                                          const legislation::ReversionRafpOut& out) const {
        return backend_->reversion_rafp(in, out);
    }
    /// Idem.
    [[nodiscard]] legislation::BatchResult liquidation_agirc_arrco(
        const legislation::LiquidationAgircArrcoIn& in, const legislation::LiquidationAgircArrcoOut& out) const {
        return backend_->liquidation_agirc_arrco(in, out);
    }
    /// Idem.
    [[nodiscard]] legislation::BatchResult minimum_rg(const legislation::MinimumRgIn& in,
                                                      const legislation::MinimumRgOut& out) const {
        return backend_->minimum_rg(in, out);
    }
    [[nodiscard]] legislation::BatchResult majoration_exceptionnelle_rg(
        const legislation::MajorationExceptionnelleIn& in, std::span<Cents> majoration) const {
        return backend_->majoration_exceptionnelle_rg(in, majoration);
    }
    /// Idem.
    [[nodiscard]] legislation::BatchResult reversion_agirc_arrco(
        const legislation::ReversionAgircArrcoIn& in, const legislation::ReversionAgircArrcoOut& out) const {
        return backend_->reversion_agirc_arrco(in, out);
    }
    /// Idem.
    [[nodiscard]] legislation::BatchResult aspa(const legislation::AspaIn& in, const legislation::AspaOut& out) const {
        return backend_->aspa(in, out);
    }
    /// Idem.
    [[nodiscard]] legislation::BatchResult cumul(Year annee, const legislation::CumulIn& in,
                                                 const legislation::CumulOut& out) const {
        return backend_->cumul(annee, in, out);
    }
    /// Idem.
    [[nodiscard]] legislation::BatchResult nouvelle_pension_rg(const legislation::NouvellePensionRgIn& in,
                                                               const legislation::NouvellePensionRgOut& out) const {
        return backend_->nouvelle_pension_rg(in, out);
    }
    /// Idem.
    [[nodiscard]] legislation::BatchResult fraction_progressive(const legislation::FractionProgressiveIn& in,
                                                                const legislation::FractionProgressiveOut& out) const {
        return backend_->fraction_progressive(in, out);
    }
    /// Déléguée sans mesure ni enregistrement : quelques lignes par an.
    [[nodiscard]] legislation::BatchResult coefficient_temporaire(
        const legislation::CoefficientTemporaireIn& in, const legislation::CoefficientTemporaireOut& out) const {
        return backend_->coefficient_temporaire(in, out);
    }
    [[nodiscard]] legislation::BatchResult service_agirc_arrco(Year annee, const legislation::ServiceAgircArrcoIn& in,
                                                               const legislation::ServiceAgircArrcoOut& out) const {
        return backend_->service_agirc_arrco(annee, in, out);
    }
    /// Déléguée sans enregistrement : aucun banc ne rejoue cette famille.
    [[nodiscard]] legislation::BatchResult enfants_rg(const legislation::EnfantsRgIn& in,
                                                      const legislation::EnfantsRgOut& out) const {
        return backend_->enfants_rg(in, out);
    }
    [[nodiscard]] legislation::BatchResult debut_activite(const legislation::DebutActiviteIn& in,
                                                          const legislation::DebutActiviteOut& out) const {
        return backend_->debut_activite(in, out);
    }
    [[nodiscard]] legislation::BatchResult liquidation_rg(const legislation::LiquidationRgIn& in,
                                                          const legislation::LiquidationRgOut& out) const;
    /// Déléguée sans enregistrement : aucun banc ne rejoue cette famille.
    [[nodiscard]] legislation::BatchResult reversion_rg(const legislation::ReversionRgIn& in,
                                                        const legislation::ReversionRgOut& out) const {
        return backend_->reversion_rg(in, out);
    }
    [[nodiscard]] legislation::BatchResult service_rg(Year annee, const legislation::ServiceRgIn& in,
                                                      const legislation::ServiceRgOut& out) const;

    [[nodiscard]] const AcquisitionRows& acquisitions() const noexcept { return acq_; }
    [[nodiscard]] const LiquidationRows& liquidations() const noexcept { return liq_; }
    [[nodiscard]] const ServiceRows& services() const noexcept { return srv_; }

private:
    const legislation::CatalaBackend* backend_;
    std::size_t limit_;
    mutable AcquisitionRows acq_;
    mutable LiquidationRows liq_;
    mutable ServiceRows srv_;
};

/// Sorties d'une liquidation, une colonne par résultat.
struct LiquidationOutputs {
    explicit LiquidationOutputs(std::size_t n)
        : statut(n), ouverture(n), duree_requise(n), duree_assurance(n), duree_tous_regimes(n),
          cotises_tous_regimes(n), sam(n), decote(n), surcote(n), taux(n), pension(n), base(n), montant_surcote(n), base_taux_plein(n) {}

    std::vector<legislation::StatutLiquidation> statut;
    std::vector<Date> ouverture;
    std::vector<Trimestres> duree_requise;
    std::vector<Trimestres> duree_assurance;
    std::vector<Trimestres> duree_tous_regimes;
    std::vector<Trimestres> cotises_tous_regimes;
    std::vector<Cents> sam;
    std::vector<Trimestres> decote;
    std::vector<Trimestres> surcote;
    std::vector<Taux> taux;
    std::vector<Cents> pension;
    std::vector<Cents> base;
    std::vector<Cents> montant_surcote;
    std::vector<Cents> base_taux_plein;

    [[nodiscard]] legislation::LiquidationRgOut view() noexcept {
        return {statut, ouverture, duree_requise, duree_assurance, duree_tous_regimes, cotises_tous_regimes, sam,
                decote, surcote, taux, pension, base, montant_surcote, base_taux_plein};
    }
};

static_assert(legislation::LegislationBackend<TimedBackend<legislation::CatalaBackend>>);
static_assert(legislation::LegislationBackend<RecordingBackend>);

/// Environnement : entier lu dans la variable `name`, ou `fallback`.
[[nodiscard]] std::uint32_t env_uint(const char* name, std::uint32_t fallback);

}  // namespace microsim::bench
