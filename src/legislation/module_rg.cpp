#include "microsim/legislation/module_rg.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/agirc_arrco.hpp"
#include "microsim/legislation/droits_propres.hpp"
#include "microsim/legislation/fonction_publique.hpp"
#include "microsim/legislation/reversion_agirc_arrco.hpp"
#include "microsim/legislation/reversion_rg.hpp"
#include "microsim/table/group_index.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <utility>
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

/// Personnes dont la réversion de t lit la carrière (`FaitsReversion::droits_de`) : les
/// deux partenaires d'une union quand l'un meurt en t (dossiers à ouvrir), les
/// bénéficiaires des dossiers (droits propres à demander) et, tant que le droit est en
/// attente, leurs défunts (assurés morts sans pension). Un oubli est arrêté par l'assertion de GroupIndex.
std::vector<unsigned char> carrieres_de_la_reversion(V v, Year t) {
    const auto death = v.read<persons::DeathDate>();
    std::vector<unsigned char> lues(death.size(), 0);
    const auto meurt = [&](PersonId p) { return death[p] && year_of(*death[p]) == t; };
    for (const UnionId u : v.rows<Unions>()) {
        const PersonId a = v.read<unions::PartnerA>()[u];
        const PersonId b = v.read<unions::PartnerB>()[u];
        if (meurt(a) || meurt(b)) {
            lues[a.value()] = 1;
            lues[b.value()] = 1;
        }
    }
    for (const DroitsReversionId r : v.rows<DroitsReversion>()) {
        const PersonId p = v.read<droits_reversion::Person>()[r];
        if (vivant_le(death[p], first_day_of(t))) {
            lues[p.value()] = 1;
            if (v.read<droits_reversion::Etat>()[r] == EtatDroitReversion::EnAttente) {
                lues[v.read<droits_reversion::Origin>()[r].value()] = 1;
            }
        }
    }
    return lues;
}

