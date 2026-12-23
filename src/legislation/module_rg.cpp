#include "microsim/legislation/module_rg.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/table/group_index.hpp"

#include <cstddef>
#include <optional>
#include <vector>

namespace microsim::legislation {

namespace {

using V = View<LegislationRg::access>;

void log_failure(V v, Year year, PersonId p, LegislationCall call, LegislationError e) {
    v.append<LegislationLog>(Field<legislation_log::Year>{year}, Field<legislation_log::Person>{p},
                             Field<legislation_log::Call>{call}, Field<legislation_log::Error>{e});
}

/// Journalise les échecs d'un lot et les marque dans `failed` (indexé par
/// personne). Un échec sans personne (lot entier) marque tout le lot.
template <class Lot>
void record(V v, Year year, LegislationCall call, const BatchResult& r, const Lot& lot,
            std::vector<unsigned char>& failed) {
    if (r) {
        return;
    }
    for (const LegislationFailure& f : r.error()) {
        if (f.person.is_valid() && f.person.value() < failed.size()) {
            failed[f.person.value()] = 1;
            log_failure(v, year, f.person, call, f.error);
        } else {
            for (std::size_t i = 0; i < lot.size(); ++i) {
                failed[lot.person(i).value()] = 1;
            }
            log_failure(v, year, f.person, call, f.error);
        }
    }
}

}  // namespace

void LegislationRg::run(View<access> v, const YearContext& yctx) const noexcept {
    const ContexteRg& ctx = *ctx_;
    const Year t = yctx.year;
    const Fenetre annee = annee_civile(t);
    const std::size_t n = v.read<persons::BirthDate>().size();
    std::vector<unsigned char> failed(n, 0);

    // 1. Acquisition de t.
    const auto ep_groups = GroupIndex<PersonId, EpisodeId>::from_keys(v.read<episodes::Person>(), n);
    const EpisodeColumns ep{v.read<episodes::Start>(), v.read<episodes::End>(), v.read<episodes::State>(),
                            v.read<episodes::Wage>()};
    std::vector<PersonId> departs;
    LotAcquisitionRg acq;
    acq.commencer(ctx, t);
    for (const PersonId p : v.rows<Persons>()) {
        const auto eps = episodes_depuis(ep, ep_groups[p], annee.debut);
        if (eps.empty() || ep.start[eps.front()] >= annee.fin) {
            continue;
        }
        const std::optional<Date> depart = date_de_depart(ep, eps);
        // La ligne existe dès qu'un jour de l'année est hors retraite (validate_droits),
        // même si l'arrêt du compte n'en retient aucun.
        if (bilan(ep, eps, annee).actif()) {
            acq.ajouter(p, bilan(ep, eps, fenetre_acquisition(t, depart)));
        }
        if (depart && year_of(*depart) == t) {
            departs.push_back(p);
        }
    }
    record(v, t, LegislationCall::Acquisition, acq.executer(ctx), acq, failed);
    for (std::size_t i = 0; i < acq.size(); ++i) {
        const PersonId p = acq.person(i);
        if (failed[p.value()] == 0) {
            v.append<DroitsRg>(Field<droits_rg::Person>{p}, Field<droits_rg::Year>{t},
                               Field<droits_rg::SalairePorteAuCompte>{acq.salaire_porte_au_compte(i)},
                               Field<droits_rg::TrimestresCotises>{acq.trimestres_cotises(i)},
                               Field<droits_rg::TrimestresAssimiles>{acq.trimestres_assimiles(i)});
        }
    }

    // 2. Liquidation des départs de t, sur toutes les lignes de droits (après l'ajout).
    if (!departs.empty()) {
        const auto dr_groups = GroupIndex<PersonId, DroitsRgId>::from_keys(v.read<droits_rg::Person>(), n);
        const DroitsRgColumns dr{v.read<droits_rg::Year>(), v.read<droits_rg::SalairePorteAuCompte>(),
                                 v.read<droits_rg::TrimestresCotises>(), v.read<droits_rg::TrimestresAssimiles>()};
        const auto birth = v.read<persons::BirthDate>();
        // Acquisition de t en échec : carrière incomplète, pas de liquidation.
        std::erase_if(departs, [&](PersonId p) { return failed[p.value()] != 0; });
        const FamillesRg familles{FamillesColumns{v.read<persons::Sex>(), birth, v.read<persons::DeathDate>(),
                                                   v.read<filiations::Parent>(), v.read<filiations::Child>(),
                                                   v.read<filiations::Upbringing>()}};
        LotEnfantsRg enfants;
        for (const PersonId p : departs) {
            enfants.ajouter(familles, p, ep.start[ep_groups[p].back()]);
        }
        record(v, t, LegislationCall::Liquidation, enfants.executer(ctx), enfants, failed);
        LotLiquidationRg liq;
        for (std::size_t i = 0; i < departs.size(); ++i) {
            const PersonId p = departs[i];
            if (failed[p.value()] != 0) {
                continue;
            }
            liq.ouvrir(p, birth[p], ep.start[ep_groups[p].back()], enfants.total(i));
            liq.carriere(dr, dr_groups[p]);
            liq.fermer();
        }
        record(v, t, LegislationCall::Liquidation, liq.executer(ctx), liq, failed);
        for (std::size_t i = 0; i < liq.size(); ++i) {
            const PersonId p = liq.person(i);
            if (failed[p.value()] != 0) {
                continue;
            }
            if (liq.statut(i) == StatutLiquidation::DroitNonOuvert) {
                log_failure(v, t, p, LegislationCall::Liquidation, LegislationError::DroitNonOuvert);
                continue;
            }
            const MontantsPensionRg m = liq.montants(i);
            v.append<Pensions>(Field<pensions::Person>{p}, Field<pensions::Regime>{Regime::Rg},
                               Field<pensions::Kind>{PensionKind::DroitPropre}, Field<pensions::Start>{liq.effet(i)},
                               Field<pensions::MonthlyAmount>{m.total}, Field<pensions::AmountAtStart>{m.total},
                               Field<pensions::BaseAmount>{m.base}, Field<pensions::SurcoteAmount>{m.surcote},
                               Field<pensions::BaseAmountTauxPlein>{m.base_taux_plein});
        }
    }

    // 3. Service au 1er janvier t+1.
    const auto pn_person = v.read<pensions::Person>();
    const auto pn_regime = v.read<pensions::Regime>();
    const auto pn_start = v.read<pensions::Start>();
    const auto death = v.read<persons::DeathDate>();
    auto amount = v.write<pensions::MonthlyAmount>();
    auto base = v.write<pensions::BaseAmount>();
    auto surcote = v.write<pensions::SurcoteAmount>();
    auto base_taux_plein = v.write<pensions::BaseAmountTauxPlein>();
    std::vector<PensionId> rows;
    LotServiceRg srv;
    for (const PensionId r : v.rows<Pensions>()) {
        const PersonId p = pn_person[r];
        if (pn_regime[r] == Regime::Rg && pn_start[r] < annee.fin && vivant_le(death[p], annee.fin)) {
            rows.push_back(r);
            srv.ajouter(p, MontantsPensionRg{amount[r], base[r], surcote[r], base_taux_plein[r]}, pn_start[r]);
        }
    }
    const Year suivante = t + std::chrono::years{1};
    std::vector<unsigned char> srv_failed(n, 0);
    record(v, t, LegislationCall::Service, srv.executer(ctx, suivante), srv, srv_failed);
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (srv_failed[srv.person(i).value()] == 0) {
            const MontantsPensionRg m = srv.montants(i);
            amount[rows[i]] = m.total;
            base[rows[i]] = m.base;
            surcote[rows[i]] = m.surcote;
            base_taux_plein[rows[i]] = m.base_taux_plein;
        }
    }
}

}  // namespace microsim::legislation
