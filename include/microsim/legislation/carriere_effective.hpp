#pragma once

// Carrière effective d'une personne au régime général (J4, tâche 5) : ce que lit
// LiquidationRg quand la personne a aussi relevé de la fonction publique. Une seule
// définition, partagée par les essais du module de départ, la liquidation des départs,
// l'audit et les réversions (régime général et Agirc-Arrco). La pension publique se calcule
// aussi à partir d'elle (pension_publique.hpp), à sa propre date d'effet.
//
// Règles (legislation/fonction_publique/fp_coordination.catala_fr), selon la durée totale
// des services publics. Deux ans donnent droit à une pension publique, ou quinze ans pour qui a quitté
// la fonction publique avant 2011 (EAD-076) :
//   - en dessous : pas de pension publique. Chaque année de services est rétablie au
//     régime général, sur le traitement seul, et tous les enfants y restent ;
//   - sinon : chaque année de services compte dans la durée tous régimes, pas dans
//     celle du régime général. Les enfants que la fonction publique prend quittent le régime
//     général : leurs trimestres comptent tous régimes, mais ne réduisent pas les années du
//     salaire annuel moyen. Le régime général garde ses trimestres pour les autres enfants.
//
// Une personne sans service public garde ses lignes DroitsRg et les trimestres de
// LotEnfantsRg, sans aucun appel de plus. DroitsRg ne contient jamais l'emploi public
// (adaptation_rg.hpp), qui n'est que dans DroitsFp : chaque jour compte dans un seul régime,
// que ce fichier choisit. Tous les appelants passent donc les services de la même façon
// (ServicesPublics::verser) ; en oublier un les perdrait.
//
// Services de l'année du départ : jusqu'à la veille du départ, alors que le compte du régime
// général s'arrête au trimestre civil (EAD-040).

#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/adaptation_rg.hpp"
#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/fonction_publique.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/population/enums.hpp"
#include "microsim/table/group_index.hpp"
#include "microsim/types.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace microsim::legislation {

/// Colonnes de DroitsFp.
struct DroitsFpColumns {
    ColumnView<const Year, DroitsFpId> annee;
    ColumnView<const Cents, DroitsFpId> traitement;
    ColumnView<const Jours, DroitsFpId> sedentaires;
    ColumnView<const Jours, DroitsFpId> actifs;
    ColumnView<const Trimestres, DroitsFpId> trimestres;
    ColumnView<const Cents, DroitsFpId> traitement_temps_plein;
    ColumnView<const CentiJours, DroitsFpId> liquidables;

    [[nodiscard]] ServicesFp operator[](DroitsFpId r) const noexcept {
        return {traitement[r], sedentaires[r], actifs[r], trimestres[r], CentiPoints{0}, traitement_temps_plein[r],
                liquidables[r]};
    }
};

/// Début des services publics : premier épisode d'emploi public. `eps` : épisodes d'une
/// personne, dans l'ordre chronologique.
[[nodiscard]] std::optional<Date> date_de_recrutement(const EpisodeColumns& cols,
                                                      std::span<const EpisodeId> eps) noexcept;

/// Relève du régime général au 31 décembre de la dernière ligne : un salaire porté au compte,
/// ou un trimestre. Ses enfants n'y suffisent pas, ni des services publics (SortDesServices).
[[nodiscard]] bool affilie_au_rg(const DroitsRgColumns& cols, std::span<const DroitsRgId> rows) noexcept;

/// À quel régime reviennent les services publics d'une personne.
enum class SortDesServices : std::uint8_t {
    Aucun,          ///< pas de service public
    Retablis,       ///< au régime général : pas assez de services
    PensionPublique,
};

/// Dates des services publics d'une personne.
struct DatesPubliques {
    Date recrutement;  ///< premier jour de services
    Date effet;        ///< de la pension publique, réelle ou supposée ; celle du régime général peut suivre
    Date radiation;    ///< premier jour sans service, au plus tard `effet` (ServicesPublics::cessation)
};

