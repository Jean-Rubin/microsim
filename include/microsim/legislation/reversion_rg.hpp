#pragma once

// Réversion du régime général dans la simulation (J2, tâche 9) : cycle annuel d'un
// ensemble de droits, du décès de l'assuré à celui du bénéficiaire.
//
// Le module LegislationRg (étape e) et l'audit exécutent les mêmes fonctions : le
// premier avance d'un an les droits lus dans DroitsReversion, le second repart de rien et
// rejoue toutes les années. Tout se déduit de faits datés (décès, unions, épisodes) :
// une situation passée se relit telle quelle dans une population plus récente.
//
// Année t, dans cet ordre :
//   1. ouvrir_dossiers : un dossier par (bénéficiaire, défunt) pour chaque décès de t ;
//   2. avancer_dossiers, au fil des mois de t :
//      - demande au premier jour possible (mois suivant le décès, 55 ans), et une
//        nouvelle demande chaque 1er janvier tant que le droit n'est pas ouvert ;
//      - réexamen le premier du mois qui suit l'effet de chaque pension propre du bénéficiaire
//        (personnelle, nouvelle ou fraction) et de chacune de ses réversions de la fonction
//        publique et de la RAFP (circulaire CNAV n° 2010-58, § 22 et 24), à la date définitive, et
//        le mois qui suit le décès d'un autre ayant droit ;
//   3. avancer_dossiers, au 1er janvier t+1 : revalorisation des montants du défunt (ou
//      du montant réduit à titre définitif), puis réexamen de toutes les réversions
//      ouvertes, avec les ressources des trois derniers mois de t.
//
// Quand un bénéficiaire a plusieurs réversions, elles se calculent ensemble à chaque
// date. Règles que les textes lus ne fixent pas : EAD-028 et EAD-029.
//
// Services publics (J4, tâche 6) : la carrière d'un défunt est sa carrière effective
// (carriere_effective.hpp). Qui n'a que des services publics est assuré au régime général
// si ces services y sont rétablis, faute de droit à pension publique ; sinon, il n'y laisse aucun droit. La
// réversion publique est à part (reversion_publique.hpp).
//
// Ressources (R. 353-1 CSS ; J4, tâche 10), sur les 3 ou 12 mois qui précèdent la date x :
//   - pensions personnelles du bénéficiaire et de son partenaire, régime général, Agirc-Arrco,
//     fonction publique et rente RAFP : mensualités dues sur la période. La majoration pour
//     enfants des pensions de base du bénéficiaire en est exclue ; celles de sa complémentaire
//     et de son partenaire comptent (circulaire CNAV n° 2006-6, § 13). Un capital RAFP n'est pas
//     une ressource. Avant toute réduction de cumul (L. 161-22 CSS) ; à part, les cas suivants ;
//   - nouvelles pensions du bénéficiaire et de son partenaire : comme les premières ;
//   - montant modifié : le nouveau vaut pour toute la période, dès le premier du mois qui suit
//     (R. 815-42, al. 2 CSS ; circulaire CNAV n° 2010-58, § 23). Une pension suspendue le mois
//     d'avant compte donc pour zéro ; une pension complète, depuis l'effet de la fraction qu'elle
//     remplace sans interruption ;
//   - retraite progressive : la fraction servie (circulaire CNAV n° 2018-31, § 7.1). Elle n'est pas
//     une pension personnelle pour la date définitive ;
//   - réversions du bénéficiaire, fonction publique et rente RAFP : la mensualité due à la date
//     x, pour toute la période (RentesReversion) ; zéro si elle est suspendue ce jour-là. Ouvertes
//     le même jour que celle du régime général, ou avant, elles comptent dès cette ouverture ;
//     ouvertes après, dès le mois qui suit leur effet (décisions, EAD-024).
// La réversion cesse d'être révisable trois mois après la dernière pension personnelle, tous
// régimes : le régime général, la fonction publique et la RAFP, rente ou capital.
//
// Nouvelle pension d'un défunt qui a eu des droits en cumul intégral (J4 bis, tâche 7) : un
// second dossier, au même bénéficiaire et au titre du même défunt, de nature ReversionNouvelle.
//   - Il part de la nouvelle pension du défunt, ou de celle que l'appelant a liquidée
//     fictivement après un décès prématuré (PensionsPropresRg::nouvelle, nouvelle_pension.hpp).
//   - Mêmes conditions et mêmes dates que l'autre ; ni minimum ni majoration. L'examen des
//     ressources est unique : c'est celui de plusieurs réversions du même bénéficiaire.
//   - La nouvelle pension du bénéficiaire lui-même est une ressource, mais ne rouvre pas la
//     révision (R. 353-1-1, a, CSS).

