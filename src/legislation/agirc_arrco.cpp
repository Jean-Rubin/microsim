#include "microsim/legislation/agirc_arrco.hpp"

#include "microsim/macro/hypotheses.hpp"

#include "tranches.hpp"

#include <algorithm>
#include <numeric>
#include <utility>
#include <cstddef>
#include <span>

namespace microsim::legislation {

bool acquiert_agirc_arrco(const BilanAnnuel& b, const ChomageIndemnise& c) noexcept {
    return b.jours_en(EpisodeState::EmploymentPrivate) > Jours{0} || c.jours > Jours{0};
}

EntreeAcquisitionAgircArrco entree_acquisition_agirc_arrco(const BilanAnnuel& b, const ChomageIndemnise& c,
                                                           double indice_salaire) noexcept {
    return EntreeAcquisitionAgircArrco{macro::en_euros_courants(b.salaire_de(Emploi::Prive), indice_salaire),
                                       b.jours_en(EpisodeState::EmploymentPrivate),
                                       macro::en_euros_courants(c.salaire_reference, indice_salaire), c.jours};
}

void LotAcquisitionAgircArrco::commencer(const ContexteRg& ctx, Year annee) {
    annee_ = annee;
    couvert_ = ctx.indices->couvre(annee);
    indice_salaire_ = couvert_ ? ctx.indices->salaire(annee) : 1.0;
    person_.clear();
    salaire_.clear();
    jours_emploi_.clear();
    reference_.clear();
    jours_chomage_.clear();
}

void LotAcquisitionAgircArrco::ajouter(PersonId p, const BilanAnnuel& b, const ChomageIndemnise& c) {
    const EntreeAcquisitionAgircArrco e = entree_acquisition_agirc_arrco(b, c, indice_salaire_);
    person_.push_back(p);
    salaire_.push_back(e.salaire_annuel);
    jours_emploi_.push_back(e.jours_emploi);
    reference_.push_back(e.salaire_reference_chomage);
    jours_chomage_.push_back(e.jours_chomage_indemnise);
}

BatchResult LotAcquisitionAgircArrco::executer(const ContexteRg& ctx) {
    const std::size_t n = person_.size();
    tranche_1_.assign(n, CentiPoints{0});
    tranche_2_.assign(n, CentiPoints{0});
    if (n == 0) {
        return {};
    }
    if (!couvert_) {
        return echec_du_lot(person_, LegislationError::MissingBareme);
    }
    const AcquisitionAgircArrcoIn in{person_, salaire_, jours_emploi_, reference_, jours_chomage_};
    const std::span<CentiPoints> t1{tranche_1_};
    const std::span<CentiPoints> t2{tranche_2_};
    return par_tranches(n, kTrancheCatala, [&](std::size_t debut, std::size_t fin) {
        const std::size_t m = fin - debut;
        return ctx.backend.acquisition_agirc_arrco(
            annee_,
            AcquisitionAgircArrcoIn{in.person.subspan(debut, m), in.salaire_annuel.subspan(debut, m),
                                    in.jours_emploi.subspan(debut, m), in.salaire_reference_chomage.subspan(debut, m),
                                    in.jours_chomage_indemnise.subspan(debut, m)},
            AcquisitionAgircArrcoOut{t1.subspan(debut, m), t2.subspan(debut, m)});
    });
}

PointsAcquis points_acquis(const DroitsAgircArrcoColumns& cols, std::span<const DroitsAgircArrcoId> rows) noexcept {
    PointsAcquis points;
    for (const DroitsAgircArrcoId r : rows) {
        points.ajouter(cols.annee[r], cols.tranche_1[r], cols.tranche_2[r]);
    }
    return points;
}

void LotLiquidationAgircArrco::clear() noexcept {
    person_.clear();
    naissance_.clear();
    effet_.clear();
    points_.clear();
    decote_.clear();
    enfants_.clear();
    nature_.clear();
}

void LotLiquidationAgircArrco::ajouter(PersonId p, Date naissance, Date effet, const PointsAcquis& points,
                                       Trimestres decote, NombreEnfants enfants_eus, NatureLiquidation nature) {
    person_.push_back(p);
    naissance_.push_back(naissance);
    effet_.push_back(effet);
    points_.push_back(points);
    decote_.push_back(decote);
    enfants_.push_back(enfants_eus);
    nature_.push_back(nature);
}

BatchResult LotLiquidationAgircArrco::executer(const ContexteRg& ctx) {
    const std::size_t n = person_.size();
    total_.assign(n, CentiPoints{0});
    coefficient_.assign(n, Taux{0});
    majoration_.assign(n, CentiPoints{0});
    pension_.assign(n, Cents{0});
    base_.assign(n, Cents{0});
    base_taux_plein_.assign(n, Cents{0});
    if (n == 0) {
        return {};
    }
    const LiquidationAgircArrcoIn in{person_, naissance_, effet_, points_, decote_, enfants_, nature_};
    const LiquidationAgircArrcoOut out{total_, coefficient_, majoration_, pension_, base_, base_taux_plein_};
    return par_tranches(n, kTrancheCatala, [&](std::size_t debut, std::size_t fin) {
        const std::size_t m = fin - debut;
        return ctx.backend.liquidation_agirc_arrco(
            LiquidationAgircArrcoIn{in.person.subspan(debut, m), in.date_naissance.subspan(debut, m),
                                    in.date_effet.subspan(debut, m), in.points.subspan(debut, m),
                                    in.trimestres_decote.subspan(debut, m), in.nombre_enfants_eus.subspan(debut, m),
                                    in.nature.subspan(debut, m)},
            LiquidationAgircArrcoOut{out.points_total.subspan(debut, m), out.coefficient_anticipation.subspan(debut, m),
                                     out.points_majoration.subspan(debut, m), out.pension_mensuelle.subspan(debut, m),
                                     out.pension_sans_majoration.subspan(debut, m),
                                     out.pension_sans_majoration_ni_minoration.subspan(debut, m)});
    });
}

CoefficientDeLAnnee CoefficientTemporaireAcquis::en(Year annee) const noexcept {
    if (neutre()) {
        return {};
    }
    // Premier mois et mois qui suit le dernier, comptés depuis janvier.
    const auto rang = [annee](Date d) {
        const std::chrono::year_month_day ymd{d};
        return std::clamp(ymd.year() / ymd.month() - annee / std::chrono::January, std::chrono::months{0},
                          std::chrono::months{12});
    };
    return {.valeur = valeur, .appliques = rang(fin) - rang(debut), .servis = std::chrono::months{12} - rang(debut)};
}

void LotServiceAgircArrco::clear() noexcept {
    person_.clear();
    points_.clear();
    coefficient_.clear();
    majoration_.clear();
    temporaire_.clear();
}

void LotServiceAgircArrco::ajouter(PersonId p, const PensionAgircArrco& pension) {
    person_.push_back(p);
    points_.push_back(pension.points);
    coefficient_.push_back(pension.coefficient);
    majoration_.push_back(pension.majoration);
    if (!pension.temporaire.neutre()) {
        temporaire_.resize(person_.size());
        temporaire_.back() = pension.temporaire;
    }
}

BatchResult LotServiceAgircArrco::executer(const ContexteRg& ctx, Year annee) {
    const std::size_t n = person_.size();
    total_.assign(n, Cents{0});
    base_.assign(n, Cents{0});
    base_taux_plein_.assign(n, Cents{0});
    if (n == 0) {
        return {};
    }
    std::vector<CoefficientDeLAnnee> temporaire(temporaire_.empty() ? 0 : n);
    for (std::size_t i = 0; i < temporaire_.size(); ++i) {
        temporaire[i] = temporaire_[i].en(annee);
    }
    const ServiceAgircArrcoIn in{person_, points_, coefficient_, majoration_, temporaire};
    const std::span<Cents> total{total_};
    const std::span<Cents> base{base_};
    const std::span<Cents> base_taux_plein{base_taux_plein_};
    return par_tranches(n, kTrancheCatala, [&](std::size_t debut, std::size_t fin) {
        const std::size_t m = fin - debut;
        return ctx.backend.service_agirc_arrco(
            annee,
            ServiceAgircArrcoIn{in.person.subspan(debut, m), in.points.subspan(debut, m),
                                in.coefficient_anticipation.subspan(debut, m), in.points_majoration.subspan(debut, m),
                                in.temporaire.empty() ? in.temporaire : in.temporaire.subspan(debut, m)},
            ServiceAgircArrcoOut{total.subspan(debut, m), base.subspan(debut, m), base_taux_plein.subspan(debut, m)});
    });
}

BatchResult montants_agirc_arrco(const ContexteRg& ctx, std::span<const PensionDatee> pensions,
                                 std::vector<MontantsAgircArrco>& montants) {
    montants.assign(pensions.size(), MontantsAgircArrco{});
    std::vector<std::size_t> rangs(pensions.size());
    std::iota(rangs.begin(), rangs.end(), std::size_t{0});
    std::ranges::stable_sort(rangs, {}, [&](std::size_t i) { return pensions[i].annee; });
    std::vector<LegislationFailure> echecs;
    LotServiceAgircArrco lot;
    for (std::size_t debut = 0; debut < rangs.size();) {
        const Year annee = pensions[rangs[debut]].annee;
        std::size_t fin = debut;
        lot.clear();
        for (; fin < rangs.size() && pensions[rangs[fin]].annee == annee; ++fin) {
            lot.ajouter(pensions[rangs[fin]].person, pensions[rangs[fin]].pension);
        }
        if (const BatchResult r = lot.executer(ctx, annee); !r) {
            echecs.insert(echecs.end(), r.error().begin(), r.error().end());
        }
        for (std::size_t k = debut; k < fin; ++k) {
            montants[rangs[k]] = lot.montants(k - debut);
        }
        debut = fin;
    }
    if (!echecs.empty()) {
        return std::unexpected(std::move(echecs));
    }
    return {};
}

}  // namespace microsim::legislation
