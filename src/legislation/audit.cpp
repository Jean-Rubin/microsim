#include "microsim/legislation/audit.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/agirc_arrco.hpp"
#include "microsim/legislation/aspa.hpp"
#include "microsim/legislation/avpf.hpp"
#include "microsim/legislation/carriere_effective.hpp"
#include "microsim/legislation/cumul.hpp"
#include "microsim/legislation/debut_activite.hpp"
#include "microsim/legislation/droits_propres.hpp"
#include "microsim/legislation/fonction_publique.hpp"
#include "microsim/legislation/nouvelle_pension.hpp"
#include "microsim/legislation/progressive.hpp"
#include "microsim/legislation/rafp.hpp"
#include "microsim/legislation/reversion_agirc_arrco.hpp"
#include "microsim/legislation/reversion_publique.hpp"
#include "microsim/legislation/reversion_rg.hpp"
#include "microsim/table/group_index.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <map>
#include <optional>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

namespace microsim::legislation {

namespace {

/// Pension Agirc-Arrco de la ligne r.
PensionAgircArrco pension_lue(const Population& pop, PensionId r) {
    return {pop.get<pensions::Points>()[r],
            pop.get<pensions::Coefficient>()[r],
            pop.get<pensions::PointsMajoration>()[r],
            {.valeur = pop.get<pensions::CoefficientTemporaire>()[r],
             .debut = pop.get<pensions::Start>()[r],
             .fin = pop.get<pensions::FinCoefficientTemporaire>()[r]}};
}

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
    const auto depart = pop.get<persons::DateDepart>();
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
            const Fenetre carriere = avant_le_depart(annee_civile(y), depart[person[r]]);
            lot.ajouter(person[r], bilan(ep, eps, carriere), chomage_apres_emploi(ep, eps, Emploi::Prive, carriere));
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

/// Services publics : chaque ligne recalculée sur les épisodes et le versant de la personne,
/// un lot par année.
void audit_services_fp(const Population& pop, const ContexteRg& ctx, AuditScope scope, const EpisodeColumns& ep,
                       const GroupIndex<PersonId, EpisodeId>& ep_groups, std::vector<AuditFinding>& out) {
    const auto& fp = pop.table<DroitsFp>();
    const auto person = fp.get<droits_fp::Person>();
    const auto year = fp.get<droits_fp::Year>();
    const auto versant = pop.get<persons::Versant>();
    const auto depart = pop.get<persons::DateDepart>();
    std::map<Year, std::vector<DroitsFpId>> par_annee;
    for (const DroitsFpId r : fp.row_ids()) {
        if (scope.year && *scope.year != year[r]) {
            continue;
        }
        if (versant[person[r]]) {
            par_annee[year[r]].push_back(r);
        } else {
            out.push_back({AuditKind::DroitsFpMismatch, person[r], year[r]});
        }
    }
    LotAcquisitionFp lot;
    for (const auto& [y, rows] : par_annee) {
        lot.commencer(ctx, y);
        for (const DroitsFpId r : rows) {
            const PersonId p = person[r];
            lot.ajouter(p, *versant[p], part_des_primes(ctx, ep, p, *versant[p]),
                        bilan(ep, ep_groups[p], avant_le_depart(annee_civile(y), depart[p])));
        }
        std::vector<unsigned char> failed(pop.size<Persons>(), 0);
        record(lot.executer(ctx), lot, y, failed, out);
        for (std::size_t i = 0; i < rows.size(); ++i) {
            const ServicesFp lus{fp.get<droits_fp::Traitement>()[rows[i]],
                                 fp.get<droits_fp::JoursSedentaires>()[rows[i]],
                                 fp.get<droits_fp::JoursActifs>()[rows[i]],
                                 fp.get<droits_fp::Trimestres>()[rows[i]],
                                 fp.get<droits_fp::PointsRafp>()[rows[i]],
                                 fp.get<droits_fp::TraitementTempsPlein>()[rows[i]],
                                 fp.get<droits_fp::JoursLiquidables>()[rows[i]]};
            if (failed[lot.person(i).value()] == 0 && lot.services(i) != lus) {
                out.push_back({AuditKind::DroitsFpMismatch, lot.person(i), y});
            }
        }
    }
}

/// Débuts d'activité, recalculés sur les droits de toute la génération.
void audit_debuts_activite(const Population& pop, const ContexteRg& ctx, AuditScope scope, const FaitsDroitsPropres& faits,
                           std::vector<AuditFinding>& out) {
    const auto debut = pop.get<persons::DebutActivite>();
    LotDebutActivite lot;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const Year annee = annee_du_debut_d_activite(faits.birth[p]);
        if (scope.year && annee != *scope.year) {
            continue;
        }
        if (annee < pop.first_unsimulated_year()) {
            lot.ajouter(p, faits.birth[p], faits.dr, faits.droits_de[p], faits.publics.fp, faits.publics.lignes_de[p]);
        } else if (debut[p]) {
            out.push_back({AuditKind::DebutActiviteMismatch, p, annee});
        }
    }
    std::vector<unsigned char> failed(pop.size<Persons>(), 0);
    record(lot.executer(ctx), lot, scope.year.value_or(pop.first_unsimulated_year()), failed, out);
    for (std::size_t i = 0; i < lot.size(); ++i) {
        const PersonId p = lot.person(i);
        if (failed[p.value()] == 0 && lot.debut(i) != debut[p]) {
            out.push_back({AuditKind::DebutActiviteMismatch, p, annee_du_debut_d_activite(faits.birth[p])});
        }
    }
}

/// Pensions Agirc-Arrco de droit propre, comparées aux liquidations recalculées des mêmes
/// personnes. Le montant en cours est celui de la dernière année où le titulaire était
/// vivant au 1er janvier, sans passer par les années intermédiaires.
void audit_pensions_agirc_arrco(const Population& pop, const ContexteRg& ctx, AuditScope scope,
                                std::span<const PensionsLiquidees> liquidations, std::vector<AuditFinding>& out) {
    const auto& pn = pop.table<Pensions>();
    const auto death = pop.get<persons::DeathDate>();
    const Year as_of_year = pop.first_unsimulated_year();
    const auto signaler = [&](PersonId p, Date effet) {
        out.push_back({AuditKind::PensionAgircArrcoMismatch, p, year_of(effet)});
    };
    std::vector<PensionId> ligne_de(pop.size<Persons>(), PensionId::invalid());
    for (const PensionId r : pn.row_ids()) {
        if (pn.get<pensions::Regime>()[r] == Regime::AgircArrco &&
            pn.get<pensions::Kind>()[r] == PensionKind::DroitPropre &&
            (!scope.year || year_of(pn.get<pensions::Start>()[r]) == *scope.year)) {
            ligne_de[pn.get<pensions::Person>()[r].value()] = r;
        }
    }
    const auto lus_de = [&](PensionId r) {
        return MontantsAgircArrco{pn.get<pensions::MonthlyAmount>()[r], pn.get<pensions::BaseAmount>()[r],
                                  pn.get<pensions::BaseAmountTauxPlein>()[r]};
    };
    std::map<Year, std::vector<std::pair<PensionId, PensionAgircArrco>>> par_annee;
    for (const PensionsLiquidees& x : liquidations) {
        const PensionId r = std::exchange(ligne_de[x.person.value()], PensionId::invalid());
        if (!x.valide) {
            continue;
        }
        if (r.is_valid() != x.agirc_arrco.has_value()) {
            signaler(x.person, x.effet_rg.value_or(*x.effet_public));
            continue;
        }
        if (!r.is_valid()) {
            continue;
        }
        const Date effet = *x.effet_rg;  // une pension Agirc-Arrco recalculée suit le régime général
        const PensionAgircArrco lue = pension_lue(pop, r);
        if (lue != x.agirc_arrco->pension || pn.get<pensions::Start>()[r] != effet ||
            pn.get<pensions::AmountAtStart>()[r] != x.agirc_arrco->montants.total) {
            signaler(x.person, effet);
        }
        const auto& d = death[x.person];
        const Year derniere = d ? std::min(as_of_year, year_of(*d)) : as_of_year;
        if (derniere > year_of(effet)) {
            par_annee[derniere].emplace_back(r, x.agirc_arrco->pension);
        } else if (lus_de(r) != x.agirc_arrco->montants) {
            signaler(x.person, effet);  // l'année d'effet, avant 2019, a ses propres montants
        }
    }
    // Pension sans liquidation correspondante au régime général.
    for (const PensionId r : ligne_de) {
        if (r.is_valid()) {
            signaler(pn.get<pensions::Person>()[r], pn.get<pensions::Start>()[r]);
        }
    }
    LotServiceAgircArrco lot;
    for (const auto& [annee, lignes] : par_annee) {
        lot.clear();
        for (const auto& [r, pension] : lignes) {
            lot.ajouter(pn.get<pensions::Person>()[r], pension);
        }
        std::vector<unsigned char> failed(pop.size<Persons>(), 0);
        record(lot.executer(ctx, annee), lot, annee, failed, out);
        for (std::size_t i = 0; i < lignes.size(); ++i) {
            const PensionId r = lignes[i].first;
            if (failed[lot.person(i).value()] == 0 && lot.montants(i) != lus_de(r)) {
                signaler(lot.person(i), pn.get<pensions::Start>()[r]);
            }
        }
    }
}

/// Prestations de la RAFP, recalculées depuis les départs et les points, année par année. Avec
/// une portée d'un an, qui a déjà la sienne avant cette année n'est pas repris.
void audit_rafp(const Population& pop, const ContexteRg& ctx, AuditScope scope, std::vector<AuditFinding>& out) {
    using std::chrono::years;
    const std::size_t n = pop.size<Persons>();
    const Year fin = pop.first_unsimulated_year();
    const auto birth = pop.get<persons::BirthDate>();
    const auto death = pop.get<persons::DeathDate>();
    const auto& pn = pop.table<Pensions>();
    const auto start = pn.get<pensions::Start>();
    const auto signaler = [&](PersonId p, Date effet) {
        out.push_back({AuditKind::PensionRafpMismatch, p, year_of(effet)});
    };
    // Lignes de la portée, par personne ; une seconde ligne de la même personne est en trop.
    std::vector<PensionId> ligne_de(n, PensionId::invalid());
    std::vector<unsigned char> anterieure(n, 0);
    for (const PensionId r : pn.row_ids()) {
        const PersonId p = pn.get<pensions::Person>()[r];
        if (pn.get<pensions::Regime>()[r] != Regime::Rafp || pn.get<pensions::Kind>()[r] != PensionKind::DroitPropre) {
            continue;
        }
        if (scope.year && year_of(start[r]) != *scope.year) {
            anterieure[p.value()] |= static_cast<unsigned char>(year_of(start[r]) < *scope.year);
        } else if (ligne_de[p.value()].is_valid()) {
            signaler(p, start[r]);
        } else {
            ligne_de[p.value()] = r;
        }
    }

    const std::vector<CentiPoints> points =
        totaliser_points_rafp(pop.get<droits_fp::Person>(), pop.get<droits_fp::PointsRafp>(), n);
    std::vector<AttenteRafp> partis;
    Year premiere = fin;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const std::optional<Date> depart = pop.get<persons::DateDepart>()[p];
        if (depart && points[p.value()] != CentiPoints{0} && anterieure[p.value()] == 0) {
            partis.push_back({.person = p, .admission = *depart});
            premiere = std::min(premiere, year_of(*depart));
        }
    }
    Year derniere = fin - years{1};
    if (scope.year) {
        premiere = *scope.year;
        derniere = *scope.year;
    }

    std::map<Year, std::vector<std::pair<PensionId, PrestationRafp>>> rentes;  // par dernière année servie
    std::vector<unsigned char> ouverte(n, 0);
    for (Year t = premiere; t <= derniere; t += years{1}) {
        std::vector<AttenteRafp> attente;
        std::ranges::copy_if(partis, std::back_inserter(attente), [&](const AttenteRafp& a) {
            return ouverte[a.person.value()] == 0 && year_of(a.admission) <= t;
        });
        const OuverturesRafp r = ouvrir_rafp(ctx, birth, death, std::move(attente), points, t);
        for (const LegislationFailure& f : r.echecs) {
            out.push_back({AuditKind::Echec, f.person, t});
        }
        for (const OuvertureRafp& x : r.ouvertes) {
            ouverte[x.person.value()] = 1;
            const PensionId q = std::exchange(ligne_de[x.person.value()], PensionId::invalid());
            if (!q.is_valid()) {
                signaler(x.person, x.effet);
                continue;
            }
            const PrestationRafp lue{pn.get<pensions::Points>()[q], pn.get<pensions::Coefficient>()[q],
                                     pn.get<pensions::AmountAtStart>()[q], pn.get<pensions::Capital>()[q]};
            if (start[q] != x.effet || lue != x.prestation) {
                signaler(x.person, x.effet);
            }
            if (x.prestation.capital == Cents{0}) {
                const std::optional<Date>& d = death[x.person];
                const Year servie = d ? std::min(fin, year_of(*d)) : fin;
                rentes[std::max(servie, year_of(x.effet))].emplace_back(q, x.prestation);
            }
        }
    }
    // Lignes qu'aucune ouverture n'explique.
    for (const PensionId r : ligne_de) {
        if (r.is_valid()) {
            signaler(pn.get<pensions::Person>()[r], start[r]);
        }
    }
    LotServiceRafp lot;
    for (const auto& [annee, lignes] : rentes) {
        lot.clear();
        for (const auto& [q, x] : lignes) {
            lot.ajouter(pn.get<pensions::Person>()[q], x.points, x.majoration);
        }
        std::vector<unsigned char> failed(n, 0);
        record(lot.executer(ctx, annee), lot, annee, failed, out);
        for (std::size_t i = 0; i < lignes.size(); ++i) {
            const PensionId q = lignes[i].first;
            if (failed[lot.person(i).value()] == 0 && (pn.get<pensions::MonthlyAmount>()[q] != lot.rente(i) ||
                                                       pn.get<pensions::BaseAmount>()[q] != lot.rente(i) ||
                                                       pn.get<pensions::BaseAmountTauxPlein>()[q] != lot.rente(i))) {
                signaler(lot.person(i), start[q]);
            }
        }
    }
}

