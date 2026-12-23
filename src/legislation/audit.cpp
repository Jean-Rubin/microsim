#include "microsim/legislation/audit.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/table/group_index.hpp"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace microsim::legislation {

namespace {

/// Marque les échecs d'un lot (indexé par personne) et les signale.
template <class Lot>
void record(const BatchResult& r, const Lot& lot, Year year, std::vector<unsigned char>& failed,
            std::vector<AuditFinding>& out) {
    if (r) {
        return;
    }
    for (const LegislationFailure& f : r.error()) {
        if (f.person.is_valid() && f.person.value() < failed.size()) {
            failed[f.person.value()] = 1;
            out.push_back({AuditKind::Echec, f.person, year});
        } else {
            for (std::size_t i = 0; i < lot.size(); ++i) {
                failed[lot.person(i).value()] = 1;
                out.push_back({AuditKind::Echec, lot.person(i), year});
            }
        }
    }
}

}  // namespace

std::vector<AuditFinding> audit_legislation(const Population& pop, const ContexteRg& ctx, AuditScope scope) {
    std::vector<AuditFinding> out;
    const std::size_t n = pop.size<Persons>();
    const Year as_of_year = pop.first_unsimulated_year();
    const auto in_scope = [&](Year y) { return !scope.year || *scope.year == y; };

    const auto ep_groups = group_by<episodes::Person>(pop.table<Episodes>(), n);
    const EpisodeColumns ep{pop.get<episodes::Start>(), pop.get<episodes::End>(), pop.get<episodes::State>(),
                            pop.get<episodes::Wage>()};
    const auto dr_groups = group_by<droits_rg::Person>(pop.table<DroitsRg>(), n);
    const DroitsRgColumns dr{pop.get<droits_rg::Year>(), pop.get<droits_rg::SalairePorteAuCompte>(),
                             pop.get<droits_rg::TrimestresCotises>(), pop.get<droits_rg::TrimestresAssimiles>()};

    // 1. Droits : un lot par année, rempli personne par personne.
    Year first = as_of_year;
    for (const Year y : dr.annee) {
        first = std::min(first, y);
    }
    const auto n_years = static_cast<std::size_t>(static_cast<int>(as_of_year) - static_cast<int>(first) + 1);
    std::vector<LotAcquisitionRg> lots(n_years);
    std::vector<std::vector<DroitsRgId>> rows_of_lot(n_years);
    for (std::size_t k = 0; k < n_years; ++k) {
        lots[k].commencer(ctx, first + std::chrono::years{static_cast<int>(k)});
    }
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        for (const DroitsRgId r : dr_groups[p]) {
            const Year y = dr.annee[r];
            if (!in_scope(y) || y < first || y > as_of_year) {
                continue;
            }
            const auto k = static_cast<std::size_t>(static_cast<int>(y) - static_cast<int>(first));
            lots[k].ajouter(p, bilan(ep, ep_groups[p], fenetre_acquisition(y, date_de_depart(ep, ep_groups[p]))));
            rows_of_lot[k].push_back(r);
        }
    }
    for (std::size_t k = 0; k < n_years; ++k) {
        LotAcquisitionRg& lot = lots[k];
        if (lot.size() == 0) {
            continue;
        }
        std::vector<unsigned char> failed(n, 0);
        record(lot.executer(ctx), lot, lot.annee(), failed, out);
        for (std::size_t i = 0; i < lot.size(); ++i) {
            const DroitsRgId r = rows_of_lot[k][i];
            if (failed[lot.person(i).value()] == 0 &&
                (lot.salaire_porte_au_compte(i) != dr.salaire_porte_au_compte[r] ||
                 lot.trimestres_cotises(i) != dr.trimestres_cotises[r] ||
                 lot.trimestres_assimiles(i) != dr.trimestres_assimiles[r])) {
                out.push_back({AuditKind::DroitsRgMismatch, lot.person(i), lot.annee()});
            }
        }
    }

    // 2. Pensions : liquidation à la date d'effet, puis revalorisations.
    const auto pn_person = pop.get<pensions::Person>();
    const auto pn_regime = pop.get<pensions::Regime>();
    const auto pn_kind = pop.get<pensions::Kind>();
    const auto pn_start = pop.get<pensions::Start>();
    const auto pn_amount = pop.get<pensions::MonthlyAmount>();
    const auto pn_base = pop.get<pensions::BaseAmount>();
    const auto pn_surcote = pop.get<pensions::SurcoteAmount>();
    const auto pn_base_taux_plein = pop.get<pensions::BaseAmountTauxPlein>();
    const auto pn_amount_at_start = pop.get<pensions::AmountAtStart>();
    const auto birth = pop.get<persons::BirthDate>();
    const auto death = pop.get<persons::DeathDate>();
    std::vector<PensionId> pensions;
    std::vector<unsigned char> failed(n, 0);
    const FamillesRg familles{FamillesColumns{pop.get<persons::Sex>(), birth, death, pop.get<filiations::Parent>(),
                                               pop.get<filiations::Child>(), pop.get<filiations::Upbringing>()}};
    LotEnfantsRg enfants;
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pn_regime[r] != Regime::Rg || pn_kind[r] != PensionKind::DroitPropre || !in_scope(year_of(pn_start[r]))) {
            continue;
        }
        pensions.push_back(r);
        enfants.ajouter(familles, pn_person[r], pn_start[r]);
    }
    record(enfants.executer(ctx), enfants, as_of_year, failed, out);
    LotLiquidationRg liq;
    for (std::size_t i = 0; i < pensions.size(); ++i) {
        const PensionId r = pensions[i];
        const PersonId p = pn_person[r];
        liq.ouvrir(p, birth[p], pn_start[r], enfants.total(i));
        liq.carriere(dr, dr_groups[p]);
        liq.fermer();
    }
    record(liq.executer(ctx), liq, as_of_year, failed, out);
    std::vector<MontantsPensionRg> amount(pensions.size());
    for (std::size_t i = 0; i < pensions.size(); ++i) {
        amount[i] = liq.montants(i);
        const PersonId p = liq.person(i);
        if (failed[p.value()] == 0 && liq.statut(i) == StatutLiquidation::DroitNonOuvert) {
            out.push_back({AuditKind::LiquidationRefusee, p, year_of(liq.effet(i))});
            failed[p.value()] = 1;
        }
        if (failed[p.value()] == 0 && amount[i].total != pn_amount_at_start[pensions[i]]) {
            out.push_back({AuditKind::PensionAtStartMismatch, p, year_of(liq.effet(i))});
        }
    }
    Year earliest = as_of_year;
    for (const PensionId r : pensions) {
        earliest = std::min(earliest, year_of(pn_start[r]));
    }
    LotServiceRg srv;
    std::vector<std::size_t> idx;
    for (Year t = earliest + std::chrono::years{1}; t <= as_of_year; t += std::chrono::years{1}) {
        const Date jan1 = first_day_of(t);
        srv.clear();
        idx.clear();
        for (std::size_t i = 0; i < pensions.size(); ++i) {
            const PensionId r = pensions[i];
            const PersonId p = pn_person[r];
            if (failed[p.value()] == 0 && pn_start[r] < jan1 && vivant_le(death[p], jan1)) {
                srv.ajouter(p, amount[i], pn_start[r]);
                idx.push_back(i);
            }
        }
        record(srv.executer(ctx, t), srv, t, failed, out);
        for (std::size_t k = 0; k < idx.size(); ++k) {
            amount[idx[k]] = srv.montants(k);
        }
    }
    for (std::size_t i = 0; i < pensions.size(); ++i) {
        const PensionId r = pensions[i];
        const PersonId p = pn_person[r];
        if (failed[p.value()] != 0) {
            continue;
        }
        const MontantsPensionRg& m = amount[i];
        if (m.total != pn_amount[r]) {
            out.push_back({AuditKind::PensionMismatch, p, year_of(pn_start[r])});
        }
        if (m.base != pn_base[r] || m.surcote != pn_surcote[r] || m.base_taux_plein != pn_base_taux_plein[r]) {
            out.push_back({AuditKind::PensionComponentsMismatch, p, year_of(pn_start[r])});
        }
    }

    std::ranges::sort(out, [](const AuditFinding& a, const AuditFinding& b) {
        if (a.person != b.person) {
            return a.person < b.person;
        }
        if (a.kind != b.kind) {
            return a.kind < b.kind;
        }
        return a.year < b.year;
    });
    out.erase(std::ranges::unique(out).begin(), out.end());
    return out;
}

}  // namespace microsim::legislation