#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/adaptation_rg.hpp"
#include "microsim/legislation/agirc_arrco.hpp"
#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/carriere_effective.hpp"
#include "microsim/legislation/droits_propres.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/population/enums.hpp"
#include "microsim/population/schema.hpp"
#include "microsim/table/group_index.hpp"
#include "microsim/types.hpp"

#include <cassert>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace microsim::legislation {

/// Aucune réversion n'est ouverte avant cette date : les barèmes de la réversion
/// commencent en 2013, et le droit d'avant le 1er juillet 2004 était différent. Au
/// rejeu, un droit plus ancien s'ouvre à cette date (EAD-028).
inline constexpr Date kPremiereReversion = std::chrono::sys_days{std::chrono::year{2014} / 1 / 1};

/// Droit à réversion d'un bénéficiaire au titre d'un défunt : une ligne de
/// DroitsReversion (mêmes champs) et les montants de sa pension.
struct DossierReversion {
    PersonId beneficiaire;
    PersonId defunt;
    PensionKind nature = PensionKind::Reversion;  ///< ou ReversionNouvelle : autre droit, autre dossier
    EtatDroitReversion etat = EtatDroitReversion::EnAttente;
    std::optional<Date> date_effet = std::nullopt;
    std::optional<Date> date_definitive = std::nullopt;
    NombreEnfants enfants_eus{0};
    Trimestres duree_assurance{0};
    Cents base{0};
    Cents surcote{0};
    Cents base_taux_plein{0};
    Cents montant_reduit{0};
    Cents servi_annee{0};
    // Pension de réversion, montants mensuels.
    Cents montant{0};             ///< sans aucune majoration (Pensions::BaseAmount)
    Cents pension{0};             ///< servi (Pensions::MonthlyAmount)
    Cents pension_a_l_effet{0};   ///< Pensions::AmountAtStart
    /// Après avancer_dossiers : `pension` de décembre t, avant la revalorisation et le réexamen.
    Cents pension_de_decembre{0};

    friend bool operator==(const DossierReversion&, const DossierReversion&) = default;
};

/// Pension de droit propre d'une personne, aux montants de l'année en cours.
struct PensionPropreRg {
    Date effet;
    MontantsPensionRg montants;
    MontantsAgircArrco agirc_arrco{};  ///< même date d'effet ; nuls sans pension complémentaire
    Trimestres manquants{0};           ///< pensions::TrimestresManquants
};

/// Pension de droit propre d'un régime public de base, aux montants de l'année en cours.
struct PensionPropreFp {
    Date effet;
    MontantsPensionRg montants;
    Trimestres manquants{0};  ///< pensions::TrimestresManquants
    /// Mois de t où son service est suspendu (reductions_cumul::MoisSuspendus), et décembre t−1.
    MoisCivils suspendue{};
    bool suspendue_avant = false;
};

/// Fraction de retraite progressive, tous régimes, au montant de l'année t.
struct FractionProgressive {
    Date effet;
    std::optional<Date> fin;  ///< premier jour où elle n'est plus due
    Cents servie;             ///< avant `fin` ; nulle si elle a pris fin au plus tard le 1er janvier t
};

/// Prestation de la RAFP, au niveau de l'année en cours. Un capital a une rente nulle : il ne
/// compte dans aucune ressource, mais son titulaire a bien demandé ce droit.
struct PrestationPropreRafp {
    Date effet;
    Cents rente;
};

/// Nouvelle pension d'un régime, au montant de l'année en cours. Celle du régime général d'un assuré
/// mort avant son effet est fictive, et ne sert qu'à la réversion.
struct PensionNouvelle {
    Date effet;
    Cents montant;  ///< mensuel, positif
};

/// Pensions de droit propre par personne (une au plus dans chaque régime), et nouvelles pensions
/// des assurés qui ont eu des droits en cumul intégral.
class PensionsPropresRg {
public:
    explicit PensionsPropresRg(std::size_t personnes)
        : rang_(personnes, kAucune),
          publique_(personnes, kAucune),
          rafp_(personnes, kAucune),
          nouvelle_(personnes, kAucune),
          nouvelle_aa_(personnes, kAucune),
          fraction_(personnes, kAucune) {}