/// Retraite progressive recalculée, à ses montants d'effet puis à ceux d'une année donnée.
struct ProgressiveRecalculee {
    PeriodeProgressive periode;
    PensionsLiquidees pensions;
    Cents plancher;  ///< de la pension complète du régime général
};

/// Liquidations provisoires de ces périodes, une année d'effet à la fois. Une période en échec est
/// signalée et absente du résultat.
std::vector<ProgressiveRecalculee> liquider_periodes(const ContexteRg& ctx,
                                                     const FaitsDroitsPropres& faits,
                                                     std::span<const PeriodeProgressive> periodes,
                                                     std::vector<AuditFinding>& out) {
    std::map<Year, std::vector<PeriodeProgressive>> par_annee;
    for (const PeriodeProgressive& x : periodes) {
        par_annee[year_of(x.effet)].push_back(x);
    }
    std::vector<ProgressiveRecalculee> resultat;
    for (const auto& [t, de_t] : par_annee) {
        const ResultatLiquidations r =
            liquider_progressives(ctx, faits, t, de_t);
        for (const EchecLiquidation& e : r.echecs) {
            out.push_back({e.echec.error == LegislationError::DroitNonOuvert ? AuditKind::LiquidationRefusee : AuditKind::Echec,
                           e.echec.person, t});
        }
        std::size_t i = 0;
        for (const PensionsLiquidees& x : r.pensions) {
            while (de_t[i].person != x.person) {  // celles dont l'acquisition a échoué
                ++i;
            }
            if (x.valide) {
                resultat.push_back({de_t[i], x, x.rg_sans_majoration});
            }
        }
    }
    return resultat;
}

/// Montants entiers et plancher de l'année t, à partir de ceux de t - 1.
void revaloriser_progressive(const ContexteRg& ctx, Year t, ProgressiveRecalculee& x, std::vector<unsigned char>& failed,
                             std::vector<AuditFinding>& out) {
    const PersonId p = x.periode.person;
    PensionsLiquidees& m = x.pensions;
    LotServiceRg annuites;
    annuites.ajouter(p, montant_seul(x.plancher), x.periode.effet);
    annuites.ajouter(p, montant_seul(m.rg.total), x.periode.effet);
    annuites.ajouter(p, montant_seul(m.publique ? m.publique->montants.total : Cents{0}), x.periode.effet);
    record(annuites.executer(ctx, t), annuites, t, failed, out);
    x.plancher = annuites.montants(0).total;
    m.rg.total = annuites.montants(1).total;
    if (m.publique) {
        m.publique->montants.total = annuites.montants(2).total;
    }
    if (m.agirc_arrco) {
        LotServiceAgircArrco points;
        points.ajouter(p, m.agirc_arrco->pension);
        record(points.executer(ctx, t), points, t, failed, out);
        m.agirc_arrco->montants = points.montants(0);
    }
}

/// Fraction servie dans chaque régime, aux montants entiers de `x`.
FractionsServies fractions_servies(const ContexteRg& ctx, Year t, const ProgressiveRecalculee& x,
                                   std::vector<unsigned char>& failed, std::vector<AuditFinding>& out) {
    const PersonId p = x.periode.person;
    const PensionsLiquidees& m = x.pensions;
    LotFractionProgressive lot;
    lot.ajouter(p, m.publique ? m.publique->montants.total : Cents{0}, x.periode.quotite);
    lot.ajouter(p, m.rg.total, x.periode.quotite);
    lot.ajouter(p, m.agirc_arrco ? m.agirc_arrco->montants.total : Cents{0}, x.periode.quotite);
    record(lot.executer(ctx), lot, t, failed, out);
    return {.publique = lot.servi(0), .rg = lot.servi(1), .agirc_arrco = lot.servi(2)};
}

/// Plancher de chaque pension complète du régime général qui suit une retraite progressive, mené à
/// l'année de son effet.
void planchers_progressifs(const Population& pop, const ContexteRg& ctx, const FaitsDroitsPropres& faits,
                           std::vector<DepartEnRetraite>& departs, std::vector<AuditFinding>& out) {
    using std::chrono::years;
    std::vector<PeriodeProgressive> periodes;
    std::vector<std::optional<std::size_t>> rang(pop.size<Persons>());  // dans `departs`
    for (std::size_t i = 0; i < departs.size(); ++i) {
        const PersonId p = departs[i].person;
        if (!departs[i].effet_rg) {
            continue;
        }
        if (const std::optional<PeriodeProgressive> x =
                periode_progressive(faits.publics.ep, p, faits.publics.episodes_de[p], faits.publics.depart[p])) {
            periodes.push_back(*x);
            rang[p.value()] = i;
        }
    }
    LotServiceRg srv;
    std::vector<unsigned char> failed(pop.size<Persons>(), 0);
    for (const ProgressiveRecalculee& x : liquider_periodes(ctx, faits, periodes, out)) {
        if (!x.pensions.effet_rg) {
            continue;  // jamais au régime général : aucun plancher
        }
        DepartEnRetraite& d = departs[*rang[x.periode.person.value()]];
        Cents plancher = x.plancher;
        for (Year t = year_of(x.periode.effet) + years{1}; plancher > Cents{0} && t <= year_of(*d.effet_rg); t += years{1}) {
            srv.clear();
            srv.ajouter(x.periode.person, montant_seul(plancher), x.periode.effet);
            record(srv.executer(ctx, t), srv, t, failed, out);
            plancher = srv.montants(0).total;
        }
        d.plancher_rg = plancher;
    }
}

/// Retraites progressives, comparées à toutes les lignes de ce type. Avec une portée d'un an : celles
/// qui ont commencé cette année-là.
void audit_progressives(const Population& pop, const ContexteRg& ctx, AuditScope scope, const FaitsDroitsPropres& faits,
                        std::span<const std::optional<Date>> effet_rg, std::vector<AuditFinding>& out) {
    using std::chrono::years;
    const Year fin = pop.first_unsimulated_year();
    const auto death = pop.get<persons::DeathDate>();
    const auto in_scope = [&](Date d) { return year_of(d) < fin && (!scope.year || *scope.year == year_of(d)); };
    const auto signaler = [&](PersonId p, Date effet) {
        out.push_back({AuditKind::PensionProgressiveMismatch, p, year_of(effet)});
    };
    std::vector<PeriodeProgressive> periodes;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const std::optional<PeriodeProgressive> x =
            periode_progressive(faits.publics.ep, p, faits.publics.episodes_de[p], faits.publics.depart[p]);
        if (x && in_scope(x->effet)) {
            periodes.push_back(*x);
        }
    }
    // Lignes de la portée, par personne ; celles d'une personne sans période sont en trop.
    std::map<PersonId, std::vector<PensionId>> lignes;
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Kind>()[r] == PensionKind::Progressive && in_scope(pop.get<pensions::Start>()[r])) {
            lignes[pop.get<pensions::Person>()[r]].push_back(r);
        }
    }
    for (const PeriodeProgressive& x : periodes) {
        lignes.try_emplace(x.person);  // sans ligne : à signaler plus bas
    }
    std::vector<ProgressiveRecalculee> recalculees = liquider_periodes(ctx, faits, periodes, out);

    // Montants de la dernière année servie : l'entier, puis la fraction.
    std::vector<unsigned char> failed(pop.size<Persons>(), 0);
    for (ProgressiveRecalculee& x : recalculees) {
        const PersonId p = x.periode.person;
        const std::optional<Date> f = fin_de_la_fraction(x.periode, death[p]);
        PensionsLiquidees& m = x.pensions;
        for (Year t = year_of(x.periode.effet) + years{1}; t <= fin && vivant_le(death[p], first_day_of(t)); t += years{1}) {
            revaloriser_progressive(ctx, t, x, failed, out);
        }
        if (effet_rg[p.value()]) {
            x.plancher = Cents{0};  // la pension complète l'a lu, il ne sert plus
        }
        const FractionsServies a_l_effet = *m.servies;
        const FractionsServies derniere = fractions_servies(ctx, fin, x, failed, out);

        struct Attendue {
            bool due;
            Cents entier;
            Cents a_l_effet;
            Cents fraction;
            Cents plancher;
            PensionAgircArrco points;
        };
        const auto attendue = [&](Regime r) -> Attendue {
            const PensionAgircArrco sans{CentiPoints{0}, Taux{0}, CentiPoints{0}};
            switch (r) {
                case Regime::Rg:
                    return {m.effet_rg.has_value(), m.rg.total, a_l_effet.rg, derniere.rg, x.plancher, sans};
                case Regime::AgircArrco:
                    return {m.agirc_arrco.has_value(), m.agirc_arrco ? m.agirc_arrco->montants.total : Cents{0},
                            a_l_effet.agirc_arrco, derniere.agirc_arrco, Cents{0}, m.agirc_arrco ? m.agirc_arrco->pension : sans};
                case Regime::Sre:
                case Regime::Cnracl:
                    return {m.publique && m.publique->regime == r, m.publique ? m.publique->montants.total : Cents{0},
                            a_l_effet.publique, derniere.publique, Cents{0}, sans};
                case Regime::Rafp: break;
            }
            return {false, Cents{0}, Cents{0}, Cents{0}, Cents{0}, sans};
        };
        int trouvees = 0;
        bool juste = true;
        for (const PensionId r : lignes.at(p)) {
            const Attendue a = attendue(pop.get<pensions::Regime>()[r]);
            const Cents servie = f ? Cents{0} : a.fraction;
            const PensionAgircArrco lue = pension_lue(pop, r);
            juste = juste && a.due && pop.get<pensions::Start>()[r] == x.periode.effet && pop.get<pensions::End>()[r] == f &&
                    pop.get<pensions::AmountAtStart>()[r] == a.a_l_effet && pop.get<pensions::MonthlyAmount>()[r] == servie &&
                    pop.get<pensions::BaseAmount>()[r] == servie && pop.get<pensions::BaseAmountTauxPlein>()[r] == servie &&
                    pop.get<pensions::MontantEntier>()[r] == (f ? Cents{0} : a.entier) &&
                    pop.get<pensions::Plancher>()[r] == a.plancher && lue == a.points;
            ++trouvees;
        }
        const int dues = (m.publique ? 1 : 0) + (m.effet_rg ? 1 : 0) + (m.agirc_arrco ? 1 : 0);
        if (!juste || trouvees != dues) {
            signaler(p, x.periode.effet);
        }
        lignes.erase(p);
    }
    for (const PeriodeProgressive& x : periodes) {
        lignes.erase(x.person);  // échec déjà signalé
    }
    for (const auto& [p, en_trop] : lignes) {
        signaler(p, pop.get<pensions::Start>()[en_trop.front()]);
    }
}

