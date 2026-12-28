#pragma once

// Retraite additionnelle de la fonction publique (RAFP ; J4, tâche 7) : date d'effet, lots de
// liquidation et de service, partagés par le module LegislationRg (étape e), le rejeu à T0 et
// l'audit. Les points de l'année s'acquièrent avec les services (LotAcquisitionFp).
// Règles : legislation/fonction_publique/fp_rafp.catala_fr.
//
// La RAFP a sa propre date d'effet, la troisième d'un fonctionnaire : le premier 1er du mois,
// à compter de son départ, où il a l'âge légal de droit commun. Un agent parti plus tôt au
// titre de la catégorie active ou d'une carrière longue l'attend donc. Elle ne suit pas l'effet du
// régime général, qui attend le taux plein (EAD-039).
//
// Cette date se déduit de faits déjà connus, le départ et l'âge : elle n'est ni planifiée, ni
// tirée au sort. Un décès l'empêche ; les points restent alors dans DroitsFp, d'où la
// réversion les lit (reversion_publique.hpp).
//
// La prestation est une ligne Pensions de droit propre, régime Rafp : soit une rente
// mensuelle, soit un capital versé une fois (pensions::Capital), jamais les deux.

#include "microsim/legislation/lots_rg.hpp"
#include "microsim/population/schema.hpp"
#include "microsim/table/table.hpp"
#include "microsim/types.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace microsim::legislation {

/// Première année qui donne des points (loi n° 2003-775, art. 76).
inline constexpr Year kPremiereAnneeRafp{2005};

/// Une personne partie qui a eu un emploi public, et n'a pas encore sa RAFP.
struct AttenteRafp {
    PersonId person;
    /// Admission à la retraite. C'est le départ : la première pension de base, publique ou, sous
    /// deux ans de services, du régime général, prend effet ce jour-là.
    Date admission;
};

/// Date d'effet dans l'année t de chaque personne de `attente` : premier 1er du mois de t, à
/// compter de l'admission, où elle est en vie et a l'âge légal. Absente s'il n'y en a pas.
/// L'année suivante, l'appelant ne présente plus celles qui ont eu une date.
[[nodiscard]] BatchResult dater_rafp(const ContexteRg& ctx, ColumnView<const Date, PersonId> birth,
                                     ColumnView<const std::optional<Date>, PersonId> death,
                                     std::span<const AttenteRafp> attente, Year t,
                                     std::vector<std::optional<Date>>& effet);

/// Prestation à sa date d'effet. `rente` ou `capital` est nul, jamais les deux.
struct PrestationRafp {
    CentiPoints points;
    Taux majoration;  ///< selon l'âge à la date d'effet, au moins 1
    Cents rente;      ///< mensuelle
    Cents capital;    ///< versé une fois

    friend bool operator==(const PrestationRafp&, const PrestationRafp&) = default;
};

class LotLiquidationRafp {
public:
    void clear() noexcept;
    /// `points` > 0.
    void ajouter(PersonId p, Date naissance, Date admission, Date effet, CentiPoints points);
    /// Un droit non ouvert à la date d'effet est un échec (DroitNonOuvert).
    [[nodiscard]] BatchResult executer(const ContexteRg& ctx);

    [[nodiscard]] std::size_t size() const noexcept { return person_.size(); }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return person_[i]; }
    [[nodiscard]] Date effet(std::size_t i) const noexcept { return effet_[i]; }
    [[nodiscard]] PrestationRafp prestation(std::size_t i) const noexcept {
        return {points_[i], majoration_[i], rente_[i], capital_[i]};
    }

private:
    std::vector<PersonId> person_;
    std::vector<Date> naissance_;
    std::vector<Date> admission_;
    std::vector<Date> effet_;
    std::vector<CentiPoints> points_;
    std::vector<StatutLiquidation> statut_;
    std::vector<Date> ouverture_;
    std::vector<Taux> majoration_;
    std::vector<Cents> rente_;
    std::vector<Cents> capital_;
};

/// Points de toute la carrière, par personne (`n` personnes).
[[nodiscard]] std::vector<CentiPoints> totaliser_points_rafp(ColumnView<const PersonId, DroitsFpId> person,
                                                             ColumnView<const CentiPoints, DroitsFpId> points,
                                                             std::size_t n);

struct OuvertureRafp {
    PersonId person;
    Date effet;
    PrestationRafp prestation;
};

struct OuverturesRafp {
    std::vector<OuvertureRafp> ouvertes;  ///< dans l'ordre de `attente`
    std::vector<LegislationFailure> echecs;
};

/// Prestations qui prennent effet dans l'année t : date, puis liquidation. `points` : total par
/// personne (totaliser_points_rafp) ; qui n'en a pas est ignoré. Un échec de
/// liquidation n'écarte que la personne ; un échec du calcul des dates, toute l'année.
[[nodiscard]] OuverturesRafp ouvrir_rafp(const ContexteRg& ctx, ColumnView<const Date, PersonId> birth,
                                         ColumnView<const std::optional<Date>, PersonId> death,
                                         std::vector<AttenteRafp> attente, std::span<const CentiPoints> points,
                                         Year t);

/// Rentes d'une année, à la valeur de service de son 1er janvier.
class LotServiceRafp {
public:
    void clear() noexcept;
    void ajouter(PersonId p, CentiPoints points, Taux majoration);
    [[nodiscard]] BatchResult executer(const ContexteRg& ctx, Year annee);

    [[nodiscard]] std::size_t size() const noexcept { return person_.size(); }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return person_[i]; }
    [[nodiscard]] Cents rente(std::size_t i) const noexcept { return rente_[i]; }

private:
    std::vector<PersonId> person_;
    std::vector<CentiPoints> points_;
    std::vector<Taux> majoration_;
    std::vector<Cents> rente_;
};

}  // namespace microsim::legislation
