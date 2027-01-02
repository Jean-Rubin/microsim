#pragma once

// Réversion de la fonction publique (SRE, CNRACL) et de la RAFP dans la simulation (J4,
// tâche 9), partagée par le module LegislationRg (étape e), le rejeu à T0 et l'audit.
//
// Ni âge ni ressources : tout se déduit de faits datés. Contrairement à l'Agirc-Arrco
// (reversion_agirc_arrco.hpp), une nouvelle vie en couple ne met pas fin au droit : elle le
// suspend, et il reprend quand elle cesse. D'où un état conservé d'une année à l'autre, dans
// DroitsReversion, avec un dossier par (bénéficiaire, défunt, régime).
//
// Cycle d'une année, le premier de chaque mois :
//   1. ouverture. Un droit naît le mois qui suit le décès, pour tous les anciens époux qui
//      ouvrent droit et ne vivent pas en couple ce jour-là ; ils se partagent la réversion au
//      prorata de leurs mariages. Les autres n'auront rien au titre de ce défunt (Eteinte ;
//      sans ligne si le dossier vient de naître). Si tous vivent en couple, le droit attend le
//      premier qui cesse (EnAttente). Une part acquise ne change plus : celle d'un ayant droit
//      qui meurt ne revient pas aux autres ;
//   2. suspension, pour qui vit en couple (union, mariée ou non), et reprise à la fin de
//      l'union. Pensions::End date le début de la suspension, et disparaît à la reprise.
// Un conjoint survivant n'a qu'une réversion publique servie à la fois (L. 88 CPCMR) : la
// dernière ouverte, l'autre restant suspendue. La RAFP n'a pas cette limite.
//
// Suspension au 1er janvier suivant : elle est décidée dès la fin de l'année, pour que les
// montants de cette date soient justes. Ouvertures et reprises de ce jour attendent le cycle
// suivant, qui départage les droits nés d'un décès de décembre.
//
// RAFP : rente, ou capital versé une fois à l'ouverture, qu'aucune union ne remet en cause.
// Rien si le défunt avait touché un capital.
//
// Règles : legislation/fonction_publique/fp_reversion.catala_fr ; écarts : EAD-051 à EAD-054.

#include "microsim/legislation/droits_propres.hpp"
#include "microsim/legislation/reversion_agirc_arrco.hpp"
#include "microsim/legislation/reversion_rg.hpp"
#include "microsim/table/table.hpp"
#include "microsim/types.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace microsim::legislation {

/// Une ligne de DroitsReversion hors du régime général, et sa ligne Pensions.
struct DossierReversionPublique {
    PersonId beneficiaire;
    PersonId defunt;
    Regime regime;
    EtatDroitReversion etat = EtatDroitReversion::EnAttente;
    std::optional<Date> date_effet;
    // Montants mensuels du bénéficiaire, suspendus ou non, au niveau de l'année. RAFP : la
    // rente, sans majoration pour enfants.
    Cents base{0};
    Cents majoration{0};
    CentiPoints points{0};  ///< RAFP : reversés
    Taux coefficient{0};    ///< RAFP : majoration selon l'âge
    Cents capital{0};
    Cents a_l_effet{0};
    std::optional<Date> suspendue_le;
    Cents servi_annee{0};  ///< mensualités de l'année ; un capital n'y compte pas
    // Dernière année calculée, pour les ressources de la réversion du régime général : dans aucune table.
    Cents mensualite{0};             ///< base + majoration, au niveau de cette année
    std::uint16_t mois_servis = 0;  ///< RenteReversion::mois_servis
    Cents total_en_2019{0};          ///< pensions::TotalEn2019 ; nulle hors du cycle de 2019

    [[nodiscard]] bool ouvert() const noexcept {
        return etat == EtatDroitReversion::DefinitiveEntiere || etat == EtatDroitReversion::Suspendue;
    }
    [[nodiscard]] bool servie() const noexcept { return etat == EtatDroitReversion::DefinitiveEntiere; }
    /// Montants des colonnes de Pensions : nuls pendant une suspension.
    [[nodiscard]] Cents base_servie() const noexcept { return servie() ? base : Cents{0}; }
    [[nodiscard]] Cents pension_servie() const noexcept { return servie() ? base + majoration : Cents{0}; }

