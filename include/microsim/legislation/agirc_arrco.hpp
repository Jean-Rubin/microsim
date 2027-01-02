#pragma once

// Agirc-Arrco (J3, tâches 5 et 6) : couche d'adaptation et lots de l'acquisition des
// points, de la liquidation et du service, partagés par le module LegislationRg
// (étape e), le rejeu à T0 et l'audit.
//
// Du constat du moteur (bilan annuel, chômage indemnisé) aux entrées de
// AcquisitionPoints (legislation/agirc_arrco/aa_acquisition.catala_fr) :
//   - seul l'emploi privé donne des points ; l'emploi public n'en donne pas, même
//     quand ses services sont rétablis au régime général (EAD-016) ;
//   - le salaire est transmis sans plafond : c'est la règle qui le répartit entre les
//     tranches, d'après les jours d'emploi de l'année ;
//   - le chômage indemnisé compte s'il suit un emploi privé, sur le salaire de cet
//     emploi (EAD-031) ;
//   - les euros de l'année de base deviennent des euros courants (EAD-015).
//
// L'année du départ compte jusqu'à la veille de la date d'effet, et celle du décès
// jusqu'au décès : l'arrêt du compte au trimestre civil (R. 351-1 CSS,
// arret_du_compte) est une règle du seul régime général. L'appelant borne
// le bilan au départ (avant_le_depart, adaptation_rg.hpp) : un emploi de retraité ne donne
// aucun point (J4 bis, tâche 4).

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/population/points_agirc.hpp"
#include "microsim/types.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace microsim::legislation {

struct EntreeAcquisitionAgircArrco {
    Cents salaire_annuel;  ///< emploi privé, euros courants de l'année
    Jours jours_emploi;
    Cents salaire_reference_chomage;  ///< pour les jours indemnisés, euros courants de l'année
    Jours jours_chomage_indemnise;

    friend bool operator==(const EntreeAcquisitionAgircArrco&, const EntreeAcquisitionAgircArrco&) = default;
};

/// Une ligne DroitsAgircArrco existe pour l'année si elle contient au moins un jour
/// d'emploi privé, ou de chômage indemnisé qui suit un emploi privé (validate_droits).
/// `b` et `c` : bilan et chômage (chomage_apres_emploi, Emploi::Prive) de l'année civile.
[[nodiscard]] bool acquiert_agirc_arrco(const BilanAnnuel& b, const ChomageIndemnise& c) noexcept;

/// Entrées d'acquisition ; `indice_salaire` = I_w de l'année du bilan.
[[nodiscard]] EntreeAcquisitionAgircArrco entree_acquisition_agirc_arrco(const BilanAnnuel& b,
                                                                         const ChomageIndemnise& c,
                                                                         double indice_salaire) noexcept;

/// Points d'une année, par tranche (colonnes de DroitsAgircArrco). Avant 2019 : points de l'Arrco, puis de
/// l'Agirc.
struct PointsAgircArrco {
    CentiPoints tranche_1;
    CentiPoints tranche_2;

    friend bool operator==(const PointsAgircArrco&, const PointsAgircArrco&) = default;
};

/// Même usage que LotAcquisitionRg : commencer, ajouter, executer.
class LotAcquisitionAgircArrco {
public:
    void commencer(const ContexteRg& ctx, Year annee);
    void ajouter(PersonId p, const BilanAnnuel& b, const ChomageIndemnise& c);
    [[nodiscard]] BatchResult executer(const ContexteRg& ctx);

    [[nodiscard]] std::size_t size() const noexcept { return person_.size(); }
    [[nodiscard]] Year annee() const noexcept { return annee_; }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return person_[i]; }
    [[nodiscard]] PointsAgircArrco points(std::size_t i) const noexcept { return {tranche_1_[i], tranche_2_[i]}; }

private:
    Year annee_{};
    double indice_salaire_ = 1.0;
    bool couvert_ = true;
    std::vector<PersonId> person_;
    std::vector<Cents> salaire_;
    std::vector<Jours> jours_emploi_;
    std::vector<Cents> reference_;
    std::vector<Jours> jours_chomage_;
    std::vector<CentiPoints> tranche_1_;
    std::vector<CentiPoints> tranche_2_;
};

// --- Liquidation et service (J3, tâche 6) -------------------------------------------

/// Colonnes de DroitsAgircArrco lues pour totaliser des points.
struct DroitsAgircArrcoColumns {
    ColumnView<const Year, DroitsAgircArrcoId> annee;
    ColumnView<const CentiPoints, DroitsAgircArrcoId> tranche_1;
    ColumnView<const CentiPoints, DroitsAgircArrcoId> tranche_2;
};

/// Points des lignes `rows` (celles d'une personne), par régime et par période.
[[nodiscard]] PointsAcquis points_acquis(const DroitsAgircArrcoColumns& cols,
                                         std::span<const DroitsAgircArrcoId> rows) noexcept;