/// Pensions publiques et rentes RAFP déjà servies quand la pension du régime général prend
/// effet : le minimum contributif les compte dans son plafond. Elles sont recalculées aux dates
/// de leurs lignes, contrôlées à part, puis menées à l'année de cet effet. Une pension publique
/// demandée pour la même année par le départ lui-même n'est pas reprise. Puis le plancher que
/// laisse une retraite progressive.
void pensions_deja_servies(const Population& pop, const ContexteRg& ctx, const FaitsDroitsPropres& faits,
                           std::vector<DepartEnRetraite>& departs, std::vector<AuditFinding>& out) {
    using std::chrono::years;
    planchers_progressifs(pop, ctx, faits, departs, out);
    const std::size_t n = pop.size<Persons>();
    const auto start = pop.get<pensions::Start>();
    std::vector<PensionId> publique_de(n, PensionId::invalid());
    std::vector<PensionId> rafp_de(n, PensionId::invalid());
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Kind>()[r] == PensionKind::DroitPropre) {
            const std::size_t p = pop.get<pensions::Person>()[r].value();
            const Regime regime = pop.get<pensions::Regime>()[r];
            if (is_public_base(regime)) {
                publique_de[p] = r;
            } else if (regime == Regime::Rafp) {
                rafp_de[p] = r;
            }
        }
    }

    std::vector<std::size_t> rangs;  // dans `departs`
    std::vector<DepartEnRetraite> publiques;
    std::vector<PensionId> lignes_publiques;
    std::map<Year, std::vector<std::size_t>> rentes;  // par année de l'effet au régime général
    for (std::size_t i = 0; i < departs.size(); ++i) {
        const DepartEnRetraite& d = departs[i];
        if (!d.effet_rg) {
            continue;
        }
        const Year annee = year_of(*d.effet_rg);
        const PensionId q = publique_de[d.person.value()];
        const bool demandee = d.effet_public && year_of(*d.effet_public) == annee;
        if (q.is_valid() && !demandee && start[q] <= *d.effet_rg) {
            rangs.push_back(i);
            publiques.push_back({.person = d.person, .effet_public = start[q], .effet_rg = std::nullopt});
            lignes_publiques.push_back(q);
        }
        if (const PensionId r = rafp_de[d.person.value()]; r.is_valid() && start[r] <= *d.effet_rg &&
                                                           pop.get<pensions::Capital>()[r] == Cents{0}) {
            rentes[annee].push_back(i);
        }
    }

    ResultatLiquidations liquidees = liquider_droits_propres(ctx, faits, publiques);
    for (const EchecLiquidation& e : liquidees.echecs) {
        out.push_back({AuditKind::Echec, e.echec.person, pop.first_unsimulated_year()});
    }
    Year premiere = pop.first_unsimulated_year();
    for (const DepartEnRetraite& d : publiques) {
        premiere = std::min(premiere, year_of(*d.effet_public));
    }
    LotServiceRg srv;
    std::vector<std::size_t> idx;
    for (Year t = premiere + years{1}; t <= pop.first_unsimulated_year(); t += years{1}) {
        srv.clear();
        idx.clear();
        for (std::size_t k = 0; k < publiques.size(); ++k) {
            const PensionsLiquidees& x = liquidees.pensions[k];
            if (x.valide && *x.effet_public < first_day_of(t) && t <= year_of(*departs[rangs[k]].effet_rg)) {
                srv.ajouter(x.person, x.publique->montants, *x.effet_public,
                            pop.get<pensions::TotalEn2019>()[lignes_publiques[k]],
                            SerieRevalorisation::FonctionPublique);
                idx.push_back(k);
            }
        }
        std::vector<unsigned char> failed(n, 0);
        record(srv.executer(ctx, t), srv, t, failed, out);
        for (std::size_t j = 0; j < idx.size(); ++j) {
            liquidees.pensions[idx[j]].publique->montants = srv.montants(j);
        }
    }
    for (std::size_t k = 0; k < publiques.size(); ++k) {
        if (liquidees.pensions[k].valide) {
            departs[rangs[k]].publique_servie = liquidees.pensions[k].publique->montants;
        }
    }

    LotServiceRafp rafp;
    for (const auto& [annee, lignes] : rentes) {
        rafp.clear();
        for (const std::size_t i : lignes) {
            const PensionId r = rafp_de[departs[i].person.value()];
            rafp.ajouter(departs[i].person, pop.get<pensions::Points>()[r], pop.get<pensions::Coefficient>()[r]);
        }
        std::vector<unsigned char> failed(n, 0);
        record(rafp.executer(ctx, annee), rafp, annee, failed, out);
        for (std::size_t j = 0; j < lignes.size(); ++j) {
            departs[lignes[j]].rente_rafp = rafp.rente(j);
        }
    }
}

/// Pensions de droit propre de quelques personnes, tous régimes, recalculées puis revalorisées
/// année par année.
class DroitsPropresRecalcules {
public:
    DroitsPropresRecalcules(const Population& pop, std::span<const unsigned char> personnes) : pop_{pop} {
        for (const PensionId r : pop.table<Pensions>().row_ids()) {
            if (pop.get<pensions::Kind>()[r] != PensionKind::DroitPropre ||
                personnes[pop.get<pensions::Person>()[r].value()] == 0) {
                continue;
            }
            switch (pop.get<pensions::Regime>()[r]) {
                case Regime::Rg: rows_.push_back(r); break;
                case Regime::Sre:
                case Regime::Cnracl: publiques_.push_back(r); break;
                case Regime::Rafp: rafp_.push_back(r); break;
                case Regime::AgircArrco: break;  // liquidée avec celle du régime général
            }
        }
    }

    [[nodiscard]] std::vector<EchecLiquidation> liquider(const ContexteRg& ctx, const FaitsDroitsPropres& faits,
                                                         std::vector<AuditFinding>& out) {
        std::vector<DepartEnRetraite> departs;
        for (const PensionId r : rows_) {
            departs.push_back({.person = person(r), .effet_public = std::nullopt, .effet_rg = start(r)});
        }
        pensions_deja_servies(pop_, ctx, faits, departs, out);
        ResultatLiquidations liquidations = liquider_droits_propres(ctx, faits, departs);
        for (const PensionsLiquidees& x : liquidations.pensions) {
            montants_.push_back(x.rg);
            manquants_.push_back(x.rg_manquants);
            complementaires_.push_back(x.agirc_arrco.value_or(PensionAgircArrcoLiquidee{}));
        }
        // Pensions publiques, à la date de leurs lignes, que l'audit contrôle à part ; de même pour
        // les points et la majoration de la RAFP.
        departs.clear();
        for (const PensionId r : publiques_) {
            departs.push_back({.person = person(r), .effet_public = start(r), .effet_rg = std::nullopt});
        }
        const ResultatLiquidations publiques = liquider_droits_propres(ctx, faits, departs);
        for (const PensionsLiquidees& x : publiques.pensions) {
            montants_publics_.push_back(x.publique ? x.publique->montants : MontantsPensionRg{});
            manquants_publics_.push_back(x.publique ? x.publique->manquants : Trimestres{0});
        }
        liquidations.echecs.insert(liquidations.echecs.end(), publiques.echecs.begin(), publiques.echecs.end());
        return std::move(liquidations.echecs);
    }

    [[nodiscard]] Year premiere_annee(Year defaut) const {
        for (const PensionId r : rows_) {
            defaut = std::min(defaut, year_of(start(r)));
        }
        for (const PensionId r : publiques_) {
            defaut = std::min(defaut, year_of(start(r)));
        }
        return defaut;
    }

    /// Rentes de la RAFP de l'année t : points et majoration de chaque ligne, valeur du point de t.
    [[nodiscard]] BatchResult valoriser_rafp(const ContexteRg& ctx, Year t) {
        LotServiceRafp lot;
        std::vector<std::size_t> idx;
        for (std::size_t i = 0; i < rafp_.size(); ++i) {
            const PensionId r = rafp_[i];
            if (year_of(start(r)) <= t && pop_.get<pensions::Capital>()[r] == Cents{0}) {
                lot.ajouter(person(r), pop_.get<pensions::Points>()[r], pop_.get<pensions::Coefficient>()[r]);
                idx.push_back(i);
            }
        }
        rentes_.assign(rafp_.size(), Cents{0});
        if (BatchResult e = lot.executer(ctx, t); !e) {
            return e;
        }
        for (std::size_t k = 0; k < idx.size(); ++k) {
            rentes_[idx[k]] = lot.rente(k);
        }
        return {};
    }

    /// Pensions prises jusqu'à la fin de t, aux montants de t.
    [[nodiscard]] PensionsPropresRg de(Year t) const {
        PensionsPropresRg propres{pop_.size<Persons>()};
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            if (year_of(start(rows_[i])) <= t) {
                propres.ajouter(person(rows_[i]), PensionPropreRg{.effet = start(rows_[i]),
                                                                  .montants = montants_[i],
                                                                  .agirc_arrco = complementaires_[i].montants,
                                                                  .manquants = manquants_[i]});
            }
        }
        for (std::size_t i = 0; i < publiques_.size(); ++i) {
            if (year_of(start(publiques_[i])) <= t) {
                propres.ajouter_publique(person(publiques_[i]), {start(publiques_[i]), montants_publics_[i], manquants_publics_[i]});
            }
        }
        for (std::size_t i = 0; i < rafp_.size(); ++i) {
            if (year_of(start(rafp_[i])) <= t) {
                propres.ajouter_rafp(person(rafp_[i]), {start(rafp_[i]), rentes_[i]});
            }
        }
        return propres;
    }

    /// Revalorisation au 1er janvier de t.
    [[nodiscard]] BatchResult revaloriser(const ContexteRg& ctx, Year t) {
        const Date jan1 = first_day_of(t);
        LotServiceRg srv;
        LotServiceAgircArrco aa;
        std::vector<std::size_t> idx;
        std::vector<std::size_t> idx_aa;
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            const PersonId p = person(rows_[i]);
            if (start(rows_[i]) < jan1 && vivant_le(pop_.get<persons::DeathDate>()[p], jan1)) {
                if (t == kMajorationExceptionnelle + std::chrono::years{1}) {  // contrôlée à part
                    montants_[i] = majorer(montants_[i], pop_.get<pensions::MajorationExceptionnelle>()[rows_[i]]);
                }
                srv.ajouter(p, montants_[i], start(rows_[i]), pop_.get<pensions::TotalEn2019>()[rows_[i]]);
                idx.push_back(i);
                if (complementaires_[i].pension.points > CentiPoints{0}) {
                    aa.ajouter(p, complementaires_[i].pension);
                    idx_aa.push_back(i);
                }
            }
        }
        const std::size_t rg = idx.size();
        for (std::size_t i = 0; i < publiques_.size(); ++i) {
            const PersonId p = person(publiques_[i]);
            if (start(publiques_[i]) < jan1 && vivant_le(pop_.get<persons::DeathDate>()[p], jan1)) {
                srv.ajouter(p, montants_publics_[i], start(publiques_[i]),
                            pop_.get<pensions::TotalEn2019>()[publiques_[i]],
                            SerieRevalorisation::FonctionPublique);
                idx.push_back(i);
            }
        }
        if (BatchResult e = srv.executer(ctx, t); !e) {
            return e;
        }
        if (BatchResult e = aa.executer(ctx, t); !e) {
            return e;
        }
        for (std::size_t k = 0; k < idx.size(); ++k) {
            (k < rg ? montants_ : montants_publics_)[idx[k]] = srv.montants(k);
        }
        for (std::size_t k = 0; k < idx_aa.size(); ++k) {
            complementaires_[idx_aa[k]].montants = aa.montants(k);
        }
        return {};
    }

private:
    [[nodiscard]] PersonId person(PensionId r) const { return pop_.get<pensions::Person>()[r]; }
    [[nodiscard]] Date start(PensionId r) const { return pop_.get<pensions::Start>()[r]; }

    const Population& pop_;
    std::vector<PensionId> rows_;  ///< régime général
    std::vector<MontantsPensionRg> montants_;
    std::vector<Trimestres> manquants_;
    std::vector<PensionAgircArrcoLiquidee> complementaires_;  ///< sans point : pas de pension
    std::vector<PensionId> publiques_;
    std::vector<MontantsPensionRg> montants_publics_;
    std::vector<Trimestres> manquants_publics_;
    std::vector<PensionId> rafp_;
    std::vector<Cents> rentes_;  ///< nulles pour un capital
};

/// Fractions de retraite progressive de quelques personnes, recalculées année par année.
class FractionsRecalculees {
public:
    FractionsRecalculees(const Population& pop, const ContexteRg& ctx, const FaitsDroitsPropres& faits,
                         std::span<const unsigned char> personnes, std::vector<AuditFinding>& out)
        : death_{pop.get<persons::DeathDate>()}, failed_(personnes.size(), 0) {
        std::vector<PeriodeProgressive> periodes;
        for (const PersonId p : pop.table<Persons>().row_ids()) {
            if (personnes[p.value()] == 0) {
                continue;
            }
            const std::optional<PeriodeProgressive> x =
                periode_progressive(faits.publics.ep, p, faits.publics.episodes_de[p], faits.publics.depart[p]);
            if (x && x->effet < first_day_of(pop.first_unsimulated_year())) {
                periodes.push_back(*x);
            }
        }
        recalculees_ = liquider_periodes(ctx, faits, periodes, out);
    }

    /// Ajoute celles que les ressources de l'année t lisent. `t` avance d'un an à chaque appel, à
    /// partir d'une année quelconque.
    void verser(const ContexteRg& ctx, Year t, PensionsPropresRg& propres, std::vector<AuditFinding>& out) {
        for (ProgressiveRecalculee& x : recalculees_) {
            const PersonId p = x.periode.person;
            Year& annee = annees_.try_emplace(p, year_of(x.periode.effet)).first->second;
            if (annee > t) {
                continue;
            }
            const std::optional<Date> fin = fin_de_la_fraction(x.periode, death_[p]);
            for (; annee < t && (!fin || annee < year_of(*fin)); annee += std::chrono::years{1}) {
                revaloriser_progressive(ctx, annee + std::chrono::years{1}, x, failed_, out);
            }
            // Avant l'année où l'emploi finit, rien ne le dit encore.
            const std::optional<Date> connue = fin && *fin < first_day_of(t + std::chrono::years{1}) ? fin : std::nullopt;
            Cents servie{0};
            if (!connue || *connue > first_day_of(t)) {
                const FractionsServies f = fractions_servies(ctx, t, x, failed_, out);
                servie = f.publique + f.rg + f.agirc_arrco;
            }
            propres.ajouter_fraction(p, {x.periode.effet, connue, servie});
        }
    }

private:
    ColumnView<const std::optional<Date>, PersonId> death_;
    std::vector<ProgressiveRecalculee> recalculees_;
    std::map<PersonId, Year> annees_;  ///< de leurs montants
    std::vector<unsigned char> failed_;
};