/// Réversion de l'année t (3) : dossiers lus dans DroitsReversion, avancés d'un an, puis
/// réécrits. Un échec est journalisé et laisse les tables inchangées.
void reversion(V v, const ContexteRg& ctx, Year t, const EpisodeColumns& ep,
               const GroupIndex<PersonId, EpisodeId>& ep_groups, const GroupIndex<PersonId, DroitsRgId>& dr_groups,
               const FamillesRg& familles, const UnionsColumns& unions, const GroupIndex<PersonId, UnionId>& unions_de) {
    const auto birth = v.read<persons::BirthDate>();
    const auto death = v.read<persons::DeathDate>();
    const std::size_t n = birth.size();

    PensionsPropresRg propres{n};
    {
        const auto person = v.read<pensions::Person>();
        const auto regime = v.read<pensions::Regime>();
        const auto kind = v.read<pensions::Kind>();
        const auto start = v.read<pensions::Start>();
        const auto amount = v.read<pensions::MonthlyAmount>();
        const auto base = v.read<pensions::BaseAmount>();
        const auto surcote = v.read<pensions::SurcoteAmount>();
        const auto base_taux_plein = v.read<pensions::BaseAmountTauxPlein>();
        const auto minimum = v.read<pensions::MinimumAmount>();
        for (const PensionId r : v.rows<Pensions>()) {
            if (kind[r] != PensionKind::DroitPropre) {
                continue;
            }
            switch (regime[r]) {
                case Regime::Rg:
                    propres.ajouter(person[r], PensionPropreRg{.effet = start[r],
                                                               .montants = {amount[r], base[r], surcote[r],
                                                                            base_taux_plein[r], minimum[r]}});
                    break;
                case Regime::AgircArrco:
                    // Sa ligne suit celle du régime général, à la même date d'effet.
                    propres.ajouter_agirc_arrco(person[r], MontantsAgircArrco{amount[r], base[r], base_taux_plein[r]});
                    break;
                case Regime::Sre:
                case Regime::Cnracl:
                case Regime::Rafp:
                    break;  // pas encore dans les ressources de la réversion (tâche 10 de J4)
            }
        }
    }
    const FaitsReversion faits{
        .birth = birth,
        .death = death,
        .unions = unions,
        .unions_de = unions_de,
        .ep = ep,
        .episodes_de = ep_groups,
        .dr = DroitsRgColumns{v.read<droits_rg::Year>(), v.read<droits_rg::SalairePorteAuCompte>(),
                              v.read<droits_rg::TrimestresCotises>(), v.read<droits_rg::TrimestresAssimiles>()},
        .droits_de = dr_groups,
        .familles = familles};

    // Dossiers des bénéficiaires vivants au 1er janvier t, avec la ligne de leur pension.
    std::vector<DossierReversion> dossiers;
    std::vector<DroitsReversionId> lignes;
    std::vector<PensionId> servies;
    {
        const auto person = v.read<droits_reversion::Person>();
        const auto origin = v.read<droits_reversion::Origin>();
        const auto pn_de = GroupIndex<PersonId, PensionId>::from_keys(v.read<pensions::Person>(), n);
        const auto pn_regime = v.read<pensions::Regime>();
        const auto pn_kind = v.read<pensions::Kind>();
        const auto pn_origin = v.read<pensions::Origin>();
        for (const DroitsReversionId r : v.rows<DroitsReversion>()) {
            if (!vivant_le(death[person[r]], first_day_of(t))) {
                continue;
            }
            DossierReversion d{.beneficiaire = person[r],
                               .defunt = origin[r],
                               .etat = v.read<droits_reversion::Etat>()[r],
                               .date_effet = v.read<droits_reversion::DateEffet>()[r],
                               .date_definitive = v.read<droits_reversion::DateDefinitive>()[r],
                               .enfants_eus = v.read<droits_reversion::EnfantsEus>()[r],
                               .duree_assurance = v.read<droits_reversion::DureeAssurance>()[r],
                               .base = v.read<droits_reversion::BaseAmount>()[r],
                               .surcote = v.read<droits_reversion::SurcoteAmount>()[r],
                               .base_taux_plein = v.read<droits_reversion::BaseAmountTauxPlein>()[r],
                               .montant_reduit = v.read<droits_reversion::MontantReduit>()[r]};
            PensionId pension = PensionId::invalid();
            for (const PensionId q : pn_de[person[r]]) {
                if (pn_regime[q] == Regime::Rg && pn_kind[q] == PensionKind::Reversion && pn_origin[q] == origin[r]) {
                    pension = q;
                    d.pension = v.read<pensions::MonthlyAmount>()[q];
                    d.montant = v.read<pensions::BaseAmount>()[q];
                }
            }
            dossiers.push_back(d);
            lignes.push_back(r);
            servies.push_back(pension);
        }
    }

    EchecsReversion echecs = ouvrir_dossiers(ctx, faits, propres, t, {}, dossiers);
    if (echecs.empty()) {
        echecs = avancer_dossiers(ctx, faits, propres, t, dossiers);
    }
    if (!echecs.empty()) {
        for (const LegislationFailure& f : echecs) {
            log_failure(v, t, f.person, LegislationCall::Reversion, f.error);
        }
        return;
    }

    for (std::size_t k = 0; k < dossiers.size(); ++k) {
        const DossierReversion& d = dossiers[k];
        if (k < lignes.size()) {
            const DroitsReversionId r = lignes[k];
            v.write<droits_reversion::Etat>()[r] = d.etat;
            v.write<droits_reversion::DateEffet>()[r] = d.date_effet;
            v.write<droits_reversion::DateDefinitive>()[r] = d.date_definitive;
            v.write<droits_reversion::EnfantsEus>()[r] = d.enfants_eus;
            v.write<droits_reversion::DureeAssurance>()[r] = d.duree_assurance;
            v.write<droits_reversion::BaseAmount>()[r] = d.base;
            v.write<droits_reversion::SurcoteAmount>()[r] = d.surcote;
            v.write<droits_reversion::BaseAmountTauxPlein>()[r] = d.base_taux_plein;
            v.write<droits_reversion::MontantReduit>()[r] = d.montant_reduit;
            v.write<droits_reversion::ServiAnnee>()[r] = d.servi_annee;
        } else {
            v.append<DroitsReversion>(
                Field<droits_reversion::Person>{d.beneficiaire}, Field<droits_reversion::Origin>{d.defunt},
                Field<droits_reversion::Etat>{d.etat}, Field<droits_reversion::DateEffet>{d.date_effet},
                Field<droits_reversion::DateDefinitive>{d.date_definitive},
                Field<droits_reversion::EnfantsEus>{d.enfants_eus},
                Field<droits_reversion::DureeAssurance>{d.duree_assurance}, Field<droits_reversion::BaseAmount>{d.base},
                Field<droits_reversion::SurcoteAmount>{d.surcote},
                Field<droits_reversion::BaseAmountTauxPlein>{d.base_taux_plein},
                Field<droits_reversion::MontantReduit>{d.montant_reduit},
                Field<droits_reversion::ServiAnnee>{d.servi_annee});
        }
        if (k < servies.size() && servies[k].is_valid()) {
            v.write<pensions::MonthlyAmount>()[servies[k]] = d.pension;
            v.write<pensions::BaseAmount>()[servies[k]] = d.montant;
            v.write<pensions::BaseAmountTauxPlein>()[servies[k]] = d.montant;
        } else if (d.date_effet) {
            v.append<Pensions>(Field<pensions::Person>{d.beneficiaire}, Field<pensions::Regime>{Regime::Rg},
                               Field<pensions::Kind>{PensionKind::Reversion}, Field<pensions::Origin>{d.defunt},
                               Field<pensions::Start>{*d.date_effet}, Field<pensions::MonthlyAmount>{d.pension},
                               Field<pensions::AmountAtStart>{d.pension_a_l_effet},
                               Field<pensions::BaseAmount>{d.montant}, Field<pensions::SurcoteAmount>{Cents{0}},
                               Field<pensions::BaseAmountTauxPlein>{d.montant},
                               Field<pensions::MinimumAmount>{Cents{0}},
                               Field<pensions::Points>{CentiPoints{0}}, Field<pensions::Coefficient>{Taux{0}},
                               Field<pensions::PointsMajoration>{CentiPoints{0}}, Field<pensions::End>{std::nullopt});
        }
    }
}