/// Même usage que les autres lots : clear, puis pour chaque personne ouvrir et ce qui la
/// concerne, puis executer. `familles`, et ce que désignent `dr` et les lignes passées à
/// ouvrir, doivent survivre au lot.
/// Services actifs d'une personne, donnés année par année dans l'ordre. Le jour où ils atteignent
/// quinze ans se compte comme si ceux de cette année-là commençaient au 1er janvier (EAD-041).
class CumulActifs {
public:
    void ajouter(Year annee, Jours actifs) noexcept {
        if (!quinze_ans_ && total_ + actifs >= kQuinzeAns) {
            quinze_ans_ = first_day_of(annee) + std::chrono::days{(kQuinzeAns - total_).value() - 1};
        }
        total_ += actifs;
    }
    [[nodiscard]] Jours total() const noexcept { return total_; }
    [[nodiscard]] std::optional<Date> quinze_ans() const noexcept { return quinze_ans_; }

private:
    static constexpr Jours kQuinzeAns{5'478};
    Jours total_{0};
    std::optional<Date> quinze_ans_;
};

class LotCarrieresRg {
public:
    LotCarrieresRg(const FamillesRg& familles, const DroitsRgColumns& dr) noexcept : familles_{&familles}, dr_{dr} {}

    void clear() noexcept;
    /// Personne suivante, pour une pension du régime général à la date `effet`. `droits` : ses
    /// lignes DroitsRg, par année croissante.
    void ouvrir(PersonId p, Date effet, std::span<const DroitsRgId> droits);
    /// Année du régime général qui n'est pas encore dans DroitsRg (essai de départ), après
    /// toutes les autres.
    void ligne_rg(Year annee, Cents spc, Trimestres cotises, Trimestres assimiles, Trimestres avpf = Trimestres{0});
    /// Services publics de la personne ouverte : ses lignes DroitsFp, par année croissante.
    void services(const DatesPubliques& dates, const DroitsFpColumns& cols, std::span<const DroitsFpId> rows);
    /// Une seule année, après celles déjà données.
    void services(const DatesPubliques& dates, Year annee, const ServicesFp& s);

    /// Ce que la pension publique retient d'une personne, en plus de sa carrière.
    struct FaitsPublics {
        Jours services;  ///< jours entiers : durées minimales
        Jours actifs;
        std::optional<Date> quinze_ans_actifs;  ///< CumulActifs
        Jours liquidables;  ///< ramenés au temps complet (R. 26 CPCMR)
        Cents traitement_derniere_annee;  ///< ramené au temps complet (L. 15 CPCMR)
        Jours jours_derniere_annee;
        Trimestres bonification;
        Trimestres majoration;
        NombreEnfants eleves;  ///< nés avant l'effet public (EAD-043)
    };

    /// Au plus un échec par personne. Rien de ce qui suit n'a de sens pour une personne en échec.
    [[nodiscard]] BatchResult executer(const ContexteRg& ctx);

    [[nodiscard]] std::size_t size() const noexcept { return person_.size(); }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return person_[i]; }
    [[nodiscard]] SortDesServices sort_des_services(std::size_t i) const noexcept { return sort_[i]; }
    /// Enfants : trimestres et nombre au régime général, trimestres de la fonction publique.
    [[nodiscard]] const MajorationsEnfantsRg& enfants(std::size_t i) const noexcept { return total_[i]; }

    /// Seulement pour une personne dont le sort est PensionPublique.
    [[nodiscard]] const FaitsPublics& faits_publics(std::size_t i) const noexcept { return publics_[i]; }