/// Mois de suspension lus dans les lignes de ReductionsCumul, que audit_cumul contrôle à part.
class SuspensionsLues {
public:
    explicit SuspensionsLues(const Population& pop) {
        for (const ReductionCumulId r : pop.table<ReductionsCumul>().row_ids()) {
            if (const MoisCivils mois = pop.get<reductions_cumul::MoisSuspendus>()[r]; !mois.vide()) {
                mois_[{pop.get<reductions_cumul::Year>()[r], pop.get<reductions_cumul::Person>()[r]}] = mois;
            }
        }
    }
    [[nodiscard]] MoisCivils en(Year t, PersonId p) const {
        const auto it = mois_.find({t, p});
        return it != mois_.end() ? it->second : MoisCivils{};
    }
    void verser(Year t, PensionsPropresRg& propres) const {
        const Year avant = t - std::chrono::years{1};
        for (auto it = mois_.lower_bound({avant, PersonId{0}}); it != mois_.end() && it->first.first <= t; ++it) {
            const PersonId p = it->first.second;
            propres.suspendre(p, en(t, p), en(avant, p).contient(std::chrono::December));
        }
    }

private:
    std::map<std::pair<Year, PersonId>, MoisCivils> mois_;
};

[[nodiscard]] DroitsCumulColumns colonnes_cumul(const Population& pop) {
    return {pop.get<droits_cumul::Year>(), pop.get<droits_cumul::SalairePorteAuCompte>(),
            pop.get<droits_cumul::TrimestresCotises>(), pop.get<droits_cumul::Jours>(),
            pop.get<droits_cumul::Points>()};
}

/// Nouvelles pensions attendues d'après les lignes de DroitsCumul, que audit_cumul contrôle à
/// part : celles que l'emploi a fait servir, et celles que la réversion a liquidées fictivement.
class NouvellesPensionsRecalculees {
public:
    /// Pension du régime général ; ses montants suivent les revalorisations.
    struct Rg {
        PersonId person;
        Date effet;
        std::optional<Date> deces;  ///< liquidation fictive : jamais servie
        Cents a_l_effet;
        MontantsPensionRg montants;
    };
    struct AgircArrco {
        PersonId person;
        Date effet;
        CentiPoints points;
    };

    /// Aucun emploi fini, aucun droit : aucune pension. Rend un échec du backend.
    [[nodiscard]] BatchResult liquider(const Population& pop, const ContexteRg& ctx, const EpisodeColumns& ep,
                                       const GroupIndex<PersonId, EpisodeId>& ep_groups,
                                       const FaitsDroitsPropres& droits) {
        const std::size_t n = pop.size<Persons>();
        const Year fin = pop.first_unsimulated_year();
        const auto depart = pop.get<persons::DateDepart>();
        const auto cumul_de = group_by<droits_cumul::Person>(pop.table<DroitsCumul>(), n);
        const FaitsNouvellePension faits{.birth = droits.birth,
                                         .cumul = colonnes_cumul(pop),
                                         .cumul_de = cumul_de,
                                         .dr = droits.dr,
                                         .droits_de = droits.droits_de};
        std::vector<std::optional<Date>> premiere(n);
        for (const PensionId r : pop.table<Pensions>().row_ids()) {
            if (pop.get<pensions::Regime>()[r] == Regime::Rg &&
                pop.get<pensions::Kind>()[r] == PensionKind::DroitPropre) {
                premiere[pop.get<pensions::Person>()[r].value()] = pop.get<pensions::Start>()[r];
            }
        }
        std::vector<DemandeNouvellePension> demandes;
        for (const PersonId p : pop.table<Persons>().row_ids()) {
            if (cumul_de[p].empty() || !depart[p]) {
                continue;
            }
            const std::optional<EmploiDeCumul> e =
                emploi_de_cumul(ep, ep_groups[p], *depart[p], pop.get<droits_cumul::Debut>()[cumul_de[p].front()]);
            if (!e) {
                continue;  // les droits de cette ligne sont faux : audit_cumul le dit
            }
            const std::optional<Date> deces = pop.get<persons::DeathDate>()[p];
            const EffetsNouvellePension effets = effets_nouvelle_pension(*e, deces);
            if (effets.rg) {
                if (year_of(*effets.rg) < fin) {
                    demandes.push_back({p, *effets.rg, std::nullopt, premiere[p.value()]});
                }
            } else if (deces) {
                if (const std::optional<Date> x = effet_apres_deces(*deces, kPremiereNouvellePensionRg)) {
                    demandes.push_back({p, *x, deces, premiere[p.value()]});
                }
            }
            const CentiPoints points = points_de_cumul(faits.cumul, cumul_de[p]);
            if (effets.agirc_arrco && year_of(*effets.agirc_arrco) < fin && points > CentiPoints{0}) {
                agirc_arrco_.push_back({p, *effets.agirc_arrco, points});
            }
        }
        std::vector<NouvellePensionLiquidee> liquidees;
        if (BatchResult r = liquider_nouvelles_pensions(ctx, faits, demandes, liquidees); !r) {
            return r;
        }
        for (std::size_t i = 0; i < demandes.size(); ++i) {
            if (liquidees[i].trimestres > Trimestres{0}) {
                rg_.push_back({demandes[i].person, demandes[i].effet, demandes[i].deces, liquidees[i].pension,
                               montants_nouvelle_pension(liquidees[i].pension)});
            }
        }
        return {};
    }

    [[nodiscard]] std::span<const Rg> rg() const noexcept { return rg_; }
    [[nodiscard]] std::span<const AgircArrco> agirc_arrco() const noexcept { return agirc_arrco_; }

    [[nodiscard]] Year premiere_annee(Year defaut) const noexcept {
        for (const Rg& x : rg_) {
            defaut = std::min(defaut, year_of(x.effet));
        }
        return defaut;
    }

    /// Ajoute celles que la réversion de l'année t lit, à leurs montants de t.
    [[nodiscard]] BatchResult verser(const ContexteRg& ctx, Year t, PensionsPropresRg& propres) const {
        for (const Rg& x : rg_) {
            if (x.deces ? year_of(*x.deces) == t : year_of(x.effet) <= t) {
                propres.ajouter_nouvelle(x.person, {x.effet, x.montants.total});
            }
        }
        std::vector<PensionDatee> datees;
        std::vector<Date> effets;
        for (const AgircArrco& x : agirc_arrco_) {
            if (year_of(x.effet) <= t) {
                datees.push_back({x.person, t, nouvelle_pension_agirc_arrco(x.points)});
                effets.push_back(x.effet);
            }
        }
        std::vector<MontantsAgircArrco> montants;
        BatchResult r = montants_agirc_arrco(ctx, datees, montants);
        for (std::size_t i = 0; r && i < datees.size(); ++i) {
            propres.ajouter_nouvelle_agirc_arrco(datees[i].person, {effets[i], montants[i].total});
        }
        return r;
    }

    /// Revalorisation au 1er janvier de t des pensions servies.
    [[nodiscard]] BatchResult revaloriser(const ContexteRg& ctx, const Population& pop, Year t) {
        const Date jan1 = first_day_of(t);
        LotServiceRg srv;
        std::vector<std::size_t> idx;
        for (std::size_t i = 0; i < rg_.size(); ++i) {
            const Rg& x = rg_[i];
            if (!x.deces && x.effet < jan1 && vivant_le(pop.get<persons::DeathDate>()[x.person], jan1)) {
                srv.ajouter(x.person, x.montants, x.effet);
                idx.push_back(i);
            }
        }
        if (BatchResult e = srv.executer(ctx, t); !e) {
            return e;
        }
        for (std::size_t k = 0; k < idx.size(); ++k) {
            rg_[idx[k]].montants = srv.montants(k);
        }
        return {};
    }

private:
    std::vector<Rg> rg_;
    std::vector<AgircArrco> agirc_arrco_;
};

/// Nouvelles pensions servies, comparées à toutes les lignes de ce type, dans les deux sens. Avec
/// une portée d'un an : celles qui ont pris effet cette année-là.
void audit_nouvelles_pensions(const Population& pop, const ContexteRg& ctx, AuditScope scope,
                              NouvellesPensionsRecalculees nouvelles, std::vector<AuditFinding>& out) {
    const Year fin = pop.first_unsimulated_year();
    const auto echec = [&](const BatchResult& r) {
        for (const LegislationFailure& f : r.error()) {
            out.push_back({AuditKind::Echec, f.person, fin});
        }
    };
    for (Year t = nouvelles.premiere_annee(fin); t < fin; t += std::chrono::years{1}) {
        if (const BatchResult r = nouvelles.revaloriser(ctx, pop, t + std::chrono::years{1}); !r) {
            return echec(r);
        }
    }
    // Montants Agirc-Arrco à l'effet, puis ceux de la dernière année où le titulaire vivait au 1er
    // janvier.
    std::vector<PensionDatee> datees;
    for (const NouvellesPensionsRecalculees::AgircArrco& x : nouvelles.agirc_arrco()) {
        const std::optional<Date> deces = pop.get<persons::DeathDate>()[x.person];
        const Year derniere = deces ? std::min(fin, year_of(*deces)) : fin;
        for (const Year t : {year_of(x.effet), std::max(derniere, year_of(x.effet))}) {
            datees.push_back({x.person, t, nouvelle_pension_agirc_arrco(x.points)});
        }
    }
    std::vector<MontantsAgircArrco> montants;
    if (const BatchResult r = montants_agirc_arrco(ctx, datees, montants); !r) {
        return echec(r);
    }

    const auto& pn = pop.table<Pensions>();
    std::map<std::pair<PersonId, Regime>, PensionId> lignes;  // retirées une fois retrouvées
    const auto signaler = [&](PersonId p, Date effet) {
        out.push_back({AuditKind::NouvellePensionMismatch, p, year_of(effet)});
    };
    const auto en_portee = [&](Date effet) { return !scope.year || year_of(effet) == *scope.year; };
    for (const PensionId r : pn.row_ids()) {
        const PersonId p = pn.get<pensions::Person>()[r];
        const Date effet = pn.get<pensions::Start>()[r];
        if (pn.get<pensions::Kind>()[r] == PensionKind::NouvellePension && en_portee(effet) &&
            !lignes.emplace(std::pair{p, pn.get<pensions::Regime>()[r]}, r).second) {
            signaler(p, effet);
        }
    }
    const auto comparer = [&](PersonId p, Regime regime, Date effet, Cents a_l_effet, const MontantsPensionRg& m,
                              const PensionAgircArrco& points) {
        if (!en_portee(effet)) {
            return;
        }
        const auto ligne = lignes.find({p, regime});
        if (ligne == lignes.end()) {
            return signaler(p, effet);
        }
        const PensionId r = ligne->second;
        lignes.erase(ligne);
        const MontantsPensionRg lus{pn.get<pensions::MonthlyAmount>()[r], pn.get<pensions::BaseAmount>()[r],
                                    pn.get<pensions::SurcoteAmount>()[r], pn.get<pensions::BaseAmountTauxPlein>()[r],
                                    pn.get<pensions::MinimumAmount>()[r]};
        const PensionAgircArrco lue = pension_lue(pop, r);
        if (pn.get<pensions::Start>()[r] != effet || pn.get<pensions::AmountAtStart>()[r] != a_l_effet || lus != m ||
            lue != points) {
            signaler(p, effet);
        }
    };
    for (const NouvellesPensionsRecalculees::Rg& x : nouvelles.rg()) {
        if (!x.deces) {
            comparer(x.person, Regime::Rg, x.effet, x.a_l_effet, x.montants, {CentiPoints{0}, Taux{0}, CentiPoints{0}});
        }
    }
    for (std::size_t i = 0; i < nouvelles.agirc_arrco().size(); ++i) {
        const NouvellesPensionsRecalculees::AgircArrco& x = nouvelles.agirc_arrco()[i];
        const MontantsAgircArrco& m = montants[2 * i + 1];
        comparer(x.person, Regime::AgircArrco, x.effet, montants[2 * i].total,
                 {m.total, m.base, Cents{0}, m.base_taux_plein, Cents{0}}, nouvelle_pension_agirc_arrco(x.points));
    }
    for (const auto& [cle, r] : lignes) {
        signaler(cle.first, pn.get<pensions::Start>()[r]);
    }
}

/// Rentes de réversion de chaque année, tous bénéficiaires.
using RentesParAnnee = std::map<Year, RentesReversion>;

/// Total des pensions de décembre 2019, qui a fixé la revalorisation de 2020 : droits propres du régime
/// général et de la fonction publique, et réversions de celle-ci, que leur cycle lit dans ces lignes.
void audit_totaux_de_2019(const Population& pop, Year t, const PensionsPropresRg& propres, const AutresReversions& autres,
                          std::span<const DossierReversion> dossiers, std::vector<AuditFinding>& out) {
    const Date suivant = first_day_of(t + std::chrono::years{1});
    std::vector<Cents> reversions(pop.size<Persons>(), Cents{0});
    for (const DossierReversion& d : dossiers) {
        // Un bénéficiaire mort avant t n'avance plus.
        if (vivant_le(pop.get<persons::DeathDate>()[d.beneficiaire], suivant)) {
            reversions[d.beneficiaire.value()] += d.pension_de_decembre;
        }
    }
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        const PersonId p = pop.get<pensions::Person>()[r];
        const Regime regime = pop.get<pensions::Regime>()[r];
        const PensionKind kind = pop.get<pensions::Kind>()[r];
        if (!is_base(regime) || (kind != PensionKind::DroitPropre && (regime == Regime::Rg || !is_reversion(kind)))) {
            continue;
        }
        const bool servie = pop.get<pensions::Start>()[r] < suivant && vivant_le(pop.get<persons::DeathDate>()[p], suivant);
        const Cents attendu =
            servie ? pension_totale_de_decembre(p, t, propres, autres) + reversions[p.value()] : Cents{0};
        if (attendu != pop.get<pensions::TotalEn2019>()[r]) {
            out.push_back({AuditKind::PensionMismatch, p, t});
        }
    }
}