    void ajouter(PersonId p, const PensionPropreRg& pension) {
        rang_[p.value()] = static_cast<std::uint32_t>(pensions_.size());
        pensions_.push_back(pension);
    }
    /// Pension complémentaire d'une personne dont la pension du régime général est déjà ajoutée.
    void ajouter_agirc_arrco(PersonId p, const MontantsAgircArrco& montants) {
        assert(rang_[p.value()] != kAucune);
        pensions_[rang_[p.value()]].agirc_arrco = montants;
    }
    void ajouter_publique(PersonId p, const PensionPropreFp& pension) {
        publique_[p.value()] = static_cast<std::uint32_t>(publiques_.size());
        publiques_.push_back(pension);
    }
    void ajouter_rafp(PersonId p, const PrestationPropreRafp& prestation) {
        rafp_[p.value()] = static_cast<std::uint32_t>(rafps_.size());
        rafps_.push_back(prestation);
    }
    void ajouter_nouvelle(PersonId p, const PensionNouvelle& pension) {
        nouvelle_[p.value()] = static_cast<std::uint32_t>(nouvelles_.size());
        nouvelles_.push_back(pension);
    }
    void ajouter_nouvelle_agirc_arrco(PersonId p, const PensionNouvelle& pension) {
        nouvelle_aa_[p.value()] = static_cast<std::uint32_t>(nouvelles_.size());
        nouvelles_.push_back(pension);
    }
    /// Fraction de retraite progressive dans un régime de plus : même période, montants ajoutés.
    void ajouter_fraction(PersonId p, const FractionProgressive& fraction) {
        if (const std::uint32_t r = fraction_[p.value()]; r != kAucune) {
            fractions_[r].servie += fraction.servie;
            return;
        }
        fraction_[p.value()] = static_cast<std::uint32_t>(fractions_.size());
        fractions_.push_back(fraction);
    }
    /// Suspension du service pendant un cumul (reductions_cumul::MoisSuspendus). Seule la pension
    /// publique peut l'être : les autres sont prises en dernier, ensemble. Sans effet sans elle.
    void suspendre(PersonId p, MoisCivils mois_de_t, bool en_decembre_precedent) {
        if (const std::uint32_t r = publique_[p.value()]; r != kAucune) {
            publiques_[r].suspendue = mois_de_t;
            publiques_[r].suspendue_avant = en_decembre_precedent;
        }
    }
    /// Régime général : nullptr si la personne n'a pas de pension, comme les deux suivantes.
    [[nodiscard]] const PensionPropreRg* de(PersonId p) const noexcept {
        const std::uint32_t r = rang_[p.value()];
        return r == kAucune ? nullptr : &pensions_[r];
    }
    [[nodiscard]] const PensionPropreFp* publique(PersonId p) const noexcept {
        const std::uint32_t r = publique_[p.value()];
        return r == kAucune ? nullptr : &publiques_[r];
    }
    [[nodiscard]] const PrestationPropreRafp* rafp(PersonId p) const noexcept {
        const std::uint32_t r = rafp_[p.value()];
        return r == kAucune ? nullptr : &rafps_[r];
    }
    /// À part des précédentes : la réduction de cumul ne les lit pas.
    [[nodiscard]] const PensionNouvelle* nouvelle(PersonId p) const noexcept {
        const std::uint32_t r = nouvelle_[p.value()];
        return r == kAucune ? nullptr : &nouvelles_[r];
    }
    [[nodiscard]] const PensionNouvelle* nouvelle_agirc_arrco(PersonId p) const noexcept {
        const std::uint32_t r = nouvelle_aa_[p.value()];
        return r == kAucune ? nullptr : &nouvelles_[r];
    }
    [[nodiscard]] const FractionProgressive* fraction(PersonId p) const noexcept {
        const std::uint32_t r = fraction_[p.value()];
        return r == kAucune ? nullptr : &fractions_[r];
    }

private:
    static constexpr std::uint32_t kAucune = 0xFFFF'FFFF;
    std::vector<std::uint32_t> rang_;
    std::vector<std::uint32_t> publique_;
    std::vector<std::uint32_t> rafp_;
    std::vector<std::uint32_t> nouvelle_;
    std::vector<std::uint32_t> nouvelle_aa_;
    std::vector<std::uint32_t> fraction_;
    std::vector<PensionPropreRg> pensions_;
    std::vector<PensionPropreFp> publiques_;
    std::vector<PrestationPropreRafp> rafps_;
    std::vector<PensionNouvelle> nouvelles_;  ///< des deux régimes
    std::vector<FractionProgressive> fractions_;
};

/// Pensions personnelles de p en 2023, `propres` étant celles de cette année. p a une pension du régime
/// général.
[[nodiscard]] inline PensionsDe2023 pensions_de_2023(PersonId p, const PensionsPropresRg& propres) noexcept {
    const PensionPropreRg& rg = *propres.de(p);
    const PensionPropreFp* publique = propres.publique(p);
    const PrestationPropreRafp* rafp = propres.rafp(p);
    return {.person = p,
            .effet_rg = rg.effet,
            .rg = rg.montants,
            .agirc_arrco = rg.agirc_arrco.total,
            .publique = publique != nullptr ? publique->montants : MontantsPensionRg{},
            .rente_rafp = rafp != nullptr ? rafp->rente : Cents{0}};
}

