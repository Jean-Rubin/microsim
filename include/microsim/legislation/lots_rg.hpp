#pragma once

// Lots d'appels au régime général, partagés par le module LegislationRg (étape e),
// la planification des départs (étape f), le rejeu des droits à T0 et l'audit.
//
// Un lot possède ses colonnes (entrées et sorties) et les réutilise d'un appel à
// l'autre : on le vide (clear) puis on le remplit, sans réallocation une fois la
// capacité atteinte. Le remplissage se fait en série. L'exécution découpe le lot
// en tranches de lignes consécutives, envoyées au backend depuis les threads
// OpenMP (un appel par tranche, jamais par individu) ; les échecs sont rendus
// dans l'ordre du lot, et les sorties ne dépendent pas du nombre de threads.
// Le backend doit donc accepter des appels simultanés (LegislationBackend).
//
// La conversion du bilan (euros de l'année de base) en euros courants de l'année
// se fait ici, à l'ajout dans le lot d'acquisition (EAD-015) : c'est la couche
// d'adaptation (adaptation_rg.hpp) qui la définit.

#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/adaptation_rg.hpp"
#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/baremes_fp.hpp"
#include "microsim/macro/hypotheses.hpp"
#include "microsim/population/schema.hpp"
#include "microsim/table/table.hpp"
#include "microsim/types.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace microsim::legislation {

/// Ce qu'il faut pour calculer des droits, tous régimes : le backend, et les
/// indices macro qui convertissent les salaires du bilan en euros courants. Les
/// deux doivent survivre au contexte et être cohérents (barèmes construits avec
/// ces indices : baremes_depuis_hypotheses). Et les parts qui imputent un versant et des
/// primes aux emplois publics (fonction_publique.hpp).
struct AvpfParams;
struct NonRecoursAspaParams;

struct ContexteRg {
    LegislationBackendRef backend;
    const macro::IndicesMacro* indices;
    PartsFp parts_fp;
    /// Profil des salaires par âge (engine/bilan.hpp) ; nul : salaires constants.
    const SalaireParams* salaires = nullptr;
    /// Imputation de l'assurance vieillesse des parents au foyer (avpf.hpp) ; nulle : personne.
    const AvpfParams* avpf = nullptr;
    /// Droit connu avant l'annonce des réformes de celui-ci, et jour de l'annonce. Nul : tout est connu depuis
    /// toujours. Seule une décision de départ (ValeurOption) s'en sert : ce contexte reste le droit appliqué.
    const ContexteRg* avant_annonce = nullptr;
    Date annonce{};
    /// Non-recours à l'ASPA (non_recours_aspa.hpp) ; nul : chacun demande ce à quoi il a droit.
    const NonRecoursAspaParams* non_recours_aspa = nullptr;

    /// Droit connu le jour `d`.
    [[nodiscard]] const ContexteRg& connu_le(Date d) const noexcept {
        return avant_annonce != nullptr && d < annonce ? *avant_annonce : *this;
    }
};

/// Colonnes de DroitsRg lues pour reconstituer une carrière.
struct DroitsRgColumns {
    ColumnView<const Year, DroitsRgId> annee;
    ColumnView<const Cents, DroitsRgId> salaire_porte_au_compte;
    ColumnView<const Trimestres, DroitsRgId> trimestres_cotises;
    ColumnView<const Trimestres, DroitsRgId> trimestres_assimiles;
    ColumnView<const Trimestres, DroitsRgId> trimestres_avpf;

    /// Trimestres validés de la ligne, tous motifs.
    [[nodiscard]] Trimestres valides(DroitsRgId r) const noexcept {
        return trimestres_cotises[r] + trimestres_avpf[r] + trimestres_assimiles[r];
    }
};

// --- Acquisition ---------------------------------------------------------------