/// Majorations exceptionnelles de septembre 2023 : toutes les lignes du régime général.
void audit_majorations_exceptionnelles(const Population& pop, const ContexteRg& ctx, const FaitsDroitsPropres& droits,
                                       const PensionsPropresRg& propres, std::vector<AuditFinding>& out) {
    const Year t = kMajorationExceptionnelle;
    const Date suivant = first_day_of(t + std::chrono::years{1});
    std::vector<PensionsDe2023> demandes;
    std::vector<PensionId> lignes;
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        const PersonId p = pop.get<pensions::Person>()[r];
        const Cents lue = pop.get<pensions::MajorationExceptionnelle>()[r];
        if (pop.get<pensions::Regime>()[r] == Regime::Rg && pop.get<pensions::Kind>()[r] == PensionKind::DroitPropre &&
            pop.get<pensions::Start>()[r] < suivant && vivant_le(pop.get<persons::DeathDate>()[p], suivant)) {
            demandes.push_back(pensions_de_2023(p, propres));
            lignes.push_back(r);
        } else if (lue != Cents{0}) {
            out.push_back({AuditKind::PensionMismatch, p, t});
        }
    }
    std::vector<EchecLiquidation> echecs;
    const std::vector<Cents> attendues = majorations_exceptionnelles(ctx, droits, demandes, echecs);
    for (const EchecLiquidation& e : echecs) {
        out.push_back({AuditKind::Echec, e.echec.person, t});
    }
    for (std::size_t i = 0; i < lignes.size(); ++i) {
        if (attendues[i] != pop.get<pensions::MajorationExceptionnelle>()[lignes[i]]) {
            out.push_back({AuditKind::PensionMismatch, demandes[i].person, t});
        }
    }
}