/// Réversion d'un autre régime, vue de l'année t : fonction publique, rente de la RAFP ou Agirc-Arrco.
struct RenteReversion {
    PersonId beneficiaire;
    Date effet;
    Cents mensualite;  ///< majoration pour enfants comprise, au niveau de t, suspendue ou non
    /// Bit m : servie le 1er du mois m + 1 de t ; bit 12 : le 1er janvier suivant.
    std::uint16_t mois_servis;
};

/// RenteReversion::mois_servis d'une rente due de `effet` à `fin`, exclue.
[[nodiscard]] std::uint16_t mois_dus(Year t, Date effet, std::optional<Date> fin) noexcept;

/// Celles d'une année t, par bénéficiaire.
class RentesReversion {
public:
    RentesReversion() = default;
    RentesReversion(Year t, std::vector<RenteReversion> rentes);

    [[nodiscard]] std::span<const RenteReversion> de(PersonId p) const noexcept;
    /// Mensualités dues à p le jour x, un 1er du mois de t ou le 1er janvier suivant, telles que les
    /// compte une réversion du régime général ouverte à `ouverture`, au plus tard x : une rente qui
    /// s'ouvre après elle ne compte que dès le mois qui suit son effet.
    [[nodiscard]] Cents mensualite(PersonId p, Date x, Date ouverture) const noexcept;

private:
    Year t_{};
    std::vector<RenteReversion> rentes_;
};

/// Réversions des autres régimes en t, à calculer avant celle du régime général.
struct AutresReversions {
    /// Fonction publique et rentes RAFP (reversion_publique.hpp) : des ressources (R. 353-1 CSS).
    const RentesReversion& publiques;
    /// Agirc-Arrco, y compris au titre d'une nouvelle pension (reversion_agirc_arrco.hpp). Exclues des
    /// ressources (R. 353-1, 2°), elles comptent dans le plafond de la majoration de 11,1 % (R. 353-12).
    const RentesReversion& agirc_arrco;
};

/// Total mensuel des pensions de p en décembre t, sans ses réversions du régime général : droits
/// propres de tous les régimes, réversions publiques et Agirc-Arrco. Avant toute réduction ou
/// suspension d'un cumul.
[[nodiscard]] Cents pension_totale_de_decembre(PersonId p, Year t, const PensionsPropresRg& propres,
                                               const AutresReversions& autres) noexcept;

/// Unions vues d'une personne.
struct UnionsColumns {
    ColumnView<const PersonId, UnionId> a;
    ColumnView<const PersonId, UnionId> b;
    ColumnView<const Date, UnionId> start;
    ColumnView<const std::optional<Date>, UnionId> end;
    ColumnView<const std::optional<Date>, UnionId> marriage;
};

/// Faits de la population lus par la réversion. Les index et les liens de famille
/// doivent survivre à la valeur.
struct FaitsReversion {
    ColumnView<const Date, PersonId> birth;
    ColumnView<const std::optional<Date>, PersonId> death;
    UnionsColumns unions;
    const GroupIndex<PersonId, UnionId>& unions_de;  ///< clés : les deux partenaires
    EpisodeColumns ep;
    const GroupIndex<PersonId, EpisodeId>& episodes_de;
    DroitsRgColumns dr;
    /// Carrières ; seules lues : celles des bénéficiaires et des défunts, dossiers à ouvrir compris.
    const GroupIndex<PersonId, DroitsRgId>& droits_de;
    const FamillesRg& familles;
    ServicesPublics publics;  ///< mêmes personnes que `droits_de`
    ColumnView<const CentiPoints, DroitsFpId> points_rafp;
};

using EchecsReversion = std::vector<LegislationFailure>;

/// Ajoute à `dossiers` ceux que font naître les décès de t : un par personne qui a été
/// mariée au défunt et qui vit encore le premier jour du mois suivant, si le défunt
/// était assuré (une pension, au moins un trimestre, ou des services à rétablir), et un second
/// s'il a eu des droits en cumul intégral (`propres.nouvelle`). `retenus` limite les
/// bénéficiaires (indexé par personne) ; vide : tous.
/// `propres` : droits propres pris jusqu'à la fin de t, aux montants de t.
[[nodiscard]] EchecsReversion ouvrir_dossiers(const ContexteRg& ctx, const FaitsReversion& faits,
                                              const PensionsPropresRg& propres, Year t,
                                              std::span<const unsigned char> retenus,
                                              std::vector<DossierReversion>& dossiers);

/// Avance d'une année, t, les dossiers dont le bénéficiaire vit au 1er janvier t ; les
/// autres ne changent pas. En sortie, les montants sont ceux du 1er janvier t+1. Après un
/// échec, les dossiers sont dans un état indéterminé.
[[nodiscard]] EchecsReversion avancer_dossiers(const ContexteRg& ctx, const FaitsReversion& faits,
                                               const PensionsPropresRg& propres, const AutresReversions& autres, Year t,
                                               std::span<DossierReversion> dossiers);

}  // namespace microsim::legislation