/// Pensions de droit propre à effet_rg : régime général, puis Agirc-Arrco. La réversion
/// compte sur cet ordre des lignes.
void ajouter_pensions(V v, const PensionsLiquidees& x) {
    v.append<Pensions>(Field<pensions::Person>{x.person}, Field<pensions::Regime>{Regime::Rg},
                       Field<pensions::Kind>{PensionKind::DroitPropre}, Field<pensions::Origin>{x.person},
                       Field<pensions::Start>{x.effet_rg}, Field<pensions::MonthlyAmount>{x.rg.total},
                       Field<pensions::AmountAtStart>{x.rg.total}, Field<pensions::BaseAmount>{x.rg.base},
                       Field<pensions::SurcoteAmount>{x.rg.surcote},
                       Field<pensions::BaseAmountTauxPlein>{x.rg.base_taux_plein},
                       Field<pensions::MinimumAmount>{x.rg.minimum},
                       Field<pensions::Points>{CentiPoints{0}}, Field<pensions::Coefficient>{Taux{0}},
                       Field<pensions::PointsMajoration>{CentiPoints{0}}, Field<pensions::End>{std::nullopt});
    if (x.agirc_arrco) {
        const PensionAgircArrco& p = x.agirc_arrco->pension;
        const MontantsAgircArrco& m = x.agirc_arrco->montants;
        v.append<Pensions>(Field<pensions::Person>{x.person}, Field<pensions::Regime>{Regime::AgircArrco},
                           Field<pensions::Kind>{PensionKind::DroitPropre}, Field<pensions::Origin>{x.person},
                           Field<pensions::Start>{x.effet_rg}, Field<pensions::MonthlyAmount>{m.total},
                           Field<pensions::AmountAtStart>{m.total}, Field<pensions::BaseAmount>{m.base},
                           Field<pensions::SurcoteAmount>{Cents{0}},
                           Field<pensions::BaseAmountTauxPlein>{m.base_taux_plein},
                           Field<pensions::MinimumAmount>{Cents{0}},
                           Field<pensions::Points>{p.points}, Field<pensions::Coefficient>{p.coefficient},
                           Field<pensions::PointsMajoration>{p.majoration}, Field<pensions::End>{std::nullopt});
    }
}