class LotAcquisitionRg {
public:
    /// Vide le lot et fixe son année. Une année hors des indices fait échouer
    /// tout le lot (MissingBareme) : aucune extrapolation.
    void commencer(const ContexteRg& ctx, Year annee);
    /// Ajoute une personne, avec le bilan de sa fenêtre (en euros de l'année de base) et le fait
    /// qui clôt son compte (cloture_du_compte), s'il est connu. `avpf` : ses mois de parent au foyer
    /// dans la même fenêtre (mois_avpf) ; `invalidite` : ses trimestres de pension d'invalidité
    /// (trimestres_invalidite).
    void ajouter(PersonId p, const BilanAnnuel& b, const std::optional<Date>& cloture,
                 std::chrono::months avpf = std::chrono::months{0}, Trimestres invalidite = Trimestres{0});

    /// Appelle le backend sur tout le lot, par tranches (voir en tête).
    [[nodiscard]] BatchResult executer(const ContexteRg& ctx);

    [[nodiscard]] std::size_t size() const noexcept { return person_.size(); }
    [[nodiscard]] Year annee() const noexcept { return annee_; }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return person_[i]; }
    [[nodiscard]] Cents salaire_porte_au_compte(std::size_t i) const noexcept { return spc_[i]; }
    [[nodiscard]] Trimestres trimestres_cotises(std::size_t i) const noexcept { return cotises_[i]; }
    [[nodiscard]] Trimestres trimestres_assimiles(std::size_t i) const noexcept { return assimiles_[i]; }
    [[nodiscard]] Trimestres trimestres_avpf(std::size_t i) const noexcept { return avpf_[i]; }

private:
    Year annee_{};
    double indice_salaire_ = 1.0;
    bool couvert_ = true;
    std::vector<PersonId> person_;
    std::vector<Cents> salaire_;
    std::vector<Jours> chomage_;
    std::vector<Trimestres> avant_arret_;
    std::vector<std::chrono::months> mois_avpf_;
    std::vector<Trimestres> invalidite_;
    std::vector<Cents> spc_;
    std::vector<Trimestres> cotises_;
    std::vector<Trimestres> assimiles_;
    std::vector<Trimestres> avpf_;
};

// --- Trimestres pour enfants (J2, tâche 6) ----------------------------------------

/// Total des enfants d'une personne : trimestres de majoration, nombre d'enfants au
/// titre desquels elle en a au moins un (R. 173-3-2 et L. 351-1-2-1 CSS), et nombre
/// d'enfants eus, élevés ou non (L. 351-12 CSS).
struct MajorationsEnfantsRg {
    Trimestres trimestres;
    NombreEnfants nombre;
    NombreEnfants eus;
    /// Bonifications et majorations de la fonction publique, à la place du régime général
    /// (R. 173-15 CSS, carriere_effective.hpp). LotEnfantsRg n'en donne pas.
    Trimestres autres_regimes{0};

    friend bool operator==(const MajorationsEnfantsRg&, const MajorationsEnfantsRg&) = default;
};

/// Un appel au backend par (parent, enfant), puis un total par personne. L'indice i
/// est celui de la personne, dans l'ordre des ajouts.
class LotEnfantsRg {
public:
    void clear() noexcept;
    /// Ajoute une personne et tous ses enfants, pour une pension à la date `effet`.
    void ajouter(const FamillesRg& familles, PersonId p, Date effet);

    /// Au plus un échec par personne.
    [[nodiscard]] BatchResult executer(const ContexteRg& ctx);

    [[nodiscard]] std::size_t size() const noexcept { return person_.size(); }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return person_[i]; }
    [[nodiscard]] const MajorationsEnfantsRg& total(std::size_t i) const noexcept { return total_[i]; }

    /// Enfants de la personne i, dans l'ordre des filiations.
    struct Enfant {
        Date naissance;
        QualiteParent qualite;
        Trimestres trimestres;
        NombreEnfants eus;
        Upbringing upbringing;
    };
    [[nodiscard]] std::size_t nombre_enfants(std::size_t i) const noexcept { return offsets_[i + 1] - offsets_[i]; }
    [[nodiscard]] Enfant enfant(std::size_t i, std::size_t j) const noexcept {
        const std::size_t k = offsets_[i] + j;
        return {naissance_[k], qualite_[k], trimestres_[k], eus_[k], upbringing_[k]};
    }