    /// Années de la personne i, par année croissante : f(année, salaire porté au compte, trimestres
    /// cotisés, assimilés, publics, de parent au foyer).
    template <class F>
    void pour_chaque_ligne(std::size_t i, F&& f) const {
        pour_chaque_annee(i, [&](const Annee& a) { f(a.annee, a.spc, a.cotises, a.assimiles, a.autres, a.avpf); });
    }
    /// Années de services publics de la personne i, par année croissante : f(année, traitement
    /// ramené au temps complet, jours).
    template <class F>
    void pour_chaque_annee_de_services(std::size_t i, F&& f) const {
        for (std::size_t k = premiere_fp_[i]; k < fin_fp(i); ++k) {
            f(annee_fp_[k], traitement_temps_plein_[k], jours_[k]);
        }
    }
    /// Ajoute à `liq` les années de la personne i, entre LotLiquidationRg::ouvrir et fermer.
    void verser(std::size_t i, LotLiquidationRg& liq) const {
        pour_chaque_annee(
            i, [&](const Annee& a) { liq.ligne(a.annee, a.spc, a.cotises, a.assimiles, a.autres, a.avpf); });
    }
    /// Durée d'assurance au régime général, enfants compris : LiquidationRgOut::duree_assurance.
    [[nodiscard]] Trimestres duree_rg(std::size_t i) const {
        Trimestres d = total_[i].trimestres;
        pour_chaque_annee(i, [&](const Annee& a) { d += a.cotises + a.avpf + a.assimiles; });
        return d;
    }
    /// Trimestres cotisés au régime général, années rétablies comprises.
    [[nodiscard]] Trimestres cotises_rg(std::size_t i) const {
        Trimestres d{0};
        pour_chaque_annee(i, [&](const Annee& a) { d += a.cotises; });
        return d;
    }

private:
    /// Une année de carrière, telle que la liquidation la lit.
    struct Annee {
        Year annee;
        Cents spc;
        Trimestres cotises;
        Trimestres assimiles;
        Trimestres autres;
        Trimestres avpf;
    };

    [[nodiscard]] std::size_t fin_rg(std::size_t i) const noexcept {
        return i + 1 < person_.size() ? premiere_rg_[i + 1] : annee_rg_.size();
    }
    [[nodiscard]] std::size_t fin_fp(std::size_t i) const noexcept {
        return i + 1 < person_.size() ? premiere_fp_[i + 1] : annee_fp_.size();
    }

    /// Années du compte au régime général de la personne i, avant tout rétablissement.
    template <class F>
    void pour_chaque_ligne_rg(std::size_t i, F&& f) const {
        for (const DroitsRgId r : droits_[i]) {
            f(Annee{dr_.annee[r], dr_.salaire_porte_au_compte[r], dr_.trimestres_cotises[r],
                    dr_.trimestres_assimiles[r], Trimestres{0}, dr_.trimestres_avpf[r]});
        }
        for (std::size_t k = premiere_rg_[i]; k < fin_rg(i); ++k) {
            f(Annee{annee_rg_[k], spc_rg_[k], cotises_rg_[k], assimiles_rg_[k], Trimestres{0}, avpf_rg_[k]});
        }
    }

    /// Ligne de services k, telle qu'elle entre dans la carrière ; `rg` : le compte de la
    /// même année au régime général, vide s'il n'y en a pas.
    [[nodiscard]] Annee annee_de_services(std::size_t i, std::size_t k, const Annee& rg) const noexcept {
        if (sort_[i] == SortDesServices::Retablis) {
            return {annee_fp_[k],           spc_retabli_[k], cotises_retablis_[k],
                    assimiles_retablis_[k], Trimestres{0},   avpf_retablis_[k]};
        }
        return {annee_fp_[k], rg.spc, rg.cotises, rg.assimiles, trimestres_fp_[k], rg.avpf};
    }

    /// Années de la carrière effective, par année croissante : fusion des deux régimes.
    template <class F>
    void pour_chaque_annee(std::size_t i, F&& f) const {
        std::size_t k = premiere_fp_[i];
        const std::size_t fin = fin_fp(i);
        const auto services_seuls = [&] {
            f(annee_de_services(i, k, Annee{annee_fp_[k], Cents{0}, Trimestres{0}, Trimestres{0}, Trimestres{0},
                                          Trimestres{0}}));
            ++k;
        };
        pour_chaque_ligne_rg(i, [&](const Annee& rg) {
            while (k < fin && annee_fp_[k] < rg.annee) {
                services_seuls();
            }
            if (k < fin && annee_fp_[k] == rg.annee) {
                f(annee_de_services(i, k, rg));
                ++k;
            } else {
                f(rg);
            }
        });
        while (k < fin) {
            services_seuls();
        }
    }

