#include "microsim/legislation/audit.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/agirc_arrco.hpp"
#include "microsim/legislation/reversion_rg.hpp"
#include "microsim/table/group_index.hpp"

#include <algorithm>
#include <cstddef>
#include <map>
#include <span>
#include <utility>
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

/// Points Agirc-Arrco : chaque ligne recalculée sur les épisodes, un lot par année.
void audit_points(const Population& pop, const ContexteRg& ctx, AuditScope scope, const EpisodeColumns& ep,
                  const GroupIndex<PersonId, EpisodeId>& ep_groups, std::vector<AuditFinding>& out) {
    using namespace droits_agirc_arrco;
    const auto& aa = pop.table<DroitsAgircArrco>();
    const auto person = aa.get<Person>();
    const auto year = aa.get<droits_agirc_arrco::Year>();
    std::map<microsim::Year, std::vector<DroitsAgircArrcoId>> par_annee;
    for (const DroitsAgircArrcoId r : aa.row_ids()) {
        if (!scope.year || *scope.year == year[r]) {
            par_annee[year[r]].push_back(r);
        }
    }
    LotAcquisitionAgircArrco lot;
    for (const auto& [y, rows] : par_annee) {
        lot.commencer(ctx, y);
        for (const DroitsAgircArrcoId r : rows) {
            const auto eps = ep_groups[person[r]];
            lot.ajouter(person[r], bilan(ep, eps, annee_civile(y)),
                        chomage_apres_emploi(ep, eps, Emploi::Prive, annee_civile(y)));
        }
        std::vector<unsigned char> failed(pop.size<Persons>(), 0);
        record(lot.executer(ctx), lot, y, failed, out);
        for (std::size_t i = 0; i < rows.size(); ++i) {
            const PointsAgircArrco lus{aa.get<PointsTranche1>()[rows[i]], aa.get<PointsTranche2>()[rows[i]]};
            if (failed[lot.person(i).value()] == 0 && lot.points(i) != lus) {
                out.push_back({AuditKind::DroitsAgircArrcoMismatch, lot.person(i), y});
            }
        }
    }
}

/// Pensions de droit propre de quelques personnes, recalculées puis revalorisées année
/// par année.
class DroitsPropresRecalcules {
public:
    DroitsPropresRecalcules(const Population& pop, std::span<const unsigned char> personnes) : pop_{pop} {
        for (const PensionId r : pop.table<Pensions>().row_ids()) {
            if (pop.get<pensions::Regime>()[r] == Regime::Rg &&
                pop.get<pensions::Kind>()[r] == PensionKind::DroitPropre &&
                personnes[pop.get<pensions::Person>()[r].value()] != 0) {
                rows_.push_back(r);
            }
        }
    }

    [[nodiscard]] BatchResult liquider(const ContexteRg& ctx, const DroitsRgColumns& dr,
                                       const GroupIndex<PersonId, DroitsRgId>& dr_groups, const FamillesRg& familles) {
        LotEnfantsRg enfants;
        for (const PensionId r : rows_) {
            enfants.ajouter(familles, person(r), start(r));
        }
        if (BatchResult e = enfants.executer(ctx); !e) {
            return e;
        }
        LotLiquidationRg liq;
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            const PersonId p = person(rows_[i]);
            liq.ouvrir(p, pop_.get<persons::BirthDate>()[p], start(rows_[i]), enfants.total(i));
            liq.carriere(dr, dr_groups[p]);
            liq.fermer();
        }
        if (BatchResult e = liq.executer(ctx); !e) {
            return e;
        }
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            montants_.push_back(liq.montants(i));
        }
        return {};
    }

    [[nodiscard]] Year premiere_annee(Year defaut) const {
        for (const PensionId r : rows_) {
            defaut = std::min(defaut, year_of(start(r)));
        }
        return defaut;
    }

    /// Pensions prises jusqu'à la fin de t, aux montants de t.
    [[nodiscard]] PensionsPropresRg de(Year t) const {
        PensionsPropresRg propres{pop_.size<Persons>()};
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            if (year_of(start(rows_[i])) <= t) {
                propres.ajouter(person(rows_[i]), PensionPropreRg{start(rows_[i]), montants_[i]});
            }
        }
        return propres;
    }

    /// Revalorisation au 1er janvier de t.
    [[nodiscard]] BatchResult revaloriser(const ContexteRg& ctx, Year t) {
        const Date jan1 = first_day_of(t);
        LotServiceRg srv;
        std::vector<std::size_t> idx;
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            const PersonId p = person(rows_[i]);
            if (start(rows_[i]) < jan1 && vivant_le(pop_.get<persons::DeathDate>()[p], jan1)) {
                srv.ajouter(p, montants_[i], start(rows_[i]));
                idx.push_back(i);
            }
        }
        BatchResult e = srv.executer(ctx, t);
        for (std::size_t k = 0; k < idx.size(); ++k) {
            montants_[idx[k]] = srv.montants(k);
        }
        return e;
    }