private:
    std::vector<PersonId> person_;
    std::vector<std::uint32_t> offsets_{0};  ///< lignes (parent, enfant) de chaque personne
    std::vector<PersonId> parent_;
    std::vector<Date> effet_;
    std::vector<Date> naissance_;
    std::vector<QualiteParent> qualite_;
    std::vector<Upbringing> upbringing_;
    std::vector<std::optional<Date>> deces_;
    std::vector<Trimestres> trimestres_;
    std::vector<NombreEnfants> eus_;
    std::vector<MajorationsEnfantsRg> total_;
};

// --- Liquidation ---------------------------------------------------------------

/// Montants mensuels d'une pension : ce qui est servi, les trois montants conservés
/// pour la réversion (LiquidationRgOut) et le complément du minimum contributif. Tous
/// suivent la même revalorisation (colonnes MonthlyAmount, BaseAmount, SurcoteAmount,
/// BaseAmountTauxPlein et MinimumAmount de Pensions).
struct MontantsPensionRg {
    Cents total;
    Cents base;
    Cents surcote;
    Cents base_taux_plein;
    /// Complément du minimum contributif, ou du minimum garanti pour une pension publique,
    /// sans majoration pour enfants ; compris dans `total` (avec elle), absent de `base`.
    /// LiquidationRg n'en donne pas.
    Cents minimum{0};

    friend bool operator==(const MontantsPensionRg&, const MontantsPensionRg&) = default;
};

/// Ce qui peut ouvrir un départ avant l'âge légal, ou au taux plein d'office : une carrière longue
/// (CarriereLongueIn, carriere_longue.hpp), l'inaptitude ou l'invalidité. Vide : ni l'un ni l'autre.
struct FaitsDepart {
    std::optional<DebutAvant> debut;
    std::optional<TrimestresAnnee> annee_2023;  ///< avant la réforme de 2023
    /// persons::DebutInaptitude. Le régime général seul le lit (LiquidationRgIn::inapte_ou_invalide) ; la
    /// pension publique garde ses règles ordinaires (EAD-006).
    std::optional<Date> debut_inaptitude{};

    friend bool operator==(const FaitsDepart&, const FaitsDepart&) = default;
};

/// Ce qu'une retraite progressive change à une liquidation (LiquidationRgIn). Vide : liquidation
/// ordinaire. Au plus un des deux.
struct FaitsRetraiteProgressive {
    std::optional<Quotite> quotite;  ///< travaillée ; présente : liquidation provisoire
    /// Pension complète, régime général seulement : montant de la liquidation provisoire,
    /// revalorisé jusqu'à la date d'effet.
    std::optional<Cents> plancher;
};

/// Colonne d'un lot que peu de lignes remplissent : elle reste vide si aucune ne le fait
/// (LiquidationRgIn::provisoire), et ne coûte alors rien.
template <class T>
class ColonneRare {
public:
    void clear() noexcept { v_.clear(); }
    /// Valeur de la ligne i, la dernière du lot.
    void noter(std::size_t i, const std::optional<T>& valeur) {
        if (valeur) {
            v_.resize(i + 1);
            v_[i] = valeur;
        }
    }
    [[nodiscard]] bool vide() const noexcept { return v_.empty(); }
    /// Vue des n lignes du lot ; vide si aucune n'a de valeur.
    [[nodiscard]] std::span<const std::optional<T>> vue(std::size_t n) {
        if (!v_.empty()) {
            v_.resize(n);
        }
        return v_;
    }

private:
    std::vector<std::optional<T>> v_;
};