    const FamillesRg* familles_;
    DroitsRgColumns dr_;
    LotEnfantsRg enfants_;

    // Une entrée par personne.
    std::vector<PersonId> person_;
    std::vector<std::span<const DroitsRgId>> droits_;
    std::vector<std::size_t> premiere_rg_;  ///< première de ses lignes annee_rg_…
    std::vector<std::size_t> premiere_fp_;  ///< première de ses lignes annee_fp_…
    std::vector<Date> recrutement_;
    std::vector<Date> effet_public_;
    std::vector<Date> radiation_;
    std::vector<SortDesServices> sort_;
    std::vector<MajorationsEnfantsRg> total_;
    std::vector<FaitsPublics> publics_;  ///< vide si le lot n'a aucun service public

    // Années du régime général ajoutées par ligne_rg.
    std::vector<Year> annee_rg_;
    std::vector<Cents> spc_rg_;
    std::vector<Trimestres> cotises_rg_;
    std::vector<Trimestres> assimiles_rg_;
    std::vector<Trimestres> avpf_rg_;

    // Années de services publics, et leur rétablissement éventuel.
    std::vector<Year> annee_fp_;
    std::vector<Cents> traitement_;  ///< perçu : rétablissement
    std::vector<Cents> traitement_temps_plein_;
    std::vector<CentiJours> liquidables_;
    std::vector<Jours> jours_;
    std::vector<Jours> actifs_;
    std::vector<Trimestres> trimestres_fp_;
    std::vector<Cents> spc_retabli_;
    std::vector<Trimestres> cotises_retablis_;
    std::vector<Trimestres> assimiles_retablis_;
    std::vector<Trimestres> avpf_retablis_;
};

/// Services publics d'une population : les lignes DroitsFp, et les épisodes, qui en donnent
/// les dates. Les index doivent survivre à la valeur, et donner les lignes de toutes les
/// personnes interrogées.
struct ServicesPublics {
    DroitsFpColumns fp;
    const GroupIndex<PersonId, DroitsFpId>& lignes_de;
    EpisodeColumns ep;
    const GroupIndex<PersonId, EpisodeId>& episodes_de;
    ColumnView<const std::optional<VersantFp>, PersonId> versant;
    ColumnView<const std::optional<Date>, PersonId> depart;  ///< persons::DateDepart

    /// Date d'effet de la pension publique, réelle ou supposée, vue d'une date `effet` : le
    /// départ s'il a eu lieu, sinon `effet`.
    [[nodiscard]] Date effet_public(PersonId p, Date effet) const noexcept;
    /// Premier jour sans service avant `effet` : fin du dernier emploi public, ou `effet` si
    /// cet emploi dure encore. La personne a au moins un emploi public avant `effet`.
    [[nodiscard]] Date cessation(PersonId p, Date effet) const noexcept;
    /// Radiation des cadres vue d'une date `effet` : la cessation, au plus tard le départ (EAD-076).
    [[nodiscard]] Date radiation(PersonId p, Date effet) const noexcept { return cessation(p, effet_public(p, effet)); }
    /// Jours de services avant `fin`, à la veille, et avant le départ. L'année de `fin` est lue dans les épisodes :
    /// sa ligne DroitsFp n'a pas besoin d'exister, et la situation en cours se prolonge.
    [[nodiscard]] Jours jours_avant(PersonId p, Date fin) const noexcept;
    /// Donne à `lot` tous les services de la personne ouverte, pour une pension du régime
    /// général, ou publique, à la date `effet`.
    void verser(PersonId p, Date effet, LotCarrieresRg& lot) const;
};

/// Droit à une pension publique de chaque personne `person[i]`, d'après ses services avant
/// `dates[i]`. `droit` reçoit une valeur par personne. Aucun appel pour qui n'a pas de service.
[[nodiscard]] BatchResult droits_publics(const ContexteRg& ctx, const ServicesPublics& services,
                                         std::span<const PersonId> person, std::span<const Date> dates,
                                         std::vector<DroitPensionFp>& droit);

}  // namespace microsim::legislation