/// Rejoue les droits à réversion du régime général depuis le premier décès et les compare aux
/// tables. `publiques`, `agirc_arrco` : celles que les deux autres audits ont recalculées.
void audit_reversions(const Population& pop, const ContexteRg& ctx, AuditScope scope, const EpisodeColumns& ep,
                      const GroupIndex<PersonId, EpisodeId>& ep_groups, const FaitsDroitsPropres& droits,
                      const RentesParAnnee& publiques, const RentesParAnnee& agirc_arrco,
                      NouvellesPensionsRecalculees nouvelles,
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

    // Audit complet : aussi les pensions de décembre 2019, dont le total a fixé la revalorisation, et
    // celles de 2023, qui ont pu recevoir la majoration exceptionnelle. L'audit de l'année 2023 la
    // contrôle aussi : elle ne dépend que des pensions personnelles.
    for (const Year mesure : {kRevalorisationSelonTotal - years{1}, kMajorationExceptionnelle}) {
        if (scope.year ? *scope.year != mesure || mesure != kMajorationExceptionnelle : mesure >= fin) {
            continue;
        }
        for (const PensionId r : pop.table<Pensions>().row_ids()) {
            const Regime regime = pop.get<pensions::Regime>()[r];
            // Le total de 2019 vaut aussi pour la fonction publique ; la majoration de 2023, non.
            const bool concerne = mesure == kMajorationExceptionnelle ? regime == Regime::Rg : is_base(regime);
            if (concerne && year_of(pop.get<pensions::Start>()[r]) <= mesure) {
                lies[pop.get<pensions::Person>()[r].value()] = 1;
                premiere = std::min(premiere, mesure);
            }
        }
    }

    const FaitsReversion faits{.birth = pop.get<persons::BirthDate>(),
                               .death = death,
                               .unions = unions,
                               .unions_de = unions_de,
                               .ep = ep,
                               .episodes_de = ep_groups,
                               .dr = droits.dr,
                               .droits_de = droits.droits_de,
                               .familles = droits.familles,
                               .publics = droits.publics,
                               .points_rafp = pop.get<droits_fp::PointsRafp>()};
    const auto echec = [&](const std::vector<LegislationFailure>& failures, Year t) {
        for (const LegislationFailure& f : failures) {
            out.push_back({AuditKind::Echec, f.person, t});
        }
    };
    DroitsPropresRecalcules propres{pop, lies};
    if (const std::vector<EchecLiquidation> e = propres.liquider(ctx, droits, out); !e.empty()) {
        for (const EchecLiquidation& x : e) {
            out.push_back({AuditKind::Echec, x.echec.person, fin});
        }
        return;
    }
    FractionsRecalculees fractions{pop, ctx, droits, lies, out};
    const SuspensionsLues suspensions{pop};
    std::vector<DossierReversion> dossiers;
    for (Year t = std::min(premiere, nouvelles.premiere_annee(propres.premiere_annee(fin))); t < fin; t += years{1}) {
        if (t >= premiere) {
            if (const BatchResult r = propres.valoriser_rafp(ctx, t); !r) {
                return echec(r.error(), t);
            }
            const RentesReversion aucune;
            const auto de_l_annee = [&](const RentesParAnnee& rentes) -> const RentesReversion& {
                const auto it = rentes.find(t);  // absente avant la première
                return it != rentes.end() ? it->second : aucune;
            };
            PensionsPropresRg de_t = propres.de(t);
            if (const BatchResult r = nouvelles.verser(ctx, t, de_t); !r) {
                return echec(r.error(), t);
            }
            fractions.verser(ctx, t, de_t, out);
            suspensions.verser(t, de_t);
            const AutresReversions autres{.publiques = de_l_annee(publiques), .agirc_arrco = de_l_annee(agirc_arrco)};
            EchecsReversion e = ouvrir_dossiers(ctx, faits, de_t, t, retenus, dossiers);
            if (e.empty()) {
                e = avancer_dossiers(ctx, faits, de_t, autres, t, dossiers);
            }
            if (!e.empty()) {
                return echec(e, t);
            }
            if (!scope.year && t + years{1} == kRevalorisationSelonTotal) {
                audit_totaux_de_2019(pop, t, de_t, autres, dossiers, out);
            }
            if (t == kMajorationExceptionnelle && (!scope.year || *scope.year == t)) {
                audit_majorations_exceptionnelles(pop, ctx, droits, de_t, out);
            }
        }
        if (const BatchResult r = propres.revaloriser(ctx, t + years{1}); !r) {
            return echec(r.error(), t);
        }
        if (const BatchResult r = nouvelles.revaloriser(ctx, pop, t + years{1}); !r) {
            return echec(r.error(), t);
        }
    }

    // Comparaison par (bénéficiaire, défunt, nature).
    using Cle = std::tuple<PersonId, PersonId, PensionKind>;
    std::vector<std::pair<Cle, std::size_t>> index;
    index.reserve(dossiers.size());
    for (std::size_t k = 0; k < dossiers.size(); ++k) {
        index.push_back({{dossiers[k].beneficiaire, dossiers[k].defunt, dossiers[k].nature}, k});
    }
    std::ranges::sort(index);
    const auto dossier = [&](PersonId p, PersonId q, PensionKind nature) -> const DossierReversion* {
        const Cle c{p, q, nature};
        const auto it = std::ranges::lower_bound(index, c, {}, [](const auto& x) { return x.first; });
        return it != index.end() && it->first == c ? &dossiers[it->second] : nullptr;
    };
    const auto signaler = [&](PersonId p, PersonId q) {
        out.push_back({AuditKind::ReversionMismatch, p, death[q] ? year_of(*death[q]) : fin});
    };
    std::vector<unsigned char> vus(dossiers.size(), 0);
    const auto& rv = pop.table<DroitsReversion>();
    for (const DroitsReversionId r : rv.row_ids()) {
        const PersonId p = rv.get<droits_reversion::Person>()[r];
        const PersonId q = rv.get<droits_reversion::Origin>()[r];
        if (rv.get<droits_reversion::Regime>()[r] != Regime::Rg || !controle(p)) {
            continue;
        }
        const DossierReversion* d = dossier(p, q, rv.get<droits_reversion::Kind>()[r]);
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
        if (pn.get<pensions::Regime>()[r] != Regime::Rg || !is_reversion(pn.get<pensions::Kind>()[r]) || !controle(p)) {
            continue;
        }
        const DossierReversion* d = dossier(p, q, pn.get<pensions::Kind>()[r]);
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

/// Réversions de la fonction publique et de la RAFP : cycle rejoué depuis la première, puis
/// comparé à toutes les lignes, quelle que soit la portée (un bénéficiaire peut dépendre des
/// ayants droit d'un autre défunt, donc de proche en proche de toute la population). Les pensions
/// des défunts sont lues dans leurs lignes, auditées à part. Rend les rentes de chaque année.
RentesParAnnee audit_reversions_publiques(const Population& pop, const ContexteRg& ctx,
                                          const FaitsDroitsPropres& droits, std::vector<AuditFinding>& out) {
    using std::chrono::years;
    const std::size_t n = pop.size<Persons>();
    const Year fin = pop.first_unsimulated_year();
    const auto death = pop.get<persons::DeathDate>();
    const auto unions_de = group_by<unions::PartnerA, unions::PartnerB>(pop.table<Unions>(), n);
    const FaitsMariages mariages{
        .birth = pop.get<persons::BirthDate>(),
        .death = death,
        .unions = UnionsColumns{pop.get<unions::PartnerA>(), pop.get<unions::PartnerB>(), pop.get<unions::Start>(),
                                pop.get<unions::End>(), pop.get<unions::MarriageDate>()},
        .unions_de = unions_de};

    const auto& pn = pop.table<Pensions>();
    const auto regime = pn.get<pensions::Regime>();
    const auto person = pn.get<pensions::Person>();
    PensionsDefunts defunts{n};
    using Cle = std::tuple<PersonId, PersonId, Regime>;
    std::vector<std::pair<Cle, PensionId>> servies;
    for (const PensionId r : pn.row_ids()) {
        if (regime[r] != Regime::Rafp && !is_public_base(regime[r])) {
            continue;
        }
        if (is_reversion(pn.get<pensions::Kind>()[r])) {
            servies.emplace_back(Cle{person[r], pn.get<pensions::Origin>()[r], regime[r]}, r);
        } else if (pn.get<pensions::Kind>()[r] != PensionKind::DroitPropre) {
            continue;  // retraite progressive : la réversion est celle d'un actif
        } else if (death[person[r]] && regime[r] == Regime::Rafp) {
            defunts.ajouter(person[r], PensionsDefunts::Rafp{pn.get<pensions::Points>()[r],
                                                             pn.get<pensions::Coefficient>()[r],
                                                             pn.get<pensions::Capital>()[r]});
        } else if (death[person[r]]) {
            defunts.ajouter(person[r],
                            PensionsDefunts::Publique{
                                .regime = regime[r],
                                .effet = pn.get<pensions::Start>()[r],
                                .montants = {pn.get<pensions::MonthlyAmount>()[r], pn.get<pensions::BaseAmount>()[r],
                                             pn.get<pensions::SurcoteAmount>()[r],
                                             pn.get<pensions::BaseAmountTauxPlein>()[r],
                                             pn.get<pensions::MinimumAmount>()[r]},
                                .a_l_effet = pn.get<pensions::AmountAtStart>()[r]});
        }
    }
    std::ranges::sort(servies);

    Year premiere = fin;
    for (const UnionId u : pop.table<Unions>().row_ids()) {
        for (const PersonId q : {mariages.unions.a[u], mariages.unions.b[u]}) {
            if (mariages.unions.marriage[u] && death[q]) {
                premiere = std::min(premiere, year_of(effet_reversion_publique(*death[q])));
            }
        }
    }
    const FaitsReversionPublique faits{mariages, droits, pop.get<droits_fp::PointsRafp>(), defunts};
    std::vector<DossierReversionPublique> dossiers;
    RentesParAnnee rentes;
    // Pension totale de décembre 2019, lue dans les lignes : audit_totaux_de_2019 la recalcule.
    std::vector<Cents> total_en_2019(n, Cents{0});
    for (const auto& [cle_servie, r] : servies) {
        total_en_2019[person[r].value()] = std::max(total_en_2019[person[r].value()], pn.get<pensions::TotalEn2019>()[r]);
    }
    for (Year t = premiere; t < fin; t += years{1}) {
        std::vector<EchecLiquidation> e = avancer_reversions_publiques(ctx, faits, t, dossiers);
        if (e.empty() && t + years{1} == kRevalorisationSelonTotal) {
            e = revaloriser_reversions_de_2020(ctx, faits, total_en_2019, dossiers);
        }
        if (!e.empty()) {
            for (const EchecLiquidation& x : e) {
                out.push_back({AuditKind::Echec, x.echec.person, t});
            }
            return rentes;
        }
        rentes.emplace(t, rentes_de_reversion(t, dossiers));
    }

    // Comparaison des deux ensembles de lignes, par (bénéficiaire, défunt, régime).
    const auto cle = [](const DossierReversionPublique& d) { return Cle{d.beneficiaire, d.defunt, d.regime}; };
    std::ranges::sort(dossiers, {}, cle);
    std::vector<std::pair<Cle, DroitsReversionId>> lignes;
    const auto& rv = pop.table<DroitsReversion>();
    for (const DroitsReversionId r : rv.row_ids()) {
        if (rv.get<droits_reversion::Regime>()[r] != Regime::Rg) {
            lignes.emplace_back(Cle{rv.get<droits_reversion::Person>()[r], rv.get<droits_reversion::Origin>()[r],
                                    rv.get<droits_reversion::Regime>()[r]},
                                r);
        }
    }
    std::ranges::sort(lignes);
    const auto signaler = [&](const Cle& c) {
        const std::optional<Date> deces = death[std::get<1>(c)];
        out.push_back({std::get<2>(c) == Regime::Rafp ? AuditKind::ReversionRafpMismatch
                                                      : AuditKind::ReversionPubliqueMismatch,
                       std::get<0>(c), deces ? year_of(*deces) : fin});
    };
    /// Les lignes de cette clé dans `v` : une seule attendue.
    const auto de = [](const auto& v, const Cle& c) {
        return std::ranges::equal_range(v, c, {}, [](const auto& x) { return x.first; });
    };
    for (const auto& [c, r] : lignes) {
        if (!std::ranges::binary_search(dossiers, c, {}, cle)) {
            signaler(c);
        }
    }
    for (const auto& [c, r] : servies) {
        const auto it = std::ranges::lower_bound(dossiers, c, {}, cle);
        if (it == dossiers.end() || cle(*it) != c || !it->ouvert()) {
            signaler(c);
        }
    }
    for (const DossierReversionPublique& d : dossiers) {
        const Cle c = cle(d);
        const auto droit = de(lignes, c);
        const auto pension = de(servies, c);
        if (droit.size() != 1 || pension.size() != (d.ouvert() ? 1U : 0U)) {
            signaler(c);
            continue;
        }
        const DroitsReversionId r = droit.front().second;
        bool juste = rv.get<droits_reversion::Etat>()[r] == d.etat &&
                     rv.get<droits_reversion::DateEffet>()[r] == d.date_effet &&
                     rv.get<droits_reversion::DateDefinitive>()[r] == d.date_effet &&
                     rv.get<droits_reversion::BaseAmount>()[r] == d.base &&
                     rv.get<droits_reversion::MajorationAmount>()[r] == d.majoration &&
                     rv.get<droits_reversion::ServiAnnee>()[r] == d.servi_annee;
        if (d.ouvert()) {
            const PensionId q = pension.front().second;
            juste = juste && pn.get<pensions::Start>()[q] == *d.date_effet &&
                    pn.get<pensions::MonthlyAmount>()[q] == d.pension_servie() &&
                    pn.get<pensions::AmountAtStart>()[q] == d.a_l_effet &&
                    pn.get<pensions::BaseAmount>()[q] == d.base_servie() &&
                    pn.get<pensions::BaseAmountTauxPlein>()[q] == d.base_servie() &&
                    pn.get<pensions::Points>()[q] == d.points && pn.get<pensions::Coefficient>()[q] == d.coefficient &&
                    pn.get<pensions::Capital>()[q] == d.capital && pn.get<pensions::End>()[q] == d.suspendue_le;
        }
        if (!juste) {
            signaler(c);
        }
    }
    return rentes;
}

/// Réversions Agirc-Arrco, recalculées depuis les faits et comparées à toutes les lignes.
/// Avec une portée d'un an : celles qui ont pris effet cette année-là. Rend celles de chaque année,
/// toutes portées ; aucune après un échec.
RentesParAnnee audit_reversions_agirc_arrco(const Population& pop, const ContexteRg& ctx, AuditScope scope,
                                  const FaitsDroitsPropres& droits, std::vector<AuditFinding>& out) {
    const std::size_t n = pop.size<Persons>();
    const Year as_of_year = pop.first_unsimulated_year();
    const auto death = pop.get<persons::DeathDate>();
    const UnionsColumns unions{pop.get<unions::PartnerA>(), pop.get<unions::PartnerB>(), pop.get<unions::Start>(),
                               pop.get<unions::End>(), pop.get<unions::MarriageDate>()};
    const auto unions_de = group_by<unions::PartnerA, unions::PartnerB>(pop.table<Unions>(), n);
    const FaitsMariages faits{
        .birth = pop.get<persons::BirthDate>(), .death = death, .unions = unions, .unions_de = unions_de};
    const std::vector<DatesReversionAgircArrco> dates =
        dater_reversions_agirc_arrco(faits, Date::min(), first_day_of(as_of_year));

    // Pensions des défunts, recalculées elles aussi.
    std::vector<unsigned char> defunts(n, 0);
    for (const DatesReversionAgircArrco& d : dates) {
        defunts[d.defunt.value()] = 1;
    }
    const auto& pn = pop.table<Pensions>();
    const auto person = pn.get<pensions::Person>();
    const auto regime = pn.get<pensions::Regime>();
    const auto kind = pn.get<pensions::Kind>();
    const auto start = pn.get<pensions::Start>();
    std::vector<DepartEnRetraite> departs;
    for (const PensionId r : pn.row_ids()) {
        if (regime[r] == Regime::Rg && kind[r] == PensionKind::DroitPropre && defunts[person[r].value()] != 0) {
            departs.push_back({.person = person[r], .effet_public = std::nullopt, .effet_rg = start[r]});
        }
    }
    // Seule la pension Agirc-Arrco est lue ici : elle ne dépend pas du minimum contributif, donc
    // pas des pensions déjà servies.
    const ResultatLiquidations liquidations = liquider_droits_propres(ctx, droits, departs);
    PensionsPropresAgircArrco propres{n};
    for (const PensionsLiquidees& x : liquidations.pensions) {
        if (x.agirc_arrco) {
            propres.ajouter(x.person, {*x.effet_rg, x.agirc_arrco->pension});
        }
    }
    const auto cumul_de = group_by<droits_cumul::Person>(pop.table<DroitsCumul>(), n);
    const ResultatReversionsAgircArrco r = liquider_reversions_agirc_arrco(
        ctx, faits, droits, propres, PointsDeCumul{.cumul = colonnes_cumul(pop), .cumul_de = cumul_de}, dates);
    for (const EchecLiquidation& e : liquidations.echecs) {
        out.push_back({AuditKind::Echec, e.echec.person, as_of_year});
    }
    for (const LegislationFailure& f : r.echecs) {
        out.push_back({AuditKind::Echec, f.person, as_of_year});
    }
    if (!liquidations.echecs.empty() || !r.echecs.empty()) {
        return {};
    }

    // Montants de chaque année servie, puis montants en cours : ceux de la dernière année où le
    // bénéficiaire vivait au 1er janvier.
    std::vector<PensionDatee> datees;
    std::vector<std::size_t> rang;
    for (std::size_t i = 0; i < r.reversions.size(); ++i) {
        const ReversionAgircArrco& x = r.reversions[i];
        const std::optional<Date> d = death[x.dates.beneficiaire];
        const Year terme = std::min({as_of_year - std::chrono::years{1},
                                     x.extinction ? year_of(*x.extinction) : Year::max(),
                                     d ? year_of(*d) : Year::max()});
        for (Year t = year_of(x.dates.effet); t <= terme; t += std::chrono::years{1}) {
            datees.push_back({x.dates.beneficiaire, t, x.pension});
            rang.push_back(i);
        }
    }
    const std::size_t servies = datees.size();
    for (const ReversionAgircArrco& x : r.reversions) {
        const std::optional<Date> d = death[x.dates.beneficiaire];
        const Year derniere = d ? std::min(as_of_year, year_of(*d)) : as_of_year;
        datees.push_back({x.dates.beneficiaire, std::max(derniere, year_of(x.dates.effet)), x.pension});
    }
    std::vector<MontantsAgircArrco> montants;
    if (const BatchResult b = montants_agirc_arrco(ctx, datees, montants); !b) {
        for (const LegislationFailure& f : b.error()) {
            out.push_back({AuditKind::Echec, f.person, as_of_year});
        }
        return {};
    }
    std::map<Year, std::vector<RenteReversion>> par_annee;
    for (std::size_t k = 0; k < servies; ++k) {
        const ReversionAgircArrco& x = r.reversions[rang[k]];
        par_annee[datees[k].annee].push_back({x.dates.beneficiaire, x.dates.effet, montants[k].total,
                                              mois_dus(datees[k].annee, x.dates.effet, x.extinction)});
    }
    RentesParAnnee rentes;
    for (auto& [t, de_t] : par_annee) {
        rentes.emplace(t, RentesReversion{t, std::move(de_t)});
    }
    montants.erase(montants.begin(), montants.begin() + static_cast<std::ptrdiff_t>(servies));

    using Cle = std::tuple<PensionKind, PersonId, PersonId>;  // nature, défunt, bénéficiaire : l'ordre des réversions
    const auto cle = [](const ReversionAgircArrco& x) { return Cle{x.nature, x.dates.defunt, x.dates.beneficiaire}; };
    std::vector<unsigned char> vues(r.reversions.size(), 0);
    for (const PensionId q : pn.row_ids()) {
        if (regime[q] != Regime::AgircArrco || !is_reversion(kind[q]) ||
            (scope.year && year_of(start[q]) != *scope.year)) {
            continue;
        }
        const Cle k{kind[q], pn.get<pensions::Origin>()[q], person[q]};
        const auto it = std::ranges::lower_bound(r.reversions, k, {}, cle);
        const bool attendue = it != r.reversions.end() && cle(*it) == k;
        const auto i = static_cast<std::size_t>(it - r.reversions.begin());
        const PensionAgircArrco lue = pension_lue(pop, q);
        const MontantsAgircArrco lus{pn.get<pensions::MonthlyAmount>()[q], pn.get<pensions::BaseAmount>()[q],
                                     pn.get<pensions::BaseAmountTauxPlein>()[q]};
        if (!attendue || vues[i] != 0 || start[q] != it->dates.effet || lue != it->pension ||
            pn.get<pensions::AmountAtStart>()[q] != it->a_l_effet.total ||
            pn.get<pensions::End>()[q] != it->extinction ||
            lus != (it->extinction ? MontantsAgircArrco{} : montants[i])) {
            out.push_back({AuditKind::ReversionAgircArrcoMismatch, person[q], year_of(start[q])});
        }
        if (attendue) {
            vues[i] = 1;
        }
    }
    for (std::size_t i = 0; i < vues.size(); ++i) {
        const DatesReversionAgircArrco& d = r.reversions[i].dates;
        if (vues[i] == 0 && (!scope.year || year_of(d.effet) == *scope.year)) {
            out.push_back({AuditKind::ReversionAgircArrcoMismatch, d.beneficiaire, year_of(d.effet)});
        }
    }
    return rentes;
}

/// Réductions de cumul : pensions propres recalculées depuis leur liquidation, année par année,
/// puis règle appliquée à chaque année où la personne a travaillé. `droits` porte tous les droits
/// de la personne, arrêtés au départ : ceux de chaque année examinée. Puis droits acquis en cumul
/// intégral ces mêmes années.
void audit_cumul(const Population& pop, const ContexteRg& ctx, AuditScope scope, const EpisodeColumns& ep,
                 const GroupIndex<PersonId, EpisodeId>& ep_groups, const FaitsDroitsPropres& droits,
                 std::vector<AuditFinding>& out) {
    using std::chrono::years;
    const std::size_t n = pop.size<Persons>();
    const Year fin = pop.first_unsimulated_year();
    const auto death = pop.get<persons::DeathDate>();
    const auto depart = pop.get<persons::DateDepart>();
    std::vector<std::pair<PersonId, Year>> attendues;  // années travaillées après le départ
    std::vector<unsigned char> personnes(n, 0);
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (!depart[p]) {
            continue;
        }
        const Year debut = scope.year.value_or(year_of(*depart[p]));
        const Year terme = scope.year ? *scope.year + years{1} : fin;
        for (Year t = debut; t < terme; t += years{1}) {
            if (travaille_apres_le_depart(ep, ep_groups[p], *depart[p], t)) {
                attendues.emplace_back(p, t);
                personnes[p.value()] = 1;
            }
        }
    }
    const auto& rc = pop.table<ReductionsCumul>();
    std::map<std::pair<PersonId, Year>, ReductionCumulId> lignes;  // retirées une fois retrouvées
    for (const ReductionCumulId r : rc.row_ids()) {
        const Year t = rc.get<reductions_cumul::Year>()[r];
        if ((!scope.year || *scope.year == t) &&
            !lignes.emplace(std::pair{rc.get<reductions_cumul::Person>()[r], t}, r).second) {
            out.push_back({AuditKind::ReductionCumulMismatch, rc.get<reductions_cumul::Person>()[r], t});
        }
    }
    const auto& dc = pop.table<DroitsCumul>();
    const auto cumul_de = group_by<droits_cumul::Person>(dc, n);
    std::map<std::pair<PersonId, Year>, DroitsCumulId> lignes_cumul;  // de même
    for (const DroitsCumulId r : dc.row_ids()) {
        const Year t = dc.get<droits_cumul::Year>()[r];
        if ((!scope.year || *scope.year == t) &&
            !lignes_cumul.emplace(std::pair{dc.get<droits_cumul::Person>()[r], t}, r).second) {
            out.push_back({AuditKind::DroitsCumulMismatch, dc.get<droits_cumul::Person>()[r], t});
        }
    }
    if (!attendues.empty()) {
        std::ranges::sort(attendues, {}, [](const auto& x) { return std::pair{x.second, x.first}; });
        const Year derniere = attendues.back().second;
        DroitsPropresRecalcules propres{pop, personnes};
        if (const std::vector<EchecLiquidation> e = propres.liquider(ctx, droits, out); !e.empty()) {
            for (const EchecLiquidation& x : e) {
                out.push_back({AuditKind::Echec, x.echec.person, fin});
            }
            return;
        }
        std::vector<unsigned char> failed(n, 0);
        auto it = attendues.begin();
        for (Year t = std::min(attendues.front().second, propres.premiere_annee(fin)); t <= derniere; t += years{1}) {
            if (it != attendues.end() && it->second == t) {
                if (const BatchResult r = propres.valoriser_rafp(ctx, t); !r) {
                    out.push_back({AuditKind::Echec, r.error().front().person, t});
                    return;
                }
                const PensionsPropresRg de_t = propres.de(t);
                LotCumul lot;
                lot.commencer(ctx, t);
                for (; it != attendues.end() && it->second == t; ++it) {
                    const PersonId p = it->first;
                    lot.ajouter(retraite_en_emploi(p, *depart[p], death[p], de_t, droits), ep,
                                ep_groups[p]);
                }
                record(lot.executer(ctx), lot, t, failed, out);
                LotDroitsCumul acquis;
                acquis.commencer(ctx, t);
                for (std::size_t i = 0; i < lot.size(); ++i) {
                    const PersonId p = lot.person(i);
                    const auto ligne = lignes.find({p, t});
                    const ResultatCumul attendu = lot.resultat(i);
                    if (failed[p.value()] == 0 && attendu.cumul_integral) {
                        // Le premier jour des droits est contrôlé l'année où ils commencent ; il
                        // désigne ensuite leur emploi.
                        const std::span<const DroitsCumulId> toutes = cumul_de[p];
                        const bool commences = !toutes.empty() && dc.get<droits_cumul::Year>()[toutes.front()] < t;
                        const Date ouverture = commences ? dc.get<droits_cumul::Debut>()[toutes.front()]
                                                         : std::max(*attendu.cumul_integral, kOuvertureDroitsCumul);
                        if (const auto e = emploi_de_cumul(ep, ep_groups[p], *depart[p], ouverture)) {
                            acquis.ajouter(p, *e, death[p], ep, ep_groups[p]);
                        }
                    }
                    if (ligne == lignes.end()) {
                        out.push_back({AuditKind::ReductionCumulMismatch, p, t});
                        continue;
                    }
                    const ReductionCumulId r = ligne->second;
                    if (failed[p.value()] == 0 &&
                        (rc.get<reductions_cumul::Regle>()[r] != attendu.regle ||
                         rc.get<reductions_cumul::Revenu>()[r] != attendu.revenu ||
                         rc.get<reductions_cumul::ReductionBase>()[r] != attendu.reduction_base() ||
                         rc.get<reductions_cumul::ReductionComplementaire>()[r] != attendu.reduction_complementaire() ||
                         rc.get<reductions_cumul::SuspensionBase>()[r] != attendu.suspension_base() ||
                         rc.get<reductions_cumul::MoisSuspendus>()[r] != attendu.mois_suspendus)) {
                        out.push_back({AuditKind::ReductionCumulMismatch, p, t});
                    }
                    lignes.erase(ligne);
                }
                record(acquis.executer(ctx), acquis, t, failed, out);
                for (std::size_t i = 0; i < acquis.size(); ++i) {
                    const PersonId p = acquis.person(i);
                    const auto ligne = lignes_cumul.find({p, t});
                    if (ligne == lignes_cumul.end()) {
                        out.push_back({AuditKind::DroitsCumulMismatch, p, t});
                        continue;
                    }
                    const DroitsCumulId r = ligne->second;
                    if (failed[p.value()] == 0 &&
                        acquis.droits(i) != DroitsDeCumul{dc.get<droits_cumul::Debut>()[r],
                                                          dc.get<droits_cumul::SalairePorteAuCompte>()[r],
                                                          dc.get<droits_cumul::TrimestresCotises>()[r],
                                                          dc.get<droits_cumul::Jours>()[r],
                                                          dc.get<droits_cumul::Points>()[r]}) {
                        out.push_back({AuditKind::DroitsCumulMismatch, p, t});
                    }
                    lignes_cumul.erase(ligne);
                }
            }
            if (t < derniere) {
                if (const BatchResult r = propres.revaloriser(ctx, t + years{1}); !r) {
                    out.push_back({AuditKind::Echec, r.error().front().person, t});
                    return;
                }
            }
        }
    }
    for (const auto& [cle, r] : lignes) {
        out.push_back({AuditKind::ReductionCumulMismatch, cle.first, cle.second});
    }
    for (const auto& [cle, r] : lignes_cumul) {
        out.push_back({AuditKind::DroitsCumulMismatch, cle.first, cle.second});
    }
}

/// Allocations en cours à la date d'observation. Chaque personne est recalculée pour
/// elle-même, comme premier membre de son foyer ; un couple l'est donc deux fois.
void audit_allocations(const Population& pop, const ContexteRg& ctx, const EpisodeColumns& ep,
                       const GroupIndex<PersonId, EpisodeId>& ep_groups, const CleNonRecours& cle,
                       std::vector<AuditFinding>& out) {
    const std::size_t n = pop.size<Persons>();
    const Date calcul = pop.as_of();
    const Year annee = pop.first_unsimulated_year();
    const auto birth = pop.get<persons::BirthDate>();
    const auto death = pop.get<persons::DeathDate>();
    const auto amount = pop.get<pensions::MonthlyAmount>();
    const auto regime = pop.get<pensions::Regime>();
    const auto kind = pop.get<pensions::Kind>();
    const SuspensionsLues suspensions{pop};
    const auto pensions_de = group_by<pensions::Person>(pop.table<Pensions>(), n);
    const auto unions_de = group_by<unions::PartnerA, unions::PartnerB>(pop.table<Unions>(), n);
    const auto partenaire = [&](PersonId p) {
        for (const UnionId u : unions_de[p]) {
            const std::optional<Date> fin = pop.get<unions::End>()[u];
            if (pop.get<unions::Start>()[u] < calcul && (!fin || *fin > calcul)) {
                const PersonId a = pop.get<unions::PartnerA>()[u];
                return std::optional<PersonId>{a == p ? pop.get<unions::PartnerB>()[u] : a};
            }
        }
        return std::optional<PersonId>{};
    };
    LotAspa lot{calcul};
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (!vivant_le(death[p], calcul)) {
            continue;
        }
        const auto carriere_longue = [&](PersonId q) {
            return effet_carriere_longue(pop.get<persons::DepartAnticipe>()[q], pop.get<persons::DateDepart>()[q]);
        };
        const auto inaptitude = [&](PersonId q) {
            std::optional<Date> effet;
            for (const PensionId r : pensions_de[q]) {
                if (regime[r] == Regime::Rg && kind[r] == PensionKind::DroitPropre) {
                    effet = pop.get<pensions::Start>()[r];
                }
            }
            return effet_inaptitude(pop.get<persons::DebutInaptitude>()[q], pop.get<persons::DepartAnticipe>()[q], effet);
        };
        FoyerAspa f{.person = p,
                    .partenaire = PersonId::invalid(),
                    .naissance = birth[p],
                    .naissance_partenaire = {},
                    .carriere_longue = carriere_longue(p),
                    .carriere_longue_partenaire = {},
                    .inaptitude = inaptitude(p),
                    .inaptitude_partenaire = {},
                    .pensions = Cents{0},
                    .revenus_activite = Cents{0}};
        const auto compter = [&](PersonId q) {
            const bool suspendue =
                suspensions.en(annee - std::chrono::years{1}, q).contient(std::chrono::December);
            for (const PensionId r : pensions_de[q]) {
                if (!suspendue || !pension_suspendable(regime[r], kind[r])) {
                    f.pensions += amount[r];
                }
            }
            f.revenus_activite += revenus_activite_aspa(ctx, ep, ep_groups[q], annee - std::chrono::years{1});
        };
        compter(p);
        if (const std::optional<PersonId> q = partenaire(p)) {
            f.partenaire = *q;
            f.naissance_partenaire = birth[*q];
            f.carriere_longue_partenaire = carriere_longue(*q);
            f.inaptitude_partenaire = inaptitude(*q);
            compter(*q);
        }
        // Arrivée en France ce jour-là, avec son partenaire : examinée au 1er janvier suivant (EAD-087).
        if (age_examen_aspa(birth[p], calcul) && pop.get<persons::Arrivee>()[p] != calcul) {
            lot.ajouter(f);
        }
    }
    std::vector<unsigned char> failed(n, 0);
    record(lot.executer(ctx, cle), lot, annee, failed, out);
    std::vector<Cents> attendu(n, Cents{0});
    for (std::size_t i = 0; i < lot.size(); ++i) {
        attendu[lot.person(i).value()] = lot.allocation(i);
    }
    const auto& al = pop.table<Allocations>();
    const auto lignes = group_by<allocations::Person>(al, n);
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (!vivant_le(death[p], calcul) || failed[p.value()] != 0) {
            continue;
        }
        Cents servi{0};
        for (const AllocationId r : lignes[p]) {
            if (!al.get<allocations::End>()[r]) {
                servi += al.get<allocations::MonthlyAmount>()[r];
            }
        }
        if (servi != attendu[p.value()]) {
            out.push_back({AuditKind::AllocationMismatch, p, annee});
        }
    }
}

