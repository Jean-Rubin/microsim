#include "microsim/legislation/rafp.hpp"

#include "microsim/calendar.hpp"
#include "microsim/legislation/ouverture.hpp"

#include "tranches.hpp"

#include <algorithm>
#include <chrono>
#include <utility>

namespace microsim::legislation {

BatchResult dater_rafp(const ContexteRg& ctx, ColumnView<const Date, PersonId> birth,
                       ColumnView<const std::optional<Date>, PersonId> death, std::span<const AttenteRafp> attente,
                       Year t, std::vector<std::optional<Date>>& effet) {
    effet.assign(attente.size(), std::nullopt);
    // Mois par mois : une réforme datée peut relever l'âge en cours d'année, après l'avoir
    // laissé atteindre.
    std::vector<std::size_t> restent;
    for (std::size_t i = 0; i < attente.size(); ++i) {
        restent.push_back(i);
    }
    LotOuverture lot;
    std::vector<std::size_t> essayes;
    for (unsigned m = 1; m <= 12 && !restent.empty(); ++m) {
        const Date d = std::chrono::sys_days{t / std::chrono::month{m} / std::chrono::day{1}};
        lot.clear();
        essayes.clear();
        for (const std::size_t i : restent) {
            const PersonId p = attente[i].person;
            if (attente[i].admission <= d && (!death[p] || *death[p] > d)) {
                lot.ajouter(p, birth[p], d);
                essayes.push_back(i);
            }
        }
        if (BatchResult r = lot.executer(ctx); !r) {
            return r;
        }
        for (std::size_t k = 0; k < essayes.size(); ++k) {
            if (lot.atteint(k)) {
                effet[essayes[k]] = d;
            }
        }
        std::erase_if(restent, [&](std::size_t i) {
            const std::optional<Date>& deces = death[attente[i].person];
            return effet[i].has_value() || (deces && *deces <= d);
        });
    }
    return {};
}

void LotLiquidationRafp::clear() noexcept {
    person_.clear();
    naissance_.clear();
    admission_.clear();
    effet_.clear();
    points_.clear();
}

void LotLiquidationRafp::ajouter(PersonId p, Date naissance, Date admission, Date effet, CentiPoints points) {
    person_.push_back(p);
    naissance_.push_back(naissance);
    admission_.push_back(admission);
    effet_.push_back(effet);
    points_.push_back(points);
}

BatchResult LotLiquidationRafp::executer(const ContexteRg& ctx) {
    const std::size_t n = person_.size();
    statut_.assign(n, StatutLiquidation::DroitNonOuvert);
    ouverture_.assign(n, Date{});
    majoration_.assign(n, Taux{0});
    rente_.assign(n, Cents{0});
    capital_.assign(n, Cents{0});
    if (n == 0) {
        return {};
    }
    BatchResult r = ctx.backend.liquidation_rafp(
        LiquidationRafpIn{person_, naissance_, admission_, effet_, points_},
        LiquidationRafpOut{statut_, ouverture_, majoration_, rente_, capital_});
    std::vector<LegislationFailure> refus = r ? std::vector<LegislationFailure>{} : std::move(r.error());
    if (std::ranges::any_of(refus, [](const LegislationFailure& f) { return !f.person.is_valid(); })) {
        return std::unexpected(std::move(refus));  // le lot entier
    }
    for (std::size_t i = 0; i < n; ++i) {
        if (statut_[i] == StatutLiquidation::DroitNonOuvert &&
            !std::ranges::contains(refus, person_[i], &LegislationFailure::person)) {
            refus.push_back({person_[i], LegislationError::DroitNonOuvert});
        }
    }
    return refus.empty() ? BatchResult{} : std::unexpected(std::move(refus));
}

std::vector<CentiPoints> totaliser_points_rafp(ColumnView<const PersonId, DroitsFpId> person,
                                               ColumnView<const CentiPoints, DroitsFpId> points, std::size_t n) {
    std::vector<CentiPoints> total(n, CentiPoints{0});
    for (std::size_t i = 0; i < person.size(); ++i) {
        const DroitsFpId r{static_cast<DroitsFpId::rep>(i)};
        total[person[r].value()] += points[r];
    }
    return total;
}

OuverturesRafp ouvrir_rafp(const ContexteRg& ctx, ColumnView<const Date, PersonId> birth,
                           ColumnView<const std::optional<Date>, PersonId> death, std::vector<AttenteRafp> attente,
                           std::span<const CentiPoints> points, Year t) {
    OuverturesRafp out;
    std::erase_if(attente, [&](const AttenteRafp& a) { return points[a.person.value()] == CentiPoints{0}; });
    std::vector<std::optional<Date>> effet;
    if (BatchResult r = dater_rafp(ctx, birth, death, attente, t, effet); !r) {
        out.echecs = std::move(r.error());
        return out;
    }
    LotLiquidationRafp lot;
    for (std::size_t i = 0; i < attente.size(); ++i) {
        if (effet[i]) {
            const PersonId p = attente[i].person;
            lot.ajouter(p, birth[p], attente[i].admission, *effet[i], points[p.value()]);
        }
    }
    if (BatchResult r = lot.executer(ctx); !r) {
        out.echecs = std::move(r.error());
    }
    // Un échec sans personne vaut pour tout le lot.
    const bool tout_echoue =
        std::ranges::any_of(out.echecs, [](const LegislationFailure& f) { return !f.person.is_valid(); });
    for (std::size_t i = 0; i < lot.size(); ++i) {
        if (tout_echoue || std::ranges::contains(out.echecs, lot.person(i), &LegislationFailure::person)) {
            continue;
        }
        out.ouvertes.push_back({lot.person(i), lot.effet(i), lot.prestation(i)});
    }
    return out;
}

void LotServiceRafp::clear() noexcept {
    person_.clear();
    points_.clear();
    majoration_.clear();
}

void LotServiceRafp::ajouter(PersonId p, CentiPoints points, Taux majoration) {
    person_.push_back(p);
    points_.push_back(points);
    majoration_.push_back(majoration);
}

BatchResult LotServiceRafp::executer(const ContexteRg& ctx, Year annee) {
    rente_.assign(person_.size(), Cents{0});
    if (person_.empty()) {
        return {};
    }
    return ctx.backend.service_rafp(annee, ServiceRafpIn{person_, points_, majoration_}, ServiceRafpOut{rente_});
}

}  // namespace microsim::legislation