/// Réversions Agirc-Arrco de l'année t : une ligne par ouverture, et la fin de celles dont
/// le bénéficiaire se remarie. Un échec est journalisé et laisse les tables inchangées.
void reversion_agirc_arrco(V v, const ContexteRg& ctx, Year t, const FaitsMariages& faits,
                           const FaitsDroitsPropres& droits, std::span<const DatesReversionAgircArrco> dates) {
    if (dates.empty()) {
        return;
    }
    const auto person = v.read<pensions::Person>();
    const auto regime = v.read<pensions::Regime>();
    const auto kind = v.read<pensions::Kind>();
    PensionsPropresAgircArrco propres{faits.birth.size()};
    std::vector<PensionId> servies;
    for (const PensionId r : v.rows<Pensions>()) {
        if (regime[r] != Regime::AgircArrco) {
            continue;
        }
        if (kind[r] == PensionKind::DroitPropre) {
            propres.ajouter(person[r],
                            {v.read<pensions::Start>()[r],
                             PensionAgircArrco{v.read<pensions::Points>()[r], v.read<pensions::Coefficient>()[r],
                                               v.read<pensions::PointsMajoration>()[r]}});
        } else {
            servies.push_back(r);
        }
    }
    const ResultatReversionsAgircArrco r = liquider_reversions_agirc_arrco(ctx, faits, droits, propres, dates);
    for (const LegislationFailure& f : r.echecs) {
        log_failure(v, t, f.person, LegislationCall::ReversionAgircArrco, f.error);
    }
    // Extinctions des pensions déjà servies, avant tout ajout : ajouter une ligne peut
    // déplacer les colonnes, donc invalider les vues prises plus haut.
    {
        const auto origin = v.read<pensions::Origin>();
        auto fin = v.write<pensions::End>();
        auto amount = v.write<pensions::MonthlyAmount>();
        auto base = v.write<pensions::BaseAmount>();
        auto base_taux_plein = v.write<pensions::BaseAmountTauxPlein>();
        for (const ReversionAgircArrco& x : r.reversions) {
            if (!x.extinction || year_of(x.dates.effet) == t) {
                continue;
            }
            for (const PensionId q : servies) {
                if (person[q] == x.dates.beneficiaire && origin[q] == x.dates.defunt) {
                    fin[q] = x.extinction;
                    amount[q] = Cents{0};
                    base[q] = Cents{0};
                    base_taux_plein[q] = Cents{0};
                }
            }
        }
    }
    // Ouvertures de t, éteintes aussitôt après un remariage dans l'année.
    for (const ReversionAgircArrco& x : r.reversions) {
        if (year_of(x.dates.effet) != t) {
            continue;
        }
        const MontantsAgircArrco m = x.extinction ? MontantsAgircArrco{} : x.a_l_effet;
        v.append<Pensions>(
            Field<pensions::Person>{x.dates.beneficiaire}, Field<pensions::Regime>{Regime::AgircArrco},
            Field<pensions::Kind>{PensionKind::Reversion}, Field<pensions::Origin>{x.dates.defunt},
            Field<pensions::Start>{x.dates.effet}, Field<pensions::MonthlyAmount>{m.total},
            Field<pensions::AmountAtStart>{x.a_l_effet.total}, Field<pensions::BaseAmount>{m.base},
            Field<pensions::SurcoteAmount>{Cents{0}}, Field<pensions::BaseAmountTauxPlein>{m.base_taux_plein},
            Field<pensions::MinimumAmount>{Cents{0}}, Field<pensions::Points>{x.pension.points},
            Field<pensions::Coefficient>{x.pension.coefficient}, Field<pensions::PointsMajoration>{x.pension.majoration},
            Field<pensions::End>{x.extinction});
    }
}