/// Droit à une pension publique de chaque personne partie, au jour de son départ : date du
/// départ s'il est ouvert. Départs de l'année `annee`, ou tous.
std::vector<std::optional<Date>> effets_publics_attendus(const Population& pop, const ContexteRg& ctx, AuditScope scope,
                                                         const ServicesPublics& services,
                                                         std::vector<unsigned char>& failed,
                                                         std::vector<AuditFinding>& out) {
    std::vector<PersonId> person;
    std::vector<Date> dates;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const std::optional<Date> depart = services.depart[p];
        if (depart && (!scope.year || year_of(*depart) == *scope.year)) {
            person.push_back(p);
            dates.push_back(*depart);
        }
    }
    std::vector<DroitPensionFp> droit;
    if (const BatchResult r = droits_publics(ctx, services, person, dates, droit); !r) {
        for (const LegislationFailure& f : r.error()) {
            failed[f.person.value()] = 1;
            out.push_back({AuditKind::Echec, f.person, pop.first_unsimulated_year()});
        }
    }
    std::vector<std::optional<Date>> effet(pop.size<Persons>());
    for (std::size_t i = 0; i < person.size(); ++i) {
        if (droit[i] == DroitPensionFp::Ouvert) {
            effet[person[i].value()] = dates[i];
        }
    }
    return effet;
}

/// Retraités vivants qui ont relevé du régime général, sans pension de ce régime alors qu'ils y avaient le taux plein le
/// 1er janvier de la dernière année passée. À cette date, le module de départ connaissait
/// déjà tout ce que lit cette liquidation : l'effet aurait dû avoir lieu dans l'année.
void audit_effets_oublies(const Population& pop, const ContexteRg& ctx, const FaitsDroitsPropres& droits,
                          std::span<const std::optional<Date>> effet_rg, std::vector<AuditFinding>& out) {
    const auto death = pop.get<persons::DeathDate>();
    const Year annee = pop.first_unsimulated_year() - std::chrono::years{1};
    const Date jan1 = first_day_of(annee);
    std::vector<PersonId> en_attente;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const std::optional<Date> depart = droits.publics.depart[p];
        if (!death[p] && depart && *depart < jan1 && !effet_rg[p.value()] &&
            affilie_au_rg(droits.dr, droits.droits_de[p])) {
            en_attente.push_back(p);
        }
    }
    LotCarrieresRg carrieres{droits.familles, droits.dr};
    for (const PersonId p : en_attente) {
        carrieres.ouvrir(p, jan1, droits.droits_de[p]);
        droits.publics.verser(p, jan1, carrieres);
    }
    std::vector<unsigned char> failed(pop.size<Persons>(), 0);
    record(carrieres.executer(ctx), carrieres, annee, failed, out);
    CarrieresLongues longues = droits.carrieres_longues();
    std::vector<DemandeCarriereLongue> demandes;
    for (const PersonId p : en_attente) {
        demandes.push_back({.person = p, .effet = jan1});
    }
    record(longues.compter_2023(ctx, demandes), carrieres, annee, failed, out);
    LotLiquidationRg liq;
    for (std::size_t i = 0; i < en_attente.size(); ++i) {
        const PersonId p = en_attente[i];
        if (failed[p.value()] == 0) {
            liq.ouvrir(p, droits.birth[p], jan1, carrieres.enfants(i), longues[p]);
            carrieres.verser(i, liq);
            liq.fermer();
        }
    }
    record(liq.executer(ctx), liq, annee, failed, out);
    for (std::size_t k = 0; k < liq.size(); ++k) {
        if (failed[liq.person(k).value()] == 0 && liq.statut(k) == StatutLiquidation::Liquidee &&
            liq.trimestres_decote(k) == Trimestres{0}) {
            out.push_back({AuditKind::EffetRgMismatch, liq.person(k), annee});
        }
    }
}

}  // namespace