/// Lignes de carrière d'un lot, mises bout à bout. Une seule vérification de place par ligne :
/// les colonnes gardent leur taille d'un remplissage à l'autre, et `n_` dit ce qui est rempli.
class LignesCarriere {
public:
    void clear() noexcept { n_ = 0; }
    void ajouter(Year annee, Cents spc, Trimestres cotises, Trimestres assimiles, Trimestres autres_regimes,
                 Trimestres avpf) {
        if (n_ == annee_.size()) [[unlikely]] {
            agrandir();
        }
        annee_[n_] = annee;
        spc_[n_] = spc;
        cotises_[n_] = cotises;
        assimiles_[n_] = assimiles;
        autres_regimes_[n_] = autres_regimes;
        avpf_[n_] = avpf;
        ++n_;
    }
    [[nodiscard]] std::size_t size() const noexcept { return n_; }
    /// Lignes `premiere` à `premiere + lignes - 1`, avec les offsets donnés.
    [[nodiscard]] CarriereRg vue(std::span<const std::uint32_t> offsets, std::size_t premiere,
                                 std::size_t lignes) const {
        const auto t = [&](const auto& c) { return std::span{c}.subspan(premiere, lignes); };
        return {offsets, t(annee_), t(spc_), t(cotises_), t(assimiles_), t(autres_regimes_), t(avpf_)};
    }

private:
    void agrandir();

    std::size_t n_ = 0;
    std::vector<Year> annee_;
    std::vector<Cents> spc_;
    std::vector<Trimestres> cotises_;
    std::vector<Trimestres> assimiles_;
    std::vector<Trimestres> autres_regimes_;
    std::vector<Trimestres> avpf_;
};

class LotLiquidationRg {
public:
    void clear() noexcept;
    /// Ouvre la personne suivante du lot ; ses lignes de carrière suivent, par
    /// année croissante (ligne, carriere), puis fermer(). `deces` : assuré mort sans
    /// pension, liquidé pour la réversion (LiquidationRgIn::date_deces).
    void ouvrir(PersonId p, Date naissance, Date effet, const MajorationsEnfantsRg& enfants,
                const FaitsDepart& carriere_longue = {}, const std::optional<Date>& deces = std::nullopt,
                const FaitsRetraiteProgressive& progressive = {});
    /// `autres_regimes` : trimestres cotisés l'année `annee` dans la fonction publique. `avpf` : ceux
    /// que l'assurance vieillesse des parents au foyer ajoute aux cotisés.
    void ligne(Year annee, Cents spc, Trimestres cotises, Trimestres assimiles,
               Trimestres autres_regimes = Trimestres{0}, Trimestres avpf = Trimestres{0}) {
        lignes_.ajouter(annee, spc, cotises, assimiles, autres_regimes, avpf);
    }
    /// Ajoute les lignes DroitsRg `rows` (celles d'une personne, dans l'ordre des années).
    void carriere(const DroitsRgColumns& cols, std::span<const DroitsRgId> rows);
    void fermer();

    [[nodiscard]] BatchResult executer(const ContexteRg& ctx);

    [[nodiscard]] std::size_t size() const noexcept { return person_.size(); }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return person_[i]; }
    [[nodiscard]] Date effet(std::size_t i) const noexcept { return effet_[i]; }
    [[nodiscard]] StatutLiquidation statut(std::size_t i) const noexcept { return statut_[i]; }
    [[nodiscard]] Trimestres trimestres_decote(std::size_t i) const noexcept { return decote_[i]; }
    /// Durée au régime général : proratisation, minimum contributif, réversion.
    [[nodiscard]] Trimestres duree_assurance(std::size_t i) const noexcept { return duree_assurance_[i]; }
    /// Durée dans tous les régimes de base : décote, surcote et minimum contributif.
    [[nodiscard]] Trimestres duree_tous_regimes(std::size_t i) const noexcept { return duree_tous_regimes_[i]; }
    /// Trimestres cotisés dans tous les régimes de base : seuil du minimum contributif majoré.
    [[nodiscard]] Trimestres trimestres_cotises_tous_regimes(std::size_t i) const noexcept {
        return cotises_tous_regimes_[i];
    }
    [[nodiscard]] Trimestres duree_requise(std::size_t i) const noexcept { return duree_requise_[i]; }
    [[nodiscard]] Trimestres duree_proratisation(std::size_t i) const noexcept { return duree_proratisation_[i]; }
    [[nodiscard]] Trimestres trimestres_surcote(std::size_t i) const noexcept { return surcote_[i]; }
    [[nodiscard]] Cents pension_mensuelle(std::size_t i) const noexcept { return pension_[i]; }
    [[nodiscard]] MontantsPensionRg montants(std::size_t i) const noexcept {
        return {pension_[i], base_[i], montant_surcote_[i], base_taux_plein_[i], Cents{0}};
    }
    /// LiquidationRgOut::pension_sans_majoration, dans un lot qui a une liquidation provisoire :
    /// ce qu'il faut garder pour le plancher de la pension complète.
    [[nodiscard]] Cents pension_sans_majoration(std::size_t i) const noexcept { return sans_majoration_[i]; }

