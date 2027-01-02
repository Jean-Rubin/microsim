#pragma once

// Droits de quelques personnes, arrêtés à une date : ce que lirait une liquidation prenant effet ce
// jour-là. Les années passées sont recopiées ; celle de la date est acquise jusqu'à elle, avec les
// épisodes d'avant le départ. Usages : liquidation provisoire d'une retraite progressive (progressive.hpp), et recherche de
// la date du taux plein, pour le coefficient de solidarité de l'Agirc-Arrco (coefficient_temporaire.hpp), et droits
// futurs du module ValeurOption (engine/departure.cpp) : à la date du 1er janvier de t + 1, l'année t est
// entière, la situation en cours se prolonge, et les faits obtenus servent à arrêter l'année suivante.

#include "microsim/legislation/droits_propres.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/population/enums.hpp"
#include "microsim/table/group_index.hpp"
#include "microsim/types.hpp"

#include <optional>
#include <span>
#include <vector>

namespace microsim::legislation {

struct PersonneDatee {
    PersonId person;
    Date date;
};

class DroitsArretes {
public:
    /// `demandes` : personnes distinctes, à une date de l'année `t` ou au 1er janvier suivant. `faits` doit survivre à l'objet, et
    /// donner toutes les lignes de ces personnes. Le coût suit l'étendue de leurs identifiants.
    DroitsArretes(const ContexteRg& ctx, const FaitsDroitsPropres& faits, Year t,
                  std::span<const PersonneDatee> demandes);
    DroitsArretes(const DroitsArretes&) = delete;
    DroitsArretes& operator=(const DroitsArretes&) = delete;

    /// Faits de `demandes`, à lire comme ceux de la population. Ceux d'une personne en échec n'ont pas de sens.
    [[nodiscard]] const FaitsDroitsPropres& faits() const noexcept { return *arretes_; }
    [[nodiscard]] bool en_echec(PersonId p) const noexcept { return en_echec_[p.value() - premiere_.value()] != 0; }
    [[nodiscard]] const std::vector<EchecLiquidation>& echecs() const noexcept { return echecs_; }
    /// Points de RAFP acquis dans l'année `t`, jusqu'à la date.
    [[nodiscard]] CentiPoints points_rafp(PersonId p) const noexcept {
        const std::span<const DroitsFpId> lignes = (*lignes_de_)[p];
        return lignes.empty() ? CentiPoints{0} : rafp_[lignes.back().value()];
    }

private:
    // DroitsRg
    std::vector<PersonId> rg_person_;
    std::vector<Year> rg_annee_;
    std::vector<Cents> spc_;
    std::vector<Trimestres> cotises_;
    std::vector<Trimestres> assimiles_;
    std::vector<Trimestres> avpf_;
    // DroitsAgircArrco
    std::vector<PersonId> aa_person_;
    std::vector<Year> aa_annee_;
    std::vector<CentiPoints> tranche_1_;
    std::vector<CentiPoints> tranche_2_;
    // DroitsFp
    std::vector<PersonId> fp_person_;
    std::vector<Year> fp_annee_;
    std::vector<Cents> traitement_;
    std::vector<Jours> sedentaires_;
    std::vector<Jours> actifs_;
    std::vector<Trimestres> trimestres_;
    std::vector<Cents> traitement_temps_plein_;
    std::vector<CentiJours> liquidables_;
    std::vector<CentiPoints> rafp_;  ///< nuls pour les années recopiées (DroitsFpColumns)

    std::vector<EchecLiquidation> echecs_;
    PersonId premiere_{0};                 ///< de `demandes` ; les index ne couvrent que celles-ci
    std::vector<unsigned char> en_echec_;  ///< à partir de premiere_
    std::optional<GroupIndex<PersonId, DroitsRgId>> droits_de_;
    std::optional<GroupIndex<PersonId, DroitsAgircArrcoId>> points_de_;
    std::optional<GroupIndex<PersonId, DroitsFpId>> lignes_de_;
    std::optional<FaitsDroitsPropres> arretes_;

    void rg(PersonId p, Year y, Cents s, Trimestres c, Trimestres a, Trimestres avpf);
    void points(PersonId p, Year y, CentiPoints t1, CentiPoints t2);
    void services(PersonId p, Year y, const ServicesFp& s);
};

}  // namespace microsim::legislation