std::vector<AuditFinding> audit_legislation(const Population& pop, const ContexteRg& ctx, AuditScope scope,
                                            const std::optional<CleNonRecours>& cle) {
    std::vector<AuditFinding> out;
    const std::size_t n = pop.size<Persons>();
    const Year as_of_year = pop.first_unsimulated_year();
    const auto in_scope = [&](Year y) { return !scope.year || *scope.year == y; };

    const auto ep_groups = group_by<episodes::Person>(pop.table<Episodes>(), n);
    const EpisodeColumns ep{pop.get<episodes::Start>(), pop.get<episodes::End>(), pop.get<episodes::State>(),
                            pop.get<episodes::Wage>(), pop.get<episodes::Quotite>(),
                            SalarieColumns{ctx.salaires, pop.get<episodes::Person>(), pop.get<persons::BirthDate>(),
                                          pop.get<persons::Diploma>(), pop.get<persons::EffetSalaire>()}};
    const auto dr_groups = group_by<droits_rg::Person>(pop.table<DroitsRg>(), n);
    const DroitsRgColumns dr{pop.get<droits_rg::Year>(), pop.get<droits_rg::SalairePorteAuCompte>(),
                             pop.get<droits_rg::TrimestresCotises>(), pop.get<droits_rg::TrimestresAssimiles>(),
              pop.get<droits_rg::TrimestresAvpf>()};

    const auto birth = pop.get<persons::BirthDate>();
    const auto death = pop.get<persons::DeathDate>();
    const auto depart = pop.get<persons::DateDepart>();

    const FamillesRg familles{FamillesColumns{pop.get<persons::Sex>(), birth, death, pop.get<filiations::Parent>(),
                                               pop.get<filiations::Child>(), pop.get<filiations::Upbringing>(),
                                               pop.get<persons::RangAvpf>(), pop.get<persons::Inaptitude>(), pop.get<persons::DebutInaptitude>()}};

    // Clôture du compte au régime général : l'effet de la pension propre, sinon le décès.
    std::vector<std::optional<Date>> effet_rg(n);
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Regime>()[r] == Regime::Rg &&
            pop.get<pensions::Kind>()[r] == PensionKind::DroitPropre) {
            effet_rg[pop.get<pensions::Person>()[r].value()] = pop.get<pensions::Start>()[r];
        }
    }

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
            const std::optional<Date> cloture = cloture_du_compte(effet_rg[p.value()], death[p]);
            const Fenetre compte = fenetre_acquisition(y, cloture, depart[p]);
            lots[k].ajouter(p, bilan(ep, ep_groups[p], compte), cloture,
                            mois_avpf(ctx, familles, p, ep, ep_groups[p], compte),
                            trimestres_invalidite(familles, p, ep, ep_groups[p], compte));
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
                 lot.trimestres_assimiles(i) != dr.trimestres_assimiles[r] ||
                 lot.trimestres_avpf(i) != dr.trimestres_avpf[r])) {
                out.push_back({AuditKind::DroitsRgMismatch, lot.person(i), lot.annee()});
            }
        }
    }

    audit_points(pop, ctx, scope, ep, ep_groups, out);
    audit_services_fp(pop, ctx, scope, ep, ep_groups, out);

    // 2. Pensions : liquidation à la date d'effet, puis revalorisations.
    const auto pn_person = pop.get<pensions::Person>();
    const auto pn_regime = pop.get<pensions::Regime>();
    const auto pn_kind = pop.get<pensions::Kind>();
    const auto pn_start = pop.get<pensions::Start>();
    const auto pn_amount = pop.get<pensions::MonthlyAmount>();
    const auto pn_base = pop.get<pensions::BaseAmount>();
    const auto pn_surcote = pop.get<pensions::SurcoteAmount>();
    const auto pn_base_taux_plein = pop.get<pensions::BaseAmountTauxPlein>();
    const auto pn_minimum = pop.get<pensions::MinimumAmount>();
    const auto pn_amount_at_start = pop.get<pensions::AmountAtStart>();
    std::vector<PensionId> pensions;
    std::vector<unsigned char> failed(n, 0);
    const auto points_de = group_by<droits_agirc_arrco::Person>(pop.table<DroitsAgircArrco>(), n);
    const auto fp_groups = group_by<droits_fp::Person>(pop.table<DroitsFp>(), n);
    const auto unions_de = GroupIndex<PersonId, UnionId>::from_keys(pop.get<unions::PartnerA>(),
                                                                    pop.get<unions::PartnerB>(), n);
    const FaitsMariages mariages{
        .birth = birth,
        .death = death,
        .unions = UnionsColumns{pop.get<unions::PartnerA>(), pop.get<unions::PartnerB>(), pop.get<unions::Start>(),
                                pop.get<unions::End>(), pop.get<unions::MarriageDate>()},
        .unions_de = unions_de};
    const FaitsDroitsPropres droits{
        .birth = birth,
        .debut_activite = pop.get<persons::DebutActivite>(),
        .dr = dr,
        .droits_de = dr_groups,
        .aa = DroitsAgircArrcoColumns{pop.get<droits_agirc_arrco::Year>(),
                                      pop.get<droits_agirc_arrco::PointsTranche1>(),
                                      pop.get<droits_agirc_arrco::PointsTranche2>()},
        .points_de = points_de,
        .familles = familles,
        .publics = ServicesPublics{.fp = {pop.get<droits_fp::Year>(), pop.get<droits_fp::Traitement>(),
                                          pop.get<droits_fp::JoursSedentaires>(), pop.get<droits_fp::JoursActifs>(),
                                          pop.get<droits_fp::Trimestres>(), pop.get<droits_fp::TraitementTempsPlein>(),
                           pop.get<droits_fp::JoursLiquidables>()},
                                   .lignes_de = fp_groups,
                                   .ep = ep,
                                   .episodes_de = ep_groups,
                                   .versant = pop.get<persons::Versant>(),
                                   .depart = depart},
        .mariages = mariages};
    audit_debuts_activite(pop, ctx, scope, droits, out);
    // Une liquidation par personne : la pension du régime général aux dates de ses lignes, la
    // pension publique là où elle est due. Les lignes lues sont ensuite comparées au résultat.
    std::vector<DepartEnRetraite> departs;
    std::vector<std::optional<std::size_t>> rang(n);
    const auto depart_de = [&](PersonId p) -> DepartEnRetraite& {
        if (!rang[p.value()]) {
            rang[p.value()] = departs.size();
            departs.push_back({.person = p, .effet_public = std::nullopt, .effet_rg = std::nullopt});
        }
        return departs[*rang[p.value()]];
    };
    std::vector<std::optional<Date>> publique_attendue =
        effets_publics_attendus(pop, ctx, scope, droits.publics, failed, out);
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (const std::optional<Date>& effet = publique_attendue[p.value()]) {
            depart_de(p).effet_public = effet;
        }
    }
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        const PersonId p = pn_person[r];
        if (pn_kind[r] != PensionKind::DroitPropre || !in_scope(year_of(pn_start[r]))) {
            continue;
        }
        switch (pn_regime[r]) {
            case Regime::Rg:
                pensions.push_back(r);
                depart_de(p).effet_rg = pn_start[r];
                break;
            case Regime::Sre:
            case Regime::Cnracl:
                // Attendue une seule fois, au départ, dans le régime du versant.
                if (publique_attendue[p.value()] == pn_start[r] && pop.get<persons::Versant>()[p] &&
                    regime_du_versant(*pop.get<persons::Versant>()[p]) == pn_regime[r]) {
                    publique_attendue[p.value()].reset();
                    pensions.push_back(r);
                } else if (failed[p.value()] == 0) {
                    out.push_back({AuditKind::PensionPubliqueMismatch, p, year_of(pn_start[r])});
                }
                break;
            case Regime::AgircArrco: break;  // audit_pensions_agirc_arrco
            case Regime::Rafp: break;        // audit_rafp
        }
    }
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (const std::optional<Date>& effet = publique_attendue[p.value()]) {
            out.push_back({AuditKind::PensionPubliqueMismatch, p, year_of(*effet)});
        }
    }
    pensions_deja_servies(pop, ctx, droits, departs, out);
    const ResultatLiquidations liquidations = liquider_droits_propres(ctx, droits, departs);
    for (const EchecLiquidation& e : liquidations.echecs) {
        const PersonId p = e.echec.person;
        const bool refus = e.echec.error == LegislationError::DroitNonOuvert;
        for (const PensionsLiquidees& x : liquidations.pensions) {
            if (x.person == p || !p.is_valid()) {
                const std::optional<Date>& effet = e.appel == LegislationCall::LiquidationFp ? x.effet_public : x.effet_rg;
                out.push_back({refus ? AuditKind::LiquidationRefusee : AuditKind::Echec, x.person,
                               refus && effet ? year_of(*effet) : as_of_year});
            }
        }
    }
    for (const PensionsLiquidees& x : liquidations.pensions) {
        if (!x.valide) {
            failed[x.person.value()] = 1;
        }
    }
    std::vector<MontantsPensionRg> amount(pensions.size());
    for (std::size_t i = 0; i < pensions.size(); ++i) {
        const PensionId r = pensions[i];
        const PensionsLiquidees& x = liquidations.pensions[*rang[pn_person[r].value()]];
        if (!x.valide) {
            continue;
        }
        const bool rg = pn_regime[r] == Regime::Rg;
        const Year effet = year_of(pn_start[r]);
        amount[i] = rg ? x.rg : x.publique->montants;
        if (amount[i].total != pn_amount_at_start[r] ||
            (rg ? x.rg_manquants : x.publique->manquants) != pop.get<pensions::TrimestresManquants>()[r]) {
            out.push_back({AuditKind::PensionAtStartMismatch, x.person, effet});
        }
        // Un effet différé attend le taux plein. L'année du départ, il a été planifié sur une
        // carrière en partie projetée, que les faits ont pu démentir ; ensuite, non.
        const std::optional<Date>& parti = depart[x.person];
        if (rg && parti && year_of(*parti) < effet && x.rg.base != x.rg.base_taux_plein) {
            out.push_back({AuditKind::EffetRgMismatch, x.person, effet});
        }
    }
    // Effets oubliés : seule la dernière année est vérifiée, les autres l'ont été en leur temps.
    if (!scope.year || *scope.year == as_of_year - std::chrono::years{1}) {
        audit_effets_oublies(pop, ctx, droits, effet_rg, out);
    }
    audit_pensions_agirc_arrco(pop, ctx, scope, liquidations.pensions, out);
    audit_rafp(pop, ctx, scope, out);
    audit_progressives(pop, ctx, scope, droits, effet_rg, out);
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
                if (t == kMajorationExceptionnelle + std::chrono::years{1}) {  // contrôlée par audit_reversions
                    amount[i] = majorer(amount[i], pop.get<pensions::MajorationExceptionnelle>()[r]);
                }
                srv.ajouter(p, amount[i], pn_start[r], pop.get<pensions::TotalEn2019>()[r], serie_de(pn_regime[r]));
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
        if (m.base != pn_base[r] || m.surcote != pn_surcote[r] || m.base_taux_plein != pn_base_taux_plein[r] ||
            m.minimum != pn_minimum[r]) {
            out.push_back({AuditKind::PensionComponentsMismatch, p, year_of(pn_start[r])});
        }
    }

    // 3. Réversion.
    const RentesParAnnee publiques = audit_reversions_publiques(pop, ctx, droits, out);
    const RentesParAnnee agirc_arrco = audit_reversions_agirc_arrco(pop, ctx, scope, droits, out);
    NouvellesPensionsRecalculees nouvelles;
    if (const BatchResult r = nouvelles.liquider(pop, ctx, ep, ep_groups, droits); !r) {
        for (const LegislationFailure& f : r.error()) {
            out.push_back({AuditKind::Echec, f.person, as_of_year});
        }
    } else {
        audit_nouvelles_pensions(pop, ctx, scope, nouvelles, out);
        audit_reversions(pop, ctx, scope, ep, ep_groups, droits, publiques, agirc_arrco, std::move(nouvelles), out);
    }

    // 4. Emploi des retraités : réductions et droits en cumul intégral.
    audit_cumul(pop, ctx, scope, ep, ep_groups, droits, out);

    // 5. ASPA : seule la dernière année a encore sa situation dans les tables.
    if (!scope.year || *scope.year == as_of_year - std::chrono::years{1}) {
        if (ctx.non_recours_aspa != nullptr && !cle) {
            out.push_back({AuditKind::Echec, PersonId::invalid(), as_of_year});  // tirages inconnus : rien n'est vérifiable
        } else {
            audit_allocations(pop, ctx, ep, ep_groups, cle.value_or(CleNonRecours{}), out);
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