private:
    std::vector<PersonId> person_;
    std::vector<Date> naissance_;
    std::vector<Date> effet_;
    std::vector<Trimestres> trimestres_enfants_;
    std::vector<NombreEnfants> nombre_enfants_;
    std::vector<NombreEnfants> enfants_eus_;
    std::vector<Trimestres> enfants_autres_regimes_;
    std::vector<std::optional<Date>> deces_;
    std::vector<std::optional<DebutAvant>> debut_activite_;
    std::vector<std::optional<TrimestresAnnee>> annee_2023_;
    ColonneRare<bool> inapte_ou_invalide_;
    ColonneRare<Quotite> provisoire_;
    ColonneRare<Cents> plancher_;
    std::vector<std::uint32_t> offsets_{0};
    std::vector<std::uint32_t> offsets_tranches_;  ///< offsets de chaque tranche, ramenés à 0
    LignesCarriere lignes_;

    std::vector<StatutLiquidation> statut_;
    std::vector<Date> ouverture_;
    std::vector<Trimestres> duree_requise_;
    std::vector<Trimestres> duree_proratisation_;
    std::vector<Trimestres> duree_assurance_;
    std::vector<Trimestres> duree_tous_regimes_;
    std::vector<Trimestres> cotises_tous_regimes_;
    std::vector<Cents> sam_;
    std::vector<Trimestres> decote_;
    std::vector<Trimestres> surcote_;
    std::vector<Taux> taux_;
    std::vector<Cents> pension_;
    std::vector<Cents> base_;
    std::vector<Cents> montant_surcote_;
    std::vector<Cents> base_taux_plein_;
    std::vector<Cents> sans_majoration_;  ///< vide sans liquidation provisoire
};

/// Part versée des pensions provisoires (FractionProgressiveIn), une ligne par pension.
class LotFractionProgressive {
public:
    void clear() noexcept;
    void ajouter(PersonId p, Cents montant_entier, Quotite quotite);
    [[nodiscard]] BatchResult executer(const ContexteRg& ctx);

    [[nodiscard]] std::size_t size() const noexcept { return person_.size(); }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return person_[i]; }
    [[nodiscard]] Cents servi(std::size_t i) const noexcept { return servi_[i]; }

private:
    std::vector<PersonId> person_;
    std::vector<Cents> entier_;
    std::vector<Quotite> quotite_;
    std::vector<Cents> servi_;
};

// --- Minimum contributif (J3, tâche 7 ; J4, tâche 8) --------------------------------

/// Faits lus par le minimum contributif, après la liquidation du régime général. Les autres
/// pensions sont celles du mois de `effet`.
struct FaitsMinimumRg {
    Date effet;
    Cents pension_base;            ///< régime général, sans surcote ni majoration
    Cents surcote{0};              ///< régime général
    Cents pension_complementaire;  ///< Agirc-Arrco, majorations comprises
    MontantsPensionRg publique{};  ///< nulle sans pension publique
    Cents rente_rafp{0};
    Trimestres decote;
    Trimestres duree_assurance;  ///< au régime général
    Trimestres duree_tous_regimes;
    Trimestres duree_proratisation;
    Trimestres cotises;  ///< au régime général
    Trimestres cotises_tous_regimes;
    NombreEnfants enfants_eus;
};

/// Complément du minimum contributif, une ligne par départ.
class LotMinimumRg {
public:
    void clear() noexcept;
    void ajouter(PersonId p, const FaitsMinimumRg& f);
    [[nodiscard]] BatchResult executer(const ContexteRg& ctx);
    /// Majoration exceptionnelle de septembre 2023, à la place du complément : les montants sont ceux de
    /// ce mois. `servies` et `complements` : pension du régime général tout compris, et son minimum.
    [[nodiscard]] BatchResult majorer(const ContexteRg& ctx, std::span<const Cents> servies,
                                      std::span<const Cents> complements, std::span<Cents> majorations) const;