/// Coefficient de solidarité ou majorant d'une pension (colonnes CoefficientTemporaire et
/// FinCoefficientTemporaire de Pensions) : il s'applique de l'effet à `fin`, jour exclu. Neutre par défaut.
struct CoefficientTemporaireAcquis {
    Taux valeur{100'000};
    Date debut{};
    Date fin{};

    [[nodiscard]] bool neutre() const noexcept { return valeur == Taux{100'000}; }
    /// Ce qu'en voit le service de l'année `annee`.
    [[nodiscard]] CoefficientDeLAnnee en(Year annee) const noexcept;

    /// Deux coefficients neutres sont égaux, quelles que soient leurs dates.
    friend bool operator==(const CoefficientTemporaireAcquis& a, const CoefficientTemporaireAcquis& b) noexcept {
        return a.valeur == b.valeur && (a.neutre() || (a.debut == b.debut && a.fin == b.fin));
    }
};

/// Pension conservée en points (colonnes Points, Coefficient et PointsMajoration de Pensions).
struct PensionAgircArrco {
    CentiPoints points;
    Taux coefficient;
    CentiPoints majoration;
    CoefficientTemporaireAcquis temporaire{};

    friend bool operator==(const PensionAgircArrco&, const PensionAgircArrco&) = default;
};

/// Montants mensuels d'une année (colonnes MonthlyAmount, BaseAmount et BaseAmountTauxPlein).
struct MontantsAgircArrco {
    Cents total;
    Cents base;             ///< sans la majoration pour enfants
    Cents base_taux_plein;  ///< ni la minoration

    friend bool operator==(const MontantsAgircArrco&, const MontantsAgircArrco&) = default;
};

/// Même usage que LotLiquidationRg : clear, ajouter, executer.
class LotLiquidationAgircArrco {
public:
    void clear() noexcept;
    /// `decote` et `enfants_eus` : ceux de la liquidation du régime général, à la même
    /// date d'effet.
    void ajouter(PersonId p, Date naissance, Date effet, const PointsAcquis& points, Trimestres decote,
                 NombreEnfants enfants_eus, NatureLiquidation nature = NatureLiquidation::Definitive);
    [[nodiscard]] BatchResult executer(const ContexteRg& ctx);

    [[nodiscard]] std::size_t size() const noexcept { return person_.size(); }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return person_[i]; }
    [[nodiscard]] PensionAgircArrco pension(std::size_t i) const noexcept {
        return {total_[i], coefficient_[i], majoration_[i]};
    }
    /// Montants de l'année d'effet, si elle précède 2019 : chaque régime a sa valeur du point.
    [[nodiscard]] std::optional<MontantsAgircArrco> montants_avant_2019(std::size_t i) const noexcept {
        return year_of(effet_[i]) < kPremiereAnneeUnifiee
                   ? std::optional{MontantsAgircArrco{pension_[i], base_[i], base_taux_plein_[i]}}
                   : std::nullopt;
    }

private:
    std::vector<PersonId> person_;
    std::vector<Date> naissance_;
    std::vector<Date> effet_;
    std::vector<PointsAcquis> points_;
    std::vector<Trimestres> decote_;
    std::vector<NombreEnfants> enfants_;
    std::vector<NatureLiquidation> nature_;
    std::vector<CentiPoints> total_;
    std::vector<Taux> coefficient_;
    std::vector<CentiPoints> majoration_;
    std::vector<Cents> pension_;
    std::vector<Cents> base_;
    std::vector<Cents> base_taux_plein_;
};

/// Montants d'une année, une ligne par pension.
class LotServiceAgircArrco {
public:
    void clear() noexcept;
    void ajouter(PersonId p, const PensionAgircArrco& pension);
    [[nodiscard]] BatchResult executer(const ContexteRg& ctx, Year annee);

    [[nodiscard]] std::size_t size() const noexcept { return person_.size(); }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return person_[i]; }
    [[nodiscard]] MontantsAgircArrco montants(std::size_t i) const noexcept {
        return {total_[i], base_[i], base_taux_plein_[i]};
    }

private:
    std::vector<PersonId> person_;
    std::vector<CentiPoints> points_;
    std::vector<Taux> coefficient_;
    std::vector<CentiPoints> majoration_;
    std::vector<CoefficientTemporaireAcquis> temporaire_;  ///< vide si toutes les pensions sont neutres
    std::vector<Cents> total_;
    std::vector<Cents> base_;
    std::vector<Cents> base_taux_plein_;
};

/// Pension dont on veut les montants de l'année `annee`.
struct PensionDatee {
    PersonId person;
    Year annee;
    PensionAgircArrco pension;
};

/// Montants de pensions d'années diverses, dans leur ordre : un lot par année. Après un
/// échec, les montants des personnes en échec sont indéterminés.
[[nodiscard]] BatchResult montants_agirc_arrco(const ContexteRg& ctx, std::span<const PensionDatee> pensions,
                                               std::vector<MontantsAgircArrco>& montants);

}  // namespace microsim::legislation
