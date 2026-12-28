#pragma once

// Réversion Agirc-Arrco dans la simulation (J3, tâche 8), partagée par le module
// LegislationRg (étape e), le rejeu à T0 et l'audit.
//
// Pas de cycle annuel ni de droit en attente, contrairement au régime général
// (reversion_rg.hpp) : sans condition de ressources, tout se déduit de faits datés
// (naissances, décès, mariages) et des droits du défunt.
//   - Date d'effet : premier jour du mois qui suit le décès, ou des 55 ans.
//   - Ayants droit : anciens époux vivants et non remariés à la date d'effet de la
//     première réversion liquidée au titre du défunt. Parts fixées ce jour-là.
//   - Remariage avant la date d'effet : aucun droit. Après : la pension s'éteint le premier
//     jour du mois suivant. Sa ligne reste, avec sa date de fin et des montants nuls.
//   - La ligne est servie comme toute pension Agirc-Arrco : des points, à la valeur de
//     l'année, avec un coefficient de 1.
//
// Les règles (âge, taux, partage, extinction) sont dans
// legislation/agirc_arrco/aa_reversion.catala_fr ; écarts au droit : EAD-034.
//
// Points acquis en cumul intégral par le défunt (J4 bis, tâche 7) : une seconde réversion, aux
// mêmes dates et aux mêmes parts, sur ces seuls points, qu'ils aient déjà donné une nouvelle
// pension ou non (ANI, articles 91 et 109 ; docs/sources-J4bis.md, § 6 h et i).
//
// Rien ici ne lit la réversion du régime général. Celle-ci se calcule après : ces pensions comptent
// dans le plafond de sa majoration de 11,1 % (R. 353-12 CSS), pas dans ses ressources (R. 353-1, 2°).

#include "microsim/legislation/agirc_arrco.hpp"
#include "microsim/legislation/droits_propres.hpp"
#include "microsim/legislation/nouvelle_pension.hpp"
#include "microsim/legislation/reversion_rg.hpp"
#include "microsim/table/group_index.hpp"
#include "microsim/types.hpp"

#include <optional>
#include <span>
#include <vector>

namespace microsim::legislation {

/// Faits lus pour dater les réversions. Les vues et l'index doivent survivre à la valeur.
struct FaitsMariages {
    ColumnView<const Date, PersonId> birth;
    ColumnView<const std::optional<Date>, PersonId> death;
    UnionsColumns unions;
    const GroupIndex<PersonId, UnionId>& unions_de;  ///< clés : les deux partenaires
};

struct DatesReversionAgircArrco {
    PersonId beneficiaire;
    PersonId defunt;
    Date effet;
    Date premiere;                  ///< effet de la première réversion liquidée au titre du défunt
    std::optional<Date> remariage;  ///< connu avant la fin de la période examinée

    friend bool operator==(const DatesReversionAgircArrco&, const DatesReversionAgircArrco&) = default;
};

/// Réversions qui s'ouvrent dans [debut, fin), et celles, plus anciennes, dont le
/// bénéficiaire s'y remarie. Triées par défunt, puis par bénéficiaire. Le défunt peut
/// n'avoir aucun point : liquider_reversions_agirc_arrco l'écarte.
[[nodiscard]] std::vector<DatesReversionAgircArrco> dater_reversions_agirc_arrco(const FaitsMariages& faits, Date debut,
                                                                                 Date fin);

/// Pensions Agirc-Arrco de droit propre, par personne.
class PensionsPropresAgircArrco {
public:
    struct Pension {
        Date effet;
        PensionAgircArrco pension;
    };

    explicit PensionsPropresAgircArrco(std::size_t personnes) : rang_(personnes, kAucune) {}

    void ajouter(PersonId p, const Pension& pension) {
        rang_[p.value()] = static_cast<std::uint32_t>(pensions_.size());
        pensions_.push_back(pension);
    }
    /// nullptr si la personne n'a pas de pension.
    [[nodiscard]] const Pension* de(PersonId p) const noexcept {
        const std::uint32_t r = rang_[p.value()];
        return r == kAucune ? nullptr : &pensions_[r];
    }

private:
    static constexpr std::uint32_t kAucune = 0xFFFF'FFFF;
    std::vector<std::uint32_t> rang_;
    std::vector<Pension> pensions_;
};

/// Points acquis en cumul intégral. La vue et l'index doivent survivre à la valeur.
struct PointsDeCumul {
    DroitsCumulColumns cumul;
    const GroupIndex<PersonId, DroitsCumulId>& cumul_de;
};

struct ReversionAgircArrco {
    DatesReversionAgircArrco dates;
    PensionKind nature;               ///< Reversion, ou ReversionNouvelle
    PensionAgircArrco pension;        ///< points reversés, coefficient de 1, majoration reversée
    MontantsAgircArrco a_l_effet;     ///< à la valeur du point de l'année d'effet
    std::optional<Date> extinction;   ///< absente aussi si le bénéficiaire meurt avant elle
};

struct ResultatReversionsAgircArrco {
    /// Réversions des premières pensions, puis des nouvelles, chacune dans l'ordre des dates ; sans
    /// celles de zéro point.
    std::vector<ReversionAgircArrco> reversions;
    std::vector<LegislationFailure> echecs;       ///< non vide : `reversions` est vide
};

/// Calcule les réversions. `droits` doit donner les carrières et les points de tous les
/// défunts ; `propres`, la pension de ceux qui en avaient une.
[[nodiscard]] ResultatReversionsAgircArrco liquider_reversions_agirc_arrco(
    const ContexteRg& ctx, const FaitsMariages& faits, const FaitsDroitsPropres& droits,
    const PensionsPropresAgircArrco& propres, const PointsDeCumul& nouveaux,
    std::span<const DatesReversionAgircArrco> dates);

}  // namespace microsim::legislation