    [[nodiscard]] std::size_t size() const noexcept { return person_.size(); }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return person_[i]; }
    [[nodiscard]] Cents complement(std::size_t i) const noexcept { return complement_[i]; }
    /// Avec la majoration pour enfants : ce qui s'ajoute à la pension servie.
    [[nodiscard]] Cents complement_servi(std::size_t i) const noexcept { return servi_[i]; }

private:
    [[nodiscard]] MinimumRgIn vue() const noexcept;

    std::vector<PersonId> person_;
    std::vector<Date> effet_;
    std::vector<Cents> base_;
    std::vector<Cents> complementaire_;
    std::vector<Cents> publique_;
    std::vector<Cents> publique_base_;
    std::vector<Cents> publique_surcote_;
    std::vector<Cents> publique_minimum_;
    std::vector<Cents> rente_rafp_;
    std::vector<Trimestres> decote_;
    std::vector<Trimestres> duree_assurance_;
    std::vector<Trimestres> duree_tous_regimes_;
    std::vector<Trimestres> duree_proratisation_;
    std::vector<Cents> surcote_;
    std::vector<Trimestres> cotises_;
    std::vector<Trimestres> cotises_tous_regimes_;
    std::vector<NombreEnfants> enfants_eus_;
    std::vector<Cents> complement_;
    std::vector<Cents> servi_;
};

// --- Service -------------------------------------------------------------------

/// Une ligne du backend par montant distinct d'une pension : deux montants égaux, de
/// même date d'effet, se revalorisent à l'identique, et 0 reste 0. Une pension sans
/// décote, ni surcote, ni majoration pour enfants n'a qu'une ligne.
class LotServiceRg {
public:
    void clear() noexcept;
    /// `pension_totale` : celle de décembre 2019, tous régimes, pour la revalorisation de 2020.
    void ajouter(PersonId p, const MontantsPensionRg& m, Date effet, Cents pension_totale = Cents{0},
                 SerieRevalorisation serie = SerieRevalorisation::RegimeGeneral);
    /// Revalorisation au 1er janvier de `annee`. Au plus un échec par pension.
    [[nodiscard]] BatchResult executer(const ContexteRg& ctx, Year annee);

    [[nodiscard]] std::size_t size() const noexcept { return person_.size(); }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return person_[i]; }
    [[nodiscard]] MontantsPensionRg montants(std::size_t i) const noexcept {
        const Lignes& l = lignes_[i];
        return {apres_[l.total], apres_[l.base], l.surcote == kNulle ? Cents{0} : apres_[l.surcote],
                apres_[l.base_taux_plein], l.minimum == kNulle ? Cents{0} : apres_[l.minimum]};
    }

private:
    /// Ligne du backend où lire chaque montant.
    struct Lignes {
        std::uint32_t total;
        std::uint32_t base;
        std::uint32_t surcote;  ///< kNulle : pas de surcote
        std::uint32_t base_taux_plein;
        std::uint32_t minimum;  ///< kNulle : pas de complément
    };
    static constexpr std::uint32_t kNulle = 0xFFFF'FFFF;
    std::uint32_t ligne(PersonId p, Cents montant, Date effet, Cents pension_totale, SerieRevalorisation serie);

    std::vector<PersonId> person_;  ///< une entrée par pension
    std::vector<Lignes> lignes_;
    std::vector<PersonId> titulaire_;  ///< une entrée par ligne, comme les suivantes
    std::vector<Cents> avant_;
    std::vector<Date> effet_;
    std::vector<Cents> pension_totale_;
    std::vector<SerieRevalorisation> serie_;
    std::vector<Cents> apres_;
};

/// Personne vivante à la date x : pas de décès, ou décès le jour x ou après. Une
/// pension est revalorisée au 1er janvier t si son titulaire est vivant ce jour-là.
[[nodiscard]] constexpr bool vivant_le(const std::optional<Date>& death, Date x) noexcept {
    return !death || *death >= x;
}

}  // namespace microsim::legislation