    friend bool operator==(const DossierReversionPublique&, const DossierReversionPublique&) = default;
};

/// Pensions propres des défunts, publique et RAFP. Les vivants n'ont pas à y être.
class PensionsDefunts {
public:
    struct Publique {
        Regime regime;
        Date effet;
        MontantsPensionRg montants;  ///< au niveau de l'année du décès
        Cents a_l_effet;
    };
    struct Rafp {
        CentiPoints points;
        Taux majoration;
        Cents capital;
    };

    explicit PensionsDefunts(std::size_t personnes) : publique_(personnes, kAucune), rafp_(personnes, kAucune) {}

    void ajouter(PersonId p, const Publique& x) {
        publique_[p.value()] = static_cast<std::uint32_t>(publiques_.size());
        publiques_.push_back(x);
    }
    void ajouter(PersonId p, const Rafp& x) {
        rafp_[p.value()] = static_cast<std::uint32_t>(rafps_.size());
        rafps_.push_back(x);
    }
    /// nullptr si la personne n'en a pas.
    [[nodiscard]] const Publique* publique(PersonId p) const noexcept {
        const std::uint32_t r = publique_[p.value()];
        return r == kAucune ? nullptr : &publiques_[r];
    }
    [[nodiscard]] const Rafp* rafp(PersonId p) const noexcept {
        const std::uint32_t r = rafp_[p.value()];
        return r == kAucune ? nullptr : &rafps_[r];
    }

private:
    static constexpr std::uint32_t kAucune = 0xFFFF'FFFF;
    std::vector<std::uint32_t> publique_;
    std::vector<std::uint32_t> rafp_;
    std::vector<Publique> publiques_;
    std::vector<Rafp> rafps_;
};

/// Les vues et les index doivent survivre à la valeur. `droits` donne les lignes DroitsRg et
/// DroitsFp des défunts marqués par marquer_defunts_publics, et de ceux des dossiers en attente.
struct FaitsReversionPublique {
    const FaitsMariages& mariages;
    const FaitsDroitsPropres& droits;
    ColumnView<const CentiPoints, DroitsFpId> points_rafp;
    const PensionsDefunts& pensions;
};

/// Date d'effet de la réversion : premier jour du mois qui suit le décès, au plus tôt
/// kPremiereReversion (EAD-028).
[[nodiscard]] Date effet_reversion_publique(Date deces) noexcept;

/// Met 1 dans `marques` (indexé par personne) pour chaque défunt marié dont la réversion
/// prendrait effet dans l'année t.
void marquer_defunts_publics(const FaitsMariages& mariages, Year t, std::span<unsigned char> marques);

/// Avance d'un an, jusqu'au 1er janvier t + 1, les dossiers dont le bénéficiaire vit au 1er
/// janvier t, et ajoute à la fin ceux qui naissent en t, triés par défunt, régime et
/// bénéficiaire. Un dossier ajouté est ouvert ou en attente. Non vide : échecs, et
/// `dossiers` est inutilisable. En décembre 2019, les montants ne sont pas encore ceux de janvier : leur
/// revalorisation dépend de toutes les pensions (revaloriser_reversions_de_2020).
[[nodiscard]] std::vector<EchecLiquidation> avancer_reversions_publiques(
    const ContexteRg& ctx, const FaitsReversionPublique& faits, Year t,
    std::vector<DossierReversionPublique>& dossiers);

/// Fin du cycle de 2019 : revalorisation de janvier 2020 selon la pension totale de décembre du bénéficiaire
/// (loi n° 2019-1446, article 81), par personne. Mêmes échecs.
[[nodiscard]] std::vector<EchecLiquidation> revaloriser_reversions_de_2020(
    const ContexteRg& ctx, const FaitsReversionPublique& faits, std::span<const Cents> total_de_decembre,
    std::vector<DossierReversionPublique>& dossiers);

/// Rentes de l'année t, que avancer_reversions_publiques vient de calculer.
[[nodiscard]] RentesReversion rentes_de_reversion(Year t, std::span<const DossierReversionPublique> dossiers);

}  // namespace microsim::legislation
