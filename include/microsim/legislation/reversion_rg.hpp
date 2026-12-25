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
//      - réexamen à la date d'effet de la pension personnelle du bénéficiaire, à la
//        date définitive, et le mois qui suit le décès d'un autre ayant droit ;
//   3. avancer_dossiers, au 1er janvier t+1 : revalorisation des montants du défunt (ou
//      du montant réduit à titre définitif), puis réexamen de toutes les réversions
//      ouvertes, avec les ressources des trois derniers mois de t.
//
// Quand un bénéficiaire a plusieurs réversions, elles se calculent ensemble à chaque
// date. Règles que les textes lus ne fixent pas : EAD-028 et EAD-029.
//
// Services publics (J4, tâche 6) : la carrière d'un défunt est sa carrière effective
// (carriere_effective.hpp). Qui n'a que des services publics est assuré au régime général
// si ces services y sont rétablis, faute de deux ans ; sinon, il n'y laisse aucun droit. La
// réversion publique est à part (reversion_publique.hpp). Les pensions publiques, propres ou de
// réversion, compteront dans les ressources avec la tâche 10 : d'ici là, elles n'y sont pas.

#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/adaptation_rg.hpp"
#include "microsim/legislation/agirc_arrco.hpp"
#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/carriere_effective.hpp"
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

    friend bool operator==(const DossierReversion&, const DossierReversion&) = default;
};

/// Pension de droit propre d'une personne, aux montants de l'année en cours.
struct PensionPropreRg {
    Date effet;
    MontantsPensionRg montants;
    MontantsAgircArrco agirc_arrco{};  ///< même date d'effet ; nuls sans pension complémentaire
};

/// Pensions de droit propre par personne (une au plus).
class PensionsPropresRg {
public:
    explicit PensionsPropresRg(std::size_t personnes) : rang_(personnes, kAucune) {}

    void ajouter(PersonId p, const PensionPropreRg& pension) {
        rang_[p.value()] = static_cast<std::uint32_t>(pensions_.size());
        pensions_.push_back(pension);
    }
    /// Pension complémentaire d'une personne dont la pension du régime général est déjà ajoutée.
    void ajouter_agirc_arrco(PersonId p, const MontantsAgircArrco& montants) {
        assert(rang_[p.value()] != kAucune);
        pensions_[rang_[p.value()]].agirc_arrco = montants;
    }
    /// nullptr si la personne n'a pas de pension.
    [[nodiscard]] const PensionPropreRg* de(PersonId p) const noexcept {
        const std::uint32_t r = rang_[p.value()];
        return r == kAucune ? nullptr : &pensions_[r];
    }

private:
    static constexpr std::uint32_t kAucune = 0xFFFF'FFFF;
    std::vector<std::uint32_t> rang_;
    std::vector<PensionPropreRg> pensions_;
};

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
};

using EchecsReversion = std::vector<LegislationFailure>;

/// Ajoute à `dossiers` ceux que font naître les décès de t : un par personne qui a été
/// mariée au défunt et qui vit encore le premier jour du mois suivant, si le défunt
/// était assuré (une pension, au moins un trimestre, ou des services à rétablir). `retenus` limite les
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
                                               const PensionsPropresRg& propres, Year t,
                                               std::span<DossierReversion> dossiers);

}  // namespace microsim::legislation