/// Montants Agirc-Arrco de l'année t + 1, pour les pensions en cours au 1er janvier.
void service_agirc_arrco(V v, const ContexteRg& ctx, Year t) {
    const Year suivante = t + std::chrono::years{1};
    const Date jan1 = first_day_of(suivante);
    const auto death = v.read<persons::DeathDate>();
    const auto person = v.read<pensions::Person>();
    const auto regime = v.read<pensions::Regime>();
    const auto start = v.read<pensions::Start>();
    const auto points = v.read<pensions::Points>();
    const auto coefficient = v.read<pensions::Coefficient>();
    const auto majoration = v.read<pensions::PointsMajoration>();
    const auto fin = v.read<pensions::End>();
    std::vector<PensionId> rows;
    LotServiceAgircArrco lot;
    for (const PensionId r : v.rows<Pensions>()) {
        if (regime[r] == Regime::AgircArrco && !fin[r] && start[r] < jan1 && vivant_le(death[person[r]], jan1)) {
            rows.push_back(r);
            lot.ajouter(person[r], PensionAgircArrco{points[r], coefficient[r], majoration[r]});
        }
    }
    std::vector<unsigned char> failed(death.size(), 0);
    record(v, t, LegislationCall::ServiceAgircArrco, lot.executer(ctx, suivante), lot, failed);
    auto amount = v.write<pensions::MonthlyAmount>();
    auto base = v.write<pensions::BaseAmount>();
    auto base_taux_plein = v.write<pensions::BaseAmountTauxPlein>();
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (failed[lot.person(i).value()] == 0) {
            const MontantsAgircArrco m = lot.montants(i);
            amount[rows[i]] = m.total;
            base[rows[i]] = m.base;
            base_taux_plein[rows[i]] = m.base_taux_plein;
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
    const auto birth = v.read<persons::BirthDate>();
    const auto death = v.read<persons::DeathDate>();
    // Pensions qui prennent effet dans l'année : date planifiée à la fin de t - 1. Le départ
    // a lieu ce jour-là ou l'a précédé ; un décès, survenu depuis, empêche l'effet.
    const auto planned = v.read<persons::PlannedEffetRg>();
    const auto effet_rg = [&](PersonId p, const std::optional<Date>& depart) -> std::optional<Date> {
        const std::optional<Date> d = planned[p];
        return d && year_of(*d) == t && depart && *depart <= *d && (!death[p] || *death[p] > *d) ? d : std::nullopt;
    };
    std::vector<DepartEnRetraite> departs;
    LotAcquisitionRg acq;
    acq.commencer(ctx, t);
    LotAcquisitionAgircArrco points;
    points.commencer(ctx, t);
    LotAcquisitionFp services;
    services.commencer(ctx, t);
    auto versant = v.write<persons::Versant>();
    for (const PersonId p : v.rows<Persons>()) {
        const auto eps = episodes_depuis(ep, ep_groups[p], annee.debut);
        if (eps.empty() || ep.start[eps.front()] >= annee.fin) {
            continue;
        }
        const std::optional<Date> effet = effet_rg(p, date_de_depart(ep, eps));
        // La ligne existe dès qu'un jour de l'année est hors retraite (validate_droits),
        // même si l'arrêt du compte n'en retient aucun.
        const BilanAnnuel b = bilan(ep, eps, annee);
        if (b.actif()) {
            acq.ajouter(p, bilan(ep, eps, fenetre_acquisition(t, cloture_du_compte(effet, death[p]))));
        }
        // Le dernier emploi peut être antérieur à l'année : toute la carrière est passée.
        const ChomageIndemnise chomage = b.jours_en(EpisodeState::UnemploymentCompensated) > Jours{0}
                                             ? chomage_apres_emploi(ep, ep_groups[p], Emploi::Prive, annee)
                                             : ChomageIndemnise{};
        if (acquiert_agirc_arrco(b, chomage)) {
            points.ajouter(p, b, chomage);
        }
        if (acquiert_fonction_publique(b)) {
            const std::optional<VersantFp> connu = versant[p];
            services.ajouter(p, connu ? *connu : tirer_versant(yctx.seed, yctx.replication, p, ctx.parts_fp), b);
        }
        if (effet) {
            departs.push_back({.person = p, .effet_rg = *effet});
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

    std::vector<unsigned char> points_failed(n, 0);
    record(v, t, LegislationCall::AcquisitionAgircArrco, points.executer(ctx), points, points_failed);
    for (std::size_t i = 0; i < points.size(); ++i) {
        const PersonId p = points.person(i);
        if (points_failed[p.value()] == 0) {
            const PointsAgircArrco a = points.points(i);
            v.append<DroitsAgircArrco>(Field<droits_agirc_arrco::Person>{p}, Field<droits_agirc_arrco::Year>{t},
                                       Field<droits_agirc_arrco::PointsTranche1>{a.tranche_1},
                                       Field<droits_agirc_arrco::PointsTranche2>{a.tranche_2});
        }
    }

    std::vector<unsigned char> services_failed(n, 0);
    record(v, t, LegislationCall::AcquisitionFp, services.executer(ctx), services, services_failed);
    for (std::size_t i = 0; i < services.size(); ++i) {
        const PersonId p = services.person(i);
        if (services_failed[p.value()] == 0) {
            const ServicesFp a = services.services(i);
            versant[p] = services.versant(i);
            v.append<DroitsFp>(Field<droits_fp::Person>{p}, Field<droits_fp::Year>{t},
                               Field<droits_fp::Traitement>{a.traitement},
                               Field<droits_fp::JoursSedentaires>{a.sedentaires},
                               Field<droits_fp::JoursActifs>{a.actifs}, Field<droits_fp::Trimestres>{a.trimestres});
        }
    }

    // 2. Liquidation des pensions prenant effet en t, sur toutes les lignes de droits (après l'ajout).
    // Carrières lues : celles des départs, et des défunts dont une réversion s'ouvre.
    const UnionsColumns unions{v.read<unions::PartnerA>(), v.read<unions::PartnerB>(), v.read<unions::Start>(),
                               v.read<unions::End>(), v.read<unions::MarriageDate>()};
    const auto unions_de = GroupIndex<PersonId, UnionId>::from_keys(unions.a, unions.b, n);
    const FaitsMariages mariages{.birth = birth, .death = death, .unions = unions, .unions_de = unions_de};
    const std::vector<DatesReversionAgircArrco> reversions_aa =
        dater_reversions_agirc_arrco(mariages, annee.debut, annee.fin);
    std::vector<unsigned char> carrieres = carrieres_de_la_reversion(v, t);
    std::vector<unsigned char> avec_points(n, 0);
    for (const DepartEnRetraite& d : departs) {
        carrieres[d.person.value()] = 1;
        avec_points[d.person.value()] = 1;
    }
    for (const DatesReversionAgircArrco& d : reversions_aa) {
        carrieres[d.defunt.value()] = 1;
        avec_points[d.defunt.value()] = 1;
    }
    const auto dr_groups =
        GroupIndex<PersonId, DroitsRgId>::from_keys(v.read<droits_rg::Person>(), std::move(carrieres));
    const FamillesRg familles{FamillesColumns{v.read<persons::Sex>(), birth, death, v.read<filiations::Parent>(),
                                               v.read<filiations::Child>(), v.read<filiations::Upbringing>()}};
    const auto points_de = GroupIndex<PersonId, DroitsAgircArrcoId>::from_keys(v.read<droits_agirc_arrco::Person>(),
                                                                               std::move(avec_points));
    const FaitsDroitsPropres faits{
        .birth = birth,
        .dr = DroitsRgColumns{v.read<droits_rg::Year>(), v.read<droits_rg::SalairePorteAuCompte>(),
                              v.read<droits_rg::TrimestresCotises>(), v.read<droits_rg::TrimestresAssimiles>()},
        .droits_de = dr_groups,
        .aa = DroitsAgircArrcoColumns{v.read<droits_agirc_arrco::PointsTranche1>(),
                                      v.read<droits_agirc_arrco::PointsTranche2>()},
        .points_de = points_de,
        .familles = familles};
    if (!departs.empty()) {
        // Acquisition de t en échec : carrière incomplète, pas de liquidation.
        std::erase_if(departs, [&](const DepartEnRetraite& d) {
            return failed[d.person.value()] != 0 || points_failed[d.person.value()] != 0;
        });
        const ResultatLiquidations r = liquider_droits_propres(ctx, faits, departs);
        for (const EchecLiquidation& e : r.echecs) {
            log_failure(v, t, e.echec.person, e.appel, e.echec.error);
        }
        for (const PensionsLiquidees& x : r.pensions) {
            if (x.valide) {
                ajouter_pensions(v, x);
            }
        }
    }

    // 3. Réversion : régime général, puis Agirc-Arrco. Aucune ne lit l'autre.
    reversion(v, ctx, t, ep, ep_groups, dr_groups, familles, unions, unions_de);
    reversion_agirc_arrco(v, ctx, t, mariages, faits, reversions_aa);

    // 4. Service au 1er janvier t+1.
    const auto pn_person = v.read<pensions::Person>();
    const auto pn_regime = v.read<pensions::Regime>();
    const auto pn_kind = v.read<pensions::Kind>();
    const auto pn_start = v.read<pensions::Start>();
    auto amount = v.write<pensions::MonthlyAmount>();
    auto base = v.write<pensions::BaseAmount>();
    auto surcote = v.write<pensions::SurcoteAmount>();
    auto base_taux_plein = v.write<pensions::BaseAmountTauxPlein>();
    auto minimum = v.write<pensions::MinimumAmount>();
    std::vector<PensionId> rows;
    LotServiceRg srv;
    for (const PensionId r : v.rows<Pensions>()) {
        const PersonId p = pn_person[r];
        if (pn_regime[r] == Regime::Rg && pn_kind[r] == PensionKind::DroitPropre && pn_start[r] < annee.fin &&
            vivant_le(death[p], annee.fin)) {
            rows.push_back(r);
            srv.ajouter(p, MontantsPensionRg{amount[r], base[r], surcote[r], base_taux_plein[r], minimum[r]}, pn_start[r]);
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
            minimum[rows[i]] = m.minimum;
        }
    }
    service_agirc_arrco(v, ctx, t);
}

}  // namespace microsim::legislation
