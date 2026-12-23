#pragma once

// Agirc-Arrco (J3, tâche 5) : couche d'adaptation et lot de l'acquisition des points,
// partagés par le module LegislationRg (étape e), le rejeu à T0 et l'audit.
//
// Du constat du moteur (bilan annuel, chômage indemnisé) aux entrées de
// AcquisitionPoints (legislation/agirc_arrco/aa_acquisition.catala_fr) :
//   - seul l'emploi privé donne des points ; l'emploi public n'en donne pas, bien
//     qu'il valide encore au régime général (EAD-016) ;
//   - le salaire est transmis sans plafond : c'est la règle qui le répartit entre les
//     tranches, d'après les jours d'emploi de l'année ;
//   - le chômage indemnisé compte s'il suit un emploi privé, sur le salaire de cet
//     emploi (EAD-031) ;
//   - les euros de l'année de base deviennent des euros courants (EAD-015).
//
// L'année du départ compte jusqu'à la veille de la date d'effet, et celle du décès
// jusqu'au décès : l'arrêt du compte au trimestre civil (R. 351-1 CSS,
// arret_du_compte) est une règle du seul régime général. Le bilan de l'année civile
// suffit donc, puisqu'un épisode d'emploi s'arrête à ces dates.

#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/types.hpp"

#include <cstddef>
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

/// Points d'une année, par tranche (colonnes de DroitsAgircArrco).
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

}  // namespace microsim::legislation
