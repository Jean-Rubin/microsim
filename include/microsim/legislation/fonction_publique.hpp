#pragma once

// Fonction publique (J4, tâche 3) : couche d'adaptation et lot de l'acquisition des
// services d'une année, partagés par le module LegislationRg (étape e), le rejeu à T0 et
// l'audit.
//
// Du constat du moteur (bilan annuel) à une ligne DroitsFp :
//   - le versant, État (SRE) ou territorial et hospitalier (CNRACL), est tiré une fois par
//     personne et ne change plus (EAD-036) ;
//   - le traitement est le salaire public de l'année, en euros courants (EAD-015), moins
//     la part moyenne des primes du versant (EAD-037) ;
//   - les jours sont ceux de l'emploi public, par catégorie, sans congé ni service validé
//     (EAD-038). Ce sont des jours calendaires, 365 ou 366 par année pleine ;
//   - à temps partiel, donc en retraite progressive, l'année garde aussi le traitement ramené au
//     temps complet et les jours pondérés par la quotité. Les jours entiers valent pour la durée
//     d'assurance et les durées minimales de services, les jours pondérés pour la seule
//     liquidation (R. 26 CPCMR ; J4 bis, tâche 9) ;
//   - les trimestres de l'année viennent de la règle TrimestresDeServices
//     (legislation/fonction_publique/fp_acquisition.catala_fr) ;
//   - les points de la RAFP, à compter de 2005, viennent des primes : le salaire moins le
//     traitement (fp_rafp.catala_fr ; J4, tâche 7). La part des primes, une moyenne, dépasse
//     le plafond de l'assiette : tous cotisent au plafond (EAD-046).
//
// L'année du départ compte jusqu'à la veille de la date d'effet, et celle du décès jusqu'au
// décès, comme pour les points Agirc-Arrco : l'appelant borne le bilan au départ.
//
// La pension qu'ils ouvrent est dans pension_publique.hpp, la RAFP dans rafp.hpp ; leur retour au régime général, faute
// d'assez de services, dans carriere_effective.hpp.

#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/baremes_fp.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/population/enums.hpp"
#include "microsim/rng/philox.hpp"
#include "microsim/types.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace microsim::legislation {

/// Une ligne DroitsFp existe pour l'année si elle contient au moins un jour d'emploi public
/// (validate_droits). `b` : bilan de l'année civile.
[[nodiscard]] bool acquiert_fonction_publique(const BilanAnnuel& b) noexcept;

/// Jours d'emploi public d'un bilan, sédentaires et actifs.
[[nodiscard]] Jours jours_publics(const BilanAnnuel& b) noexcept;

/// Régime qui sert la pension des fonctionnaires d'un versant.
[[nodiscard]] constexpr Regime regime_du_versant(VersantFp versant) noexcept {
    return versant == VersantFp::Etat ? Regime::Sre : Regime::Cnracl;
}

/// Versant d'une personne : fonction pure de la graine, de la réplication et de la personne,
/// tirée sur son propre flux (StreamId::VersantFp). Il ne dépend ni de l'année du premier
/// emploi public, ni du scénario.
[[nodiscard]] VersantFp tirer_versant(rng::Seed seed, rng::Replication replication, PersonId p,
                                      const PartsFp& parts, Diploma diplome, int generation) noexcept;

/// Part des primes dans le salaire brut d'une personne : celle du groupe où la met le rang `u`, dans
/// [0, 1], de son salaire parmi les fonctionnaires du même versant et du même diplôme.
[[nodiscard]] Taux part_des_primes(const PartsFp& parts, VersantFp versant, Diploma diplome, double u) noexcept;
/// La même, pour la personne `p` : son rang est celui de son écart permanent de salaire. Sans ces
/// colonnes, un diplôme secondaire et le rang du milieu.
[[nodiscard]] Taux part_des_primes(const ContexteRg& ctx, const EpisodeColumns& ep, PersonId p,
                                   VersantFp versant) noexcept;

/// Traitement compris dans un salaire brut : salaire × (1 − part des primes), arrondi au
/// centime le plus proche. `salaire` ≥ 0, `primes` dans [0, 1].
[[nodiscard]] constexpr Cents traitement_du_salaire(Cents salaire, Taux primes) noexcept {
    constexpr std::int64_t kUn = 100'000;
    return Cents{(salaire.value() * (kUn - primes.value()) + kUn / 2) / kUn};
}

/// Jours de services retenus pour la pension : la somme pondérée par la quotité, au jour le plus
/// proche. L'arrondi vient après la somme : 1 188 jours à 60 % en font 713 (R. 26 CPCMR).
[[nodiscard]] constexpr Jours jours_liquidables(CentiJours ponderes) noexcept {
    return Jours{static_cast<Jours::rep>((ponderes.value() + 50) / 100)};
}

/// Services d'une année (colonnes de DroitsFp).
struct ServicesFp {
    Cents traitement;  ///< perçu dans l'année, euros courants
    Jours sedentaires;
    Jours actifs;
    Trimestres trimestres;
    CentiPoints points_rafp{0};
    // Temps partiel (J4 bis, tâche 9) : à temps plein, le traitement et cent fois les jours.
    Cents traitement_temps_plein{0};  ///< ramené au temps complet (L. 15 CPCMR)
    CentiJours liquidables{0};        ///< jours pondérés par la quotité (R. 26 CPCMR)

    friend bool operator==(const ServicesFp&, const ServicesFp&) = default;
};

/// Même usage que LotAcquisitionRg : commencer, ajouter, executer. Le backend n'est appelé
/// qu'une fois par nombre de jours distinct, au plus 366 par année, pour les trimestres ; les
/// points de la RAFP ont une ligne par personne.
class LotAcquisitionFp {
public:
    void commencer(const ContexteRg& ctx, Year annee);
    /// `b` : bilan de l'année civile, avec au moins un jour d'emploi public.
    void ajouter(PersonId p, VersantFp versant, Taux primes, const BilanAnnuel& b);
    [[nodiscard]] BatchResult executer(const ContexteRg& ctx);

    [[nodiscard]] std::size_t size() const noexcept { return person_.size(); }
    [[nodiscard]] Year annee() const noexcept { return annee_; }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return person_[i]; }
    [[nodiscard]] VersantFp versant(std::size_t i) const noexcept { return versant_[i]; }
    [[nodiscard]] ServicesFp services(std::size_t i) const noexcept {
        return {traitement_[i], sedentaires_[i], actifs_[i], trimestres_[ligne_[i]], points_[i],
                traitement_temps_plein_[i], liquidables_[i]};
    }

private:
    static constexpr std::uint32_t kAucune = 0xFFFF'FFFF;

    Year annee_{};
    double indice_salaire_ = 1.0;
    bool couvert_ = true;
    std::vector<PersonId> person_;
    std::vector<VersantFp> versant_;
    std::vector<Cents> traitement_;
    std::vector<Cents> traitement_temps_plein_;
    std::vector<CentiJours> liquidables_;
    std::vector<Cents> primes_;
    std::vector<CentiPoints> points_;
    std::vector<Jours> sedentaires_;
    std::vector<Jours> actifs_;
    std::vector<std::uint32_t> ligne_;  ///< rang de son nombre de jours dans les colonnes suivantes
    std::vector<std::uint32_t> ligne_des_jours_;  ///< kAucune : nombre de jours pas encore vu
    std::vector<PersonId> premier_;  ///< première personne qui a ce nombre de jours
    std::vector<Jours> jours_;
    std::vector<Trimestres> trimestres_;
};

}  // namespace microsim::legislation