private:
    [[nodiscard]] PersonId person(PensionId r) const { return pop_.get<pensions::Person>()[r]; }
    [[nodiscard]] Date start(PensionId r) const { return pop_.get<pensions::Start>()[r]; }

    const Population& pop_;
    std::vector<PensionId> rows_;
    std::vector<MontantsPensionRg> montants_;
};

/// Rejoue les droits à réversion depuis le premier décès et les compare aux tables.
void audit_reversions(const Population& pop, const ContexteRg& ctx, AuditScope scope, const EpisodeColumns& ep,
                      const GroupIndex<PersonId, EpisodeId>& ep_groups, const DroitsRgColumns& dr,
                      const GroupIndex<PersonId, DroitsRgId>& dr_groups, const FamillesRg& familles,
                      std::vector<AuditFinding>& out) {
    using std::chrono::years;
    const std::size_t n = pop.size<Persons>();
    const Year fin = pop.first_unsimulated_year();
    const auto death = pop.get<persons::DeathDate>();
    const UnionsColumns unions{pop.get<unions::PartnerA>(), pop.get<unions::PartnerB>(), pop.get<unions::Start>(),
                               pop.get<unions::End>(), pop.get<unions::MarriageDate>()};
    const auto unions_de = group_by<unions::PartnerA, unions::PartnerB>(pop.table<Unions>(), n);

    // Bénéficiaires contrôlés : tous, ou ceux qui ont perdu un conjoint dans l'année ; et
    // les personnes dont la pension compte : eux, leurs partenaires et leurs défunts.
    std::vector<unsigned char> retenus(n, 0);
    std::vector<unsigned char> lies(n, 0);
    for (const UnionId u : pop.table<Unions>().row_ids()) {
        for (const auto& [x, defunt] : {std::pair{unions.a[u], unions.b[u]}, std::pair{unions.b[u], unions.a[u]}}) {
            if (unions.marriage[u] && death[defunt] && (!scope.year || year_of(*death[defunt]) == *scope.year)) {
                retenus[x.value()] = 1;
            }
        }
    }
    const auto controle = [&](PersonId p) { return !scope.year || retenus[p.value()] != 0; };
    Year premiere = fin;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (retenus[p.value()] == 0) {
            continue;
        }
        lies[p.value()] = 1;
        for (const UnionId u : unions_de[p]) {
            const PersonId x = unions.a[u] == p ? unions.b[u] : unions.a[u];
            lies[x.value()] = 1;
            if (unions.marriage[u] && death[x]) {
                premiere = std::min(premiere, year_of(*death[x]));
            }
        }
    }

    const FaitsReversion faits{.birth = pop.get<persons::BirthDate>(),
                               .death = death,
                               .unions = unions,
                               .unions_de = unions_de,
                               .ep = ep,
                               .episodes_de = ep_groups,
                               .dr = dr,
                               .droits_de = dr_groups,
                               .familles = familles};
    const auto echec = [&](const std::vector<LegislationFailure>& failures, Year t) {
        for (const LegislationFailure& f : failures) {
            out.push_back({AuditKind::Echec, f.person, t});
        }
    };
    DroitsPropresRecalcules propres{pop, lies};
    if (const BatchResult r = propres.liquider(ctx, dr, dr_groups, familles); !r) {
        return echec(r.error(), fin);
    }
    std::vector<DossierReversion> dossiers;
    for (Year t = std::min(premiere, propres.premiere_annee(fin)); t < fin; t += years{1}) {
        if (t >= premiere) {
            const PensionsPropresRg de_t = propres.de(t);
            EchecsReversion e = ouvrir_dossiers(ctx, faits, de_t, t, retenus, dossiers);
            if (e.empty()) {
                e = avancer_dossiers(ctx, faits, de_t, t, dossiers);
            }
            if (!e.empty()) {
                return echec(e, t);
            }
        }
        if (const BatchResult r = propres.revaloriser(ctx, t + years{1}); !r) {
            return echec(r.error(), t);
        }
    }

    // Comparaison par (bénéficiaire, défunt).
    std::vector<std::pair<std::pair<PersonId, PersonId>, std::size_t>> index;
    index.reserve(dossiers.size());
    for (std::size_t k = 0; k < dossiers.size(); ++k) {
        index.push_back({{dossiers[k].beneficiaire, dossiers[k].defunt}, k});
    }
    std::ranges::sort(index);
    const auto dossier = [&](PersonId p, PersonId q) -> const DossierReversion* {
        const auto it = std::ranges::lower_bound(index, std::pair{p, q}, {}, [](const auto& x) { return x.first; });
        return it != index.end() && it->first == std::pair{p, q} ? &dossiers[it->second] : nullptr;
    };
    const auto signaler = [&](PersonId p, PersonId q) {
        out.push_back({AuditKind::ReversionMismatch, p, death[q] ? year_of(*death[q]) : fin});
    };
    std::vector<unsigned char> vus(dossiers.size(), 0);
    const auto& rv = pop.table<DroitsReversion>();
    for (const DroitsReversionId r : rv.row_ids()) {
        const PersonId p = rv.get<droits_reversion::Person>()[r];
        const PersonId q = rv.get<droits_reversion::Origin>()[r];
        if (!controle(p)) {
            continue;
        }
        const DossierReversion* d = dossier(p, q);
        if (d == nullptr || d->etat != rv.get<droits_reversion::Etat>()[r] ||
            d->date_effet != rv.get<droits_reversion::DateEffet>()[r] ||
            d->date_definitive != rv.get<droits_reversion::DateDefinitive>()[r] ||
            d->enfants_eus != rv.get<droits_reversion::EnfantsEus>()[r] ||
            d->duree_assurance != rv.get<droits_reversion::DureeAssurance>()[r] ||
            d->base != rv.get<droits_reversion::BaseAmount>()[r] ||
            d->surcote != rv.get<droits_reversion::SurcoteAmount>()[r] ||
            d->base_taux_plein != rv.get<droits_reversion::BaseAmountTauxPlein>()[r] ||
            d->montant_reduit != rv.get<droits_reversion::MontantReduit>()[r] ||
            d->servi_annee != rv.get<droits_reversion::ServiAnnee>()[r]) {
            signaler(p, q);
        }
        if (d != nullptr) {
            vus[static_cast<std::size_t>(d - dossiers.data())] = 1;
        }
    }
    std::vector<unsigned char> servis(dossiers.size(), 0);
    const auto& pn = pop.table<Pensions>();
    for (const PensionId r : pn.row_ids()) {
        const PersonId p = pn.get<pensions::Person>()[r];
        const PersonId q = pn.get<pensions::Origin>()[r];
        if (pn.get<pensions::Regime>()[r] != Regime::Rg || pn.get<pensions::Kind>()[r] != PensionKind::Reversion ||
            !controle(p)) {
            continue;
        }
        const DossierReversion* d = dossier(p, q);
        if (d == nullptr || d->date_effet != pn.get<pensions::Start>()[r] ||
            d->pension != pn.get<pensions::MonthlyAmount>()[r] ||
            d->pension_a_l_effet != pn.get<pensions::AmountAtStart>()[r] ||
            d->montant != pn.get<pensions::BaseAmount>()[r]) {
            signaler(p, q);
        }
        if (d != nullptr) {
            servis[static_cast<std::size_t>(d - dossiers.data())] = 1;
        }
    }
    for (std::size_t k = 0; k < dossiers.size(); ++k) {
        if (vus[k] == 0 || (dossiers[k].date_effet && servis[k] == 0)) {
            signaler(dossiers[k].beneficiaire, dossiers[k].defunt);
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

    const auto birth = pop.get<persons::BirthDate>();
    const auto death = pop.get<persons::DeathDate>();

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
            lots[k].ajouter(p, bilan(ep, ep_groups[p], fenetre_acquisition(y, cloture_du_compte(date_de_depart(ep, ep_groups[p]), death[p]))));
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

    audit_points(pop, ctx, scope, ep, ep_groups, out);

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

    // 3. Réversion.
    audit_reversions(pop, ctx, scope, ep, ep_groups, dr, dr_groups, familles, out);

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
