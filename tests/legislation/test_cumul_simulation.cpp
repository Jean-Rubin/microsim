// Réduction de la pension d'un retraité qui travaille, dans la simulation (J4 bis, tâche 6) :
// couche d'adaptation (cumul.hpp), table ReductionsCumul, audit et leviers. La règle elle-même est
// testée dans test_cumul.cpp.

#include "support/engine_support.hpp"
#include "support/essai_naif.hpp"
#include "support/person_trajectory.hpp"
#include "support/population_gen.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/departure.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/cumul.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <numeric>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;
using legislation::AuditFinding;
using legislation::AuditKind;
using legislation::EtatPension;
using legislation::PensionPropre;

constexpr rng::Seed kSeed{20'206};
constexpr PersonId kP{0};
constexpr auto kPrive = EpisodeState::EmploymentPrivate;
constexpr auto kRetraite = EpisodeState::Retirement;

constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

EpisodeColumns colonnes(const Population& pop) {
    return {pop.get<episodes::Start>(), pop.get<episodes::End>(), pop.get<episodes::State>(),
            pop.get<episodes::Wage>(), pop.get<episodes::Quotite>()};
}

Population rejouer(Population pop) {
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, reference_legislation(), EngineParams{}, kSeed,
                            rng::Replication{0});
    REQUIRE(r.has_value());
    return std::move(*r);
}

void controler(const Population& pop, const legislation::ContexteRg& ctx = reference_legislation()) {
    CHECK(describe(validate(pop)) == describe({}));
    CHECK(describe(validate_droits(pop)) == describe({}));
    CHECK(legislation::audit_legislation(pop, ctx).empty());
}

std::optional<ReductionCumulId> ligne(const Population& pop, PersonId p, Year y) {
    for (const ReductionCumulId r : pop.table<ReductionsCumul>().row_ids()) {
        if (pop.get<reductions_cumul::Person>()[r] == p && pop.get<reductions_cumul::Year>()[r] == y) {
            return r;
        }
    }
    return std::nullopt;
}

std::optional<PensionId> pension_propre(const Population& pop, PersonId p, Regime regime) {
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Person>()[r] == p && pop.get<pensions::Regime>()[r] == regime &&
            pop.get<pensions::Kind>()[r] == PensionKind::DroitPropre) {
            return r;
        }
    }
    return std::nullopt;
}

MoisCivils mois(unsigned premier, unsigned dernier) {
    MoisCivils m;
    for (unsigned k = premier; k <= dernier; ++k) {
        m.ajouter(month{k});
    }
    return m;
}

}  // namespace

TEST_CASE("cumul : revenus mensuels d'un retraité, d'après ses épisodes", "[fast][legislation][cumul]") {
    // 12 000 € par an : 1 200 000 / 365 = 3 287,67 centimes par jour de 2027. Cumuls au centime.
    Population pop{2030y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1960, 1, 1));
    const Cents salaire{1'200'000};
    add_episode(pop, p, ymd(1980, 1, 1), ymd(2026, 7, 1), kPrive, Cents{9'999'999});
    add_episode(pop, p, ymd(2026, 7, 1), ymd(2027, 3, 10), kRetraite, Cents{0});
    add_episode(pop, p, ymd(2027, 3, 10), ymd(2027, 6, 12), kPrive, salaire);
    add_episode(pop, p, ymd(2027, 6, 12), ymd(2027, 11, 1), kRetraite, Cents{0});
    add_episode(pop, p, ymd(2027, 11, 1), std::nullopt, kPrive, salaire);
    const EpisodeColumns ep = colonnes(pop);
    std::vector<EpisodeId> eps;
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        eps.push_back(e);
    }
    const Date depart = ymd(2026, 7, 1);

    const legislation::RevenusMensuels r = legislation::revenus_mensuels_du_retraite(ep, eps, depart, 2027y, 1.0);
    // 22, 52, 83, 94, puis 124 et 155 jours : 72 329, 170 959, 272 877, 309 041, 407 671, 509 589.
    CHECK(r == legislation::RevenusMensuels{Cents{0}, Cents{0}, Cents{72'329}, Cents{98'630}, Cents{101'918},
                                            Cents{36'164}, Cents{0}, Cents{0}, Cents{0}, Cents{0}, Cents{98'630},
                                            Cents{101'918}});
    // Aucun centime perdu ; en euros courants.
    const auto total = [](const legislation::RevenusMensuels& x) { return std::accumulate(x.begin(), x.end(), Cents{0}); };
    CHECK(total(legislation::revenus_mensuels_du_retraite(ep, eps, depart, 2028y, 1.0)) == salaire);
    CHECK(total(legislation::revenus_mensuels_du_retraite(ep, eps, depart, 2028y, 1.25)) == Cents{1'500'000});
    // Le salaire d'avant le départ ne compte pas, même l'année du départ.
    CHECK(total(legislation::revenus_mensuels_du_retraite(ep, eps, depart, 2026y, 1.0)) == Cents{0});

    CHECK_FALSE(legislation::travaille_apres_le_depart(ep, eps, depart, 2025y));
    CHECK_FALSE(legislation::travaille_apres_le_depart(ep, eps, depart, 2026y));
    CHECK(legislation::travaille_apres_le_depart(ep, eps, depart, 2027y));
    CHECK(legislation::travaille_apres_le_depart(ep, eps, depart, 2029y));
}

TEST_CASE("cumul : le plafond suit le dernier salaire d'avant le départ, à temps complet",
          "[fast][legislation][cumul]") {
    // Retraite le 1/1/2020 à 62 ans, sans la durée : anciennes règles, plafonnées jusqu'à 67 ans,
    // en 2025. Dernier emploi à mi-temps, 24 000 € par an : 4 000 € par mois à temps complet.
    const legislation::ContexteRg& ctx = reference_legislation();
    const macro::IndicesMacro& indices = *ctx.indices;
    const Quotite quotite = GENERATE(Quotite{50}, Quotite{100});
    Population pop{2025y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1957, 12, 15));
    add_episode(pop, p, ymd(1980, 1, 1), ymd(2010, 1, 1), kPrive, Cents{9'000'000});
    add_episode(pop, p, ymd(2010, 1, 1), ymd(2020, 1, 1), kPrive, Cents{2'400'000}, quotite);
    add_episode(pop, p, ymd(2020, 1, 1), ymd(2022, 1, 1), kRetraite, Cents{0});
    add_episode(pop, p, ymd(2022, 1, 1), std::nullopt, kPrive, Cents{3'000'000});
    std::vector<EpisodeId> eps;
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        eps.push_back(e);
    }
    legislation::RetraiteEnEmploi r{.person = p,
                                    .naissance = ymd(1957, 12, 15),
                                    .deces = std::nullopt,
                                    .depart = ymd(2020, 1, 1),
                                    .pensions = {},
                                    .trimestres_manquants = Trimestres{10}};
    const Cents rg{140'000};
    const Cents aa{90'000};
    r.pensions[PensionPropre::RegimeGeneral] = {EtatPension::Prise, ymd(2020, 1, 1), rg};
    r.pensions[PensionPropre::AgircArrco] = {EtatPension::Prise, ymd(2020, 1, 1), aa};
    legislation::LotCumul lot;
    lot.commencer(ctx, 2023y);
    lot.ajouter(r, colonnes(pop), eps);
    REQUIRE(lot.size() == 1);
    REQUIRE(lot.executer(ctx).has_value());
    const legislation::ResultatCumul out = lot.resultat(0);
    CHECK(out.regle == RegleCumul::Anciennes);

    const double coefficient = std::round(1000.0 * indices.prix(2022y) / indices.prix(2018y)) / 1000.0;
    const double dernier = std::round(indices.salaire(2019y) * 2'400'000.0 * 100.0 / quotite.value() / 12.0);
    // SMIC horaire du 1er janvier 2023 : 11,27 € ; 1,6 × 11,27 × 1 820 / 12 = 2 734,85 €.
    const double smic = 1.6 * 1'127.0 * 1'820.0 / 12.0;
    const double plafond = std::max(smic, dernier * coefficient * 0.9825);
    CHECK((plafond > smic) == (quotite == Quotite{50}));
    const legislation::RevenusMensuels revenus =
        legislation::revenus_mensuels_du_retraite(colonnes(pop), eps, r.depart, 2023y, indices.salaire(2023y));
    Cents attendu{0};
    std::int64_t mois_depasses = 0;
    for (const Cents c : revenus) {
        const double exces = static_cast<double>((rg + aa).value()) + 0.9825 * static_cast<double>(c.value()) - plafond;
        attendu += std::min(rg, Cents{std::llround(std::max(0.0, exces))});
        mois_depasses += exces > 0.5 ? 1 : 0;
    }
    REQUIRE(mois_depasses == 12);
    CHECK(out.reductions[PensionPropre::RegimeGeneral] == attendu);
    CHECK(out.reductions[PensionPropre::AgircArrco] == Cents{12 * aa.value()});
    CHECK(out.reduction_base() == attendu);
    CHECK(out.reduction_complementaire() == Cents{12 * aa.value()});
    CHECK(out.revenu == std::accumulate(revenus.begin(), revenus.end(), Cents{0}));
}

TEST_CASE("cumul : le dernier salaire suit le profil par âge", "[fast][legislation][cumul]") {
    // Profil de moitié à 62 ans, l'âge du dernier emploi ; entier à 66 ans, celui de la reprise. Un
    // salaire de 96 000 € avec le profil donne la même réduction qu'un salaire de 48 000 € sans lui.
    const legislation::ContexteRg& ctx = reference_legislation();
    SalaireParams loi;
    loi.profil_ages = {16, 22, 32, 45, 62, 66};
    loi.profil = {0.5, 0.5, 0.5, 0.5, 0.5, 1.0};
    loi.structure.fill(1.0);
    const auto reduction = [&](Cents dernier, const SalaireParams* profil) {
        Population pop{2025y};
        const PersonId p = add_person(pop, add_household(pop), ymd(1957, 12, 15));
        add_episode(pop, p, ymd(2010, 1, 1), ymd(2020, 1, 1), kPrive, dernier);
        add_episode(pop, p, ymd(2020, 1, 1), ymd(2022, 1, 1), kRetraite, Cents{0});
        add_episode(pop, p, ymd(2022, 1, 1), std::nullopt, kPrive, Cents{3'000'000});
        std::vector<EpisodeId> eps;
        for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
            eps.push_back(e);
        }
        legislation::RetraiteEnEmploi r{.person = p,
                                        .naissance = ymd(1957, 12, 15),
                                        .deces = std::nullopt,
                                        .depart = ymd(2020, 1, 1),
                                        .pensions = {},
                                        .trimestres_manquants = Trimestres{10}};
        r.pensions[PensionPropre::RegimeGeneral] = {EtatPension::Prise, ymd(2020, 1, 1), Cents{240'000}};
        EpisodeColumns ep = colonnes(pop);
        ep.salarie = SalarieColumns{profil, pop.get<episodes::Person>(), pop.get<persons::BirthDate>(), {}, {}};
        legislation::LotCumul lot;
        lot.commencer(ctx, 2023y);
        lot.ajouter(r, ep, eps);
        REQUIRE(lot.size() == 1);
        REQUIRE(lot.executer(ctx).has_value());
        return lot.resultat(0).reductions[PensionPropre::RegimeGeneral];
    };
    const Cents attendue = reduction(Cents{4'800'000}, nullptr);
    CHECK(attendue > Cents{0});
    CHECK(reduction(Cents{9'600'000}, &loi) == attendue);
    CHECK(reduction(Cents{9'600'000}, nullptr) < attendue);
}

TEST_CASE("cumul : une retraite progressive commencée avant 2027 garde les anciennes règles",
          "[fast][legislation][cumul]") {
    // Mi-temps de retraite progressive, 18 000 € par an, puis retraite le 1/2/2028 et emploi un an
    // après, à mi-temps aussi.
    const legislation::ContexteRg& ctx = reference_legislation();
    const Date progressive = GENERATE(ymd(2026, 12, 1), ymd(2027, 1, 1));
    const Date depart = ymd(2028, 2, 1);
    Population pop{2030y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1965, 2, 10));
    add_episode(pop, p, ymd(1990, 1, 1), progressive, kPrive, Cents{3'600'000});
    const EpisodeId mi_temps = add_episode(pop, p, progressive, depart, kPrive, Cents{1'800'000}, Quotite{50});
    add_episode(pop, p, depart, ymd(2029, 1, 1), kRetraite, Cents{0});
    add_episode(pop, p, ymd(2029, 1, 1), std::nullopt, kPrive, Cents{1'800'000}, Quotite{50});
    std::vector<EpisodeId> eps;
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        eps.push_back(e);
    }
    const EpisodeColumns ep = colonnes(pop);
    CHECK(emploi_progressif(ep, eps, depart) == mi_temps);
    CHECK(emploi_progressif(ep, eps, std::nullopt) == mi_temps);
    // L'emploi à mi-temps d'un retraité n'en est pas une.
    CHECK_FALSE(emploi_progressif(ep, eps, progressive).has_value());

    legislation::RetraiteEnEmploi r{.person = p,
                                    .naissance = ymd(1965, 2, 10),
                                    .deces = std::nullopt,
                                    .depart = depart,
                                    .pensions = {},
                                    .trimestres_manquants = Trimestres{1}};
    r.pensions[PensionPropre::RegimeGeneral] = {EtatPension::Prise, depart, Cents{100'000}};
    legislation::LotCumul lot;
    lot.commencer(ctx, 2029y);
    lot.ajouter(r, ep, eps);
    REQUIRE(lot.size() == 1);
    REQUIRE(lot.executer(ctx).has_value());
    CHECK(lot.resultat(0).regle ==
          (progressive < ymd(2027, 1, 1) ? RegleCumul::Anciennes : RegleCumul::Nouvelles));
}

TEST_CASE("cumul : personnes sans ligne", "[fast][legislation][cumul]") {
    const legislation::ContexteRg& ctx = reference_legislation();
    Population pop{2030y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1960, 6, 1));
    add_episode(pop, p, ymd(1980, 1, 1), ymd(2025, 1, 1), kPrive, Cents{2'000'000});
    add_episode(pop, p, ymd(2025, 1, 1), ymd(2027, 1, 1), kRetraite, Cents{0});
    add_episode(pop, p, ymd(2027, 1, 1), ymd(2028, 1, 1), kPrive, Cents{2'000'000});
    add_episode(pop, p, ymd(2028, 1, 1), std::nullopt, kRetraite, Cents{0});
    std::vector<EpisodeId> eps;
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        eps.push_back(e);
    }
    const auto lignes = [&](Year annee, PensionPropre pension, legislation::PensionDuRetraite x) {
        legislation::RetraiteEnEmploi r{.person = p,
                                        .naissance = ymd(1960, 6, 1),
                                        .deces = std::nullopt,
                                        .depart = ymd(2025, 1, 1),
                                        .pensions = {},
                                        .trimestres_manquants = Trimestres{0}};
        r.pensions[pension] = x;
        legislation::LotCumul lot;
        lot.commencer(ctx, annee);
        lot.ajouter(r, colonnes(pop), eps);
        REQUIRE(lot.executer(ctx).has_value());
        return lot.size();
    };
    const legislation::PensionDuRetraite prise{EtatPension::Prise, ymd(2025, 1, 1), Cents{100'000}};
    CHECK(lignes(2027y, PensionPropre::RegimeGeneral, prise) == 1);
    CHECK(lignes(2027y, PensionPropre::Publique, prise) == 1);
    // Sans emploi dans l'année ; sans pension de base, prise avant la fin de l'année.
    CHECK(lignes(2026y, PensionPropre::RegimeGeneral, prise) == 0);
    CHECK(lignes(2028y, PensionPropre::RegimeGeneral, prise) == 0);
    CHECK(lignes(2027y, PensionPropre::Rafp, prise) == 0);
    CHECK(lignes(2027y, PensionPropre::RegimeGeneral, {EtatPension::NonDemandee}) == 0);
    CHECK(lignes(2027y, PensionPropre::RegimeGeneral, {EtatPension::Prise, ymd(2028, 1, 1), Cents{100'000}}) == 0);
    CHECK(lignes(2027y, PensionPropre::RegimeGeneral, {EtatPension::Prise, ymd(2027, 12, 1), Cents{100'000}}) == 1);
}

TEST_CASE("cumul : la suspension finit avec l'emploi, et une pension à venir reste à demander",
          "[fast][legislation][cumul]") {
    // Né le 10/1/1962 : l'âge légal est passé en 2028, pas 67 ans. Pension publique de 2 000 € au
    // départ, le 1/1/2028 ; régime général et rente de la RAFP en 2029. Emploi du 1/3 au 15/6/2028.
    const legislation::ContexteRg& ctx = reference_legislation();
    Population pop{2030y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1962, 1, 10));
    add_episode(pop, p, ymd(1990, 1, 1), ymd(2028, 1, 1), EpisodeState::EmploymentFpSedentaire, Cents{2'000'000});
    add_episode(pop, p, ymd(2028, 1, 1), ymd(2028, 3, 1), kRetraite, Cents{0});
    add_episode(pop, p, ymd(2028, 3, 1), ymd(2028, 6, 15), kPrive, Cents{1'000'000});
    add_episode(pop, p, ymd(2028, 6, 15), std::nullopt, kRetraite, Cents{0});
    std::vector<EpisodeId> eps;
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        eps.push_back(e);
    }
    const auto calculer = [&](PensionPropre a_venir) {
        legislation::RetraiteEnEmploi r{.person = p,
                                        .naissance = ymd(1962, 1, 10),
                                        .deces = std::nullopt,
                                        .depart = ymd(2028, 1, 1),
                                        .pensions = {},
                                        .trimestres_manquants = Trimestres{0}};
        r.pensions[PensionPropre::Publique] = {EtatPension::Prise, ymd(2028, 1, 1), Cents{200'000}};
        r.pensions[a_venir] = {EtatPension::Prise, ymd(2029, 1, 1), Cents{50'000}};
        legislation::LotCumul lot;
        lot.commencer(ctx, 2028y);
        lot.ajouter(r, colonnes(pop), eps);
        REQUIRE(lot.executer(ctx).has_value());
        return lot.resultat(0);
    };
    // Suspendue du mois qui suit la reprise au mois où l'emploi finit : avril, mai, juin.
    const legislation::ResultatCumul rg = calculer(PensionPropre::RegimeGeneral);
    CHECK(rg.mois_suspendus == mois(4, 6));
    CHECK(rg.suspension_base() == Cents{600'000});
    // La rente n'est jamais attendue (cumul.catala_fr, « Toutes les pensions prises »).
    const legislation::ResultatCumul rafp = calculer(PensionPropre::Rafp);
    CHECK(rafp.mois_suspendus == MoisCivils{});
    CHECK(rafp.suspension_base() == Cents{0});
}

namespace {

/// Aide-soignante née le 15/6/1965 : privé du 1/10/1986 au 1/1/1998, puis public, départ le
/// 1/1/2028 à 62 ans et demi, catégorie active. Elle travaille du 1/3/2028 à la date
/// d'observation. Le régime général attend ses 67 ans : effet le 1/7/2032.
Population aide_soignante(Year t0) {
    Population pop{t0};
    const PersonId p = add_person(pop, add_household(pop), ymd(1965, 6, 15));
    add_episode(pop, p, ymd(1986, 10, 1), ymd(1998, 1, 1), kPrive, Cents{2'000'000});
    add_episode(pop, p, ymd(1998, 1, 1), ymd(2028, 1, 1), EpisodeState::EmploymentFpActive, Cents{2'000'000});
    add_episode(pop, p, ymd(2028, 1, 1), ymd(2028, 3, 1), kRetraite, Cents{0});
    add_episode(pop, p, ymd(2028, 3, 1), std::nullopt, kPrive, Cents{600'000});
    return rejouer(std::move(pop));
}

}  // namespace

TEST_CASE("cumul : pension publique suspendue tant que le régime général n'est pas demandé (EAD-039)",
          "[fast][legislation][cumul]") {
    const Population pop = aide_soignante(2035y);
    controler(pop);
    const std::optional<PensionId> rg = pension_propre(pop, kP, Regime::Rg);
    const std::optional<PensionId> publique = pension_propre(pop, kP, Regime::Cnracl)
                                                  ? pension_propre(pop, kP, Regime::Cnracl)
                                                  : pension_propre(pop, kP, Regime::Sre);
    REQUIRE((rg && publique));
    CHECK(pop.get<pensions::Start>()[*publique] == ymd(2028, 1, 1));
    CHECK(pop.get<pensions::Start>()[*rg] == ymd(2032, 7, 1));

    // Montant dû de chaque année : celui de la ligne au 1er janvier, d'un rejeu arrêté là.
    const auto du = [&](Year annee) {
        const Population jusque_la = aide_soignante(annee);
        return jusque_la.get<pensions::MonthlyAmount>()[*publique];
    };
    const auto annee = [&](Year y) {
        const std::optional<ReductionCumulId> r = ligne(pop, kP, y);
        REQUIRE(r.has_value());
        CHECK(pop.get<reductions_cumul::Regle>()[*r] == RegleCumul::Nouvelles);
        return *r;
    };
    const auto base = pop.get<reductions_cumul::ReductionBase>();
    const auto suspension = pop.get<reductions_cumul::SuspensionBase>();
    const auto suspendus = pop.get<reductions_cumul::MoisSuspendus>();
    const auto revenu = pop.get<reductions_cumul::Revenu>();

    // 2028 : 63 ans, l'âge légal, le 15 juin (756 mois, fp_ages_durees.csv). Tout le revenu de mars à
    // juin est retenu, puis la pension est suspendue à partir de juillet.
    const ReductionCumulId r28 = annee(2028y);
    CHECK(suspendus[r28] == mois(7, 12));
    CHECK(suspension[r28] == Cents{6 * pop.get<pensions::AmountAtStart>()[*publique].value()});
    // De mars à juin : 122 jours sur 366 de 6 000 €, en euros de 2028.
    const legislation::RevenusMensuels mensuels = [&] {
        const auto eps = group_by<episodes::Person>(pop.table<Episodes>(), 1);
        return legislation::revenus_mensuels_du_retraite(colonnes(pop), eps[kP], ymd(2028, 1, 1), 2028y,
                                                         reference_legislation().indices->salaire(2028y));
    }();
    CHECK(base[r28] == std::accumulate(mensuels.begin(), mensuels.begin() + 6, Cents{0}));
    CHECK(base[r28] > Cents{0});
    CHECK(revenu[r28] == std::accumulate(mensuels.begin(), mensuels.end(), Cents{0}));

    // De 2029 à 2031 : rien n'est servi, donc rien n'est réduit.
    for (const Year y : {2029y, 2030y, 2031y}) {
        CAPTURE(static_cast<int>(y));
        const ReductionCumulId r = annee(y);
        CHECK(suspendus[r] == mois(1, 12));
        CHECK(suspension[r] == Cents{12 * du(y).value()});
        CHECK(base[r] == Cents{0});
        CHECK(revenu[r] > Cents{0});
    }
    // 2032 : le régime général prend effet le 1er juillet, et la pension publique est rétablie le
    // premier jour du mois suivant (D. 161-2-7, III). Ensuite, 67 ans : plus rien.
    const ReductionCumulId r32 = annee(2032y);
    CHECK(suspendus[r32] == mois(1, 7));
    CHECK(base[r32] == Cents{0});
    CHECK(suspension[r32] == Cents{7 * du(2032y).value()});
    for (const Year y : {2033y, 2034y}) {
        const ReductionCumulId r = annee(y);
        CHECK(base[r] + suspension[r] + pop.get<reductions_cumul::ReductionComplementaire>()[r] == Cents{0});
        CHECK(revenu[r] > Cents{0});
    }
    CHECK_FALSE(ligne(pop, kP, 2027y).has_value());
    CHECK(pop.size<ReductionsCumul>() == 7);
}

TEST_CASE("cumul : trimestres manquants à la liquidation", "[fast][legislation][cumul]") {
    // 1986 : trois mois à 20 000 € par an, trois trimestres. Puis quatre par an de 1987 à 2027 :
    // 167 en tout. L'emploi d'après le départ n'y ajoute rien.
    const Population pop = aide_soignante(2035y);
    const auto manquants = pop.get<pensions::TrimestresManquants>();
    std::vector<Trimestres> bases;
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (is_base(pop.get<pensions::Regime>()[r])) {
            bases.push_back(manquants[r]);
        } else {
            CHECK(manquants[r] == Trimestres{0});
        }
    }
    REQUIRE(bases.size() == 2);
    CHECK(pop.get<droits_rg::TrimestresCotises>()[DroitsRgId{0}] == Trimestres{3});
    // Durée requise des natifs de juin 1965 : 168 trimestres pour des services actifs, 171 au régime
    // général (fp_ages_durees.csv, pensions prenant effet à compter du 1/9/2026).
    CHECK(bases[0] == Trimestres{168 - 167});
    CHECK(bases[1] == Trimestres{171 - 167});
}

TEST_CASE("cumul : pensions d'un retraité, prises, à demander ou sans droit", "[fast][legislation][cumul]") {
    // Droits lus dans les tables ; les pensions, elles, sont données. La seconde personne n'a
    // travaillé que pour l'État : ni régime général, ni Agirc-Arrco.
    Population pop{2030y};
    const PersonId a = add_person(pop, add_household(pop), ymd(1965, 6, 15));
    add_episode(pop, a, ymd(1986, 10, 1), ymd(1998, 1, 1), kPrive, Cents{2'000'000});
    add_episode(pop, a, ymd(1998, 1, 1), ymd(2028, 1, 1), EpisodeState::EmploymentFpActive, Cents{2'000'000});
    add_episode(pop, a, ymd(2028, 1, 1), std::nullopt, kRetraite, Cents{0});
    const PersonId b = add_person(pop, add_household(pop), ymd(1965, 6, 15));
    add_episode(pop, b, ymd(1986, 10, 1), ymd(2028, 1, 1), EpisodeState::EmploymentFpActive, Cents{2'000'000});
    add_episode(pop, b, ymd(2028, 1, 1), std::nullopt, kRetraite, Cents{0});
    pop = rejouer(std::move(pop));

    const auto droits_de = group_by<droits_rg::Person>(pop.table<DroitsRg>(), 2);
    const auto points_de = group_by<droits_agirc_arrco::Person>(pop.table<DroitsAgircArrco>(), 2);
    const auto services_de = group_by<droits_fp::Person>(pop.table<DroitsFp>(), 2);
    const auto episodes_de = group_by<episodes::Person>(pop.table<Episodes>(), 2);
    const legislation::FamillesRg familles{legislation::FamillesColumns{
        pop.get<persons::Sex>(), pop.get<persons::BirthDate>(), pop.get<persons::DeathDate>(),
        pop.get<filiations::Parent>(), pop.get<filiations::Child>(), pop.get<filiations::Upbringing>(),
        pop.get<persons::RangAvpf>(), pop.get<persons::Inaptitude>(), pop.get<persons::DebutInaptitude>()}};
    const auto unions_de =
        GroupIndex<PersonId, UnionId>::from_keys(pop.get<unions::PartnerA>(), pop.get<unions::PartnerB>(), 2);
    const legislation::FaitsMariages mariages{
        .birth = pop.get<persons::BirthDate>(),
        .death = pop.get<persons::DeathDate>(),
        .unions = {pop.get<unions::PartnerA>(), pop.get<unions::PartnerB>(), pop.get<unions::Start>(),
                   pop.get<unions::End>(), pop.get<unions::MarriageDate>()},
        .unions_de = unions_de};
    const legislation::FaitsDroitsPropres faits{
        .birth = pop.get<persons::BirthDate>(),
        .debut_activite = pop.get<persons::DebutActivite>(),
        .dr = {pop.get<droits_rg::Year>(), pop.get<droits_rg::SalairePorteAuCompte>(),
               pop.get<droits_rg::TrimestresCotises>(), pop.get<droits_rg::TrimestresAssimiles>(), pop.get<droits_rg::TrimestresAvpf>()},
        .droits_de = droits_de,
        .aa = {pop.get<droits_agirc_arrco::Year>(), pop.get<droits_agirc_arrco::PointsTranche1>(),
               pop.get<droits_agirc_arrco::PointsTranche2>()},
        .points_de = points_de,
        .familles = familles,
        .publics = {.fp = {pop.get<droits_fp::Year>(), pop.get<droits_fp::Traitement>(),
                           pop.get<droits_fp::JoursSedentaires>(), pop.get<droits_fp::JoursActifs>(),
                           pop.get<droits_fp::Trimestres>(),
                           pop.get<droits_fp::TraitementTempsPlein>(), pop.get<droits_fp::JoursLiquidables>()},
                    .lignes_de = services_de,
                    .ep = colonnes(pop),
                    .episodes_de = episodes_de,
                    .versant = pop.get<persons::Versant>(),
                    .depart = pop.get<persons::DateDepart>()},
        .mariages = mariages};
    const auto retraite = [&](PersonId p, const legislation::PensionsPropresRg& propres) {
        return legislation::retraite_en_emploi(p, ymd(2028, 1, 1), std::nullopt, propres, faits);
    };
    const auto montants = [](int total) {
        const Cents c{total};
        return legislation::MontantsPensionRg{c, c, Cents{0}, c};
    };
    const legislation::PensionPropreFp publique{ymd(2028, 1, 1), montants(150'000), Trimestres{1}};

    legislation::PensionsPropresRg attente{2};
    for (const PersonId p : {a, b}) {
        attente.ajouter_publique(p, publique);
        attente.ajouter_rafp(p, {ymd(2028, 1, 1), Cents{0}});  // un capital : aucune rente
    }
    const legislation::RetraiteEnEmploi ra = retraite(a, attente);
    CHECK(ra.pensions[PensionPropre::Publique].etat == EtatPension::Prise);
    CHECK(ra.pensions[PensionPropre::Publique].montant == Cents{150'000});
    CHECK(ra.pensions[PensionPropre::RegimeGeneral].etat == EtatPension::NonDemandee);
    CHECK(ra.pensions[PensionPropre::AgircArrco].etat == EtatPension::NonDemandee);
    CHECK(ra.pensions[PensionPropre::Rafp].etat == EtatPension::SansDroit);
    CHECK(ra.trimestres_manquants == Trimestres{1});
    const legislation::RetraiteEnEmploi rb = retraite(b, attente);
    CHECK(rb.pensions[PensionPropre::RegimeGeneral].etat == EtatPension::SansDroit);
    CHECK(rb.pensions[PensionPropre::AgircArrco].etat == EtatPension::SansDroit);

    // Régime général servi : le plus petit nombre de trimestres manquants, dans les deux sens.
    legislation::PensionsPropresRg servies{2};
    servies.ajouter_publique(a, publique);
    servies.ajouter(a, {.effet = ymd(2030, 1, 1), .montants = montants(40'000), .manquants = Trimestres{4}});
    servies.ajouter_agirc_arrco(a, {Cents{20'000}, Cents{20'000}, Cents{20'000}});
    servies.ajouter_rafp(a, {ymd(2028, 1, 1), Cents{3'000}});
    servies.ajouter_publique(b, publique);
    servies.ajouter(b, {.effet = ymd(2030, 1, 1), .montants = montants(40'000), .manquants = Trimestres{0}});
    const legislation::RetraiteEnEmploi sa = retraite(a, servies);
    CHECK(sa.trimestres_manquants == Trimestres{1});
    CHECK(sa.pensions[PensionPropre::RegimeGeneral].etat == EtatPension::Prise);
    CHECK(sa.pensions[PensionPropre::RegimeGeneral].effet == ymd(2030, 1, 1));
    CHECK(sa.pensions[PensionPropre::RegimeGeneral].montant == Cents{40'000});
    CHECK(sa.pensions[PensionPropre::AgircArrco].etat == EtatPension::Prise);
    CHECK(sa.pensions[PensionPropre::AgircArrco].montant == Cents{20'000});
    CHECK(sa.pensions[PensionPropre::Rafp].etat == EtatPension::Prise);
    CHECK(sa.pensions[PensionPropre::Rafp].montant == Cents{3'000});
    const legislation::RetraiteEnEmploi sb = retraite(b, servies);
    CHECK(sb.trimestres_manquants == Trimestres{0});
    CHECK(sb.pensions[PensionPropre::AgircArrco].etat == EtatPension::SansDroit);  // aucune pension en points
}

TEST_CASE("cumul : l'audit relève chaque écart d'une ligne", "[fast][legislation][cumul][audit]") {
    const Population pop = aide_soignante(2031y);
    REQUIRE(legislation::audit_legislation(pop, reference_legislation()).empty());
    const std::optional<ReductionCumulId> r = ligne(pop, kP, 2029y);
    REQUIRE(r.has_value());
    const auto ecarts = [&](const auto& modifier, legislation::AuditScope scope = {}) {
        Population m = pop;
        modifier(m);
        return legislation::audit_legislation(m, reference_legislation(), scope);
    };
    const std::vector<AuditFinding> attendu{{AuditKind::ReductionCumulMismatch, kP, 2029y}};
    namespace rc = reductions_cumul;
    CHECK(ecarts([&](Population& m) { m.get_mut<rc::Regle>()[*r] = RegleCumul::Anciennes; }) == attendu);
    CHECK(ecarts([&](Population& m) { m.get_mut<rc::Revenu>()[*r] += Cents{1}; }) == attendu);
    CHECK(ecarts([&](Population& m) { m.get_mut<rc::ReductionBase>()[*r] += Cents{1}; }) == attendu);
    CHECK(ecarts([&](Population& m) { m.get_mut<rc::ReductionComplementaire>()[*r] += Cents{1}; }) == attendu);
    CHECK(ecarts([&](Population& m) { m.get_mut<rc::SuspensionBase>()[*r] -= Cents{1}; }) == attendu);
    CHECK(ecarts([&](Population& m) { m.get_mut<rc::MoisSuspendus>()[*r] = mois(1, 11); }) == attendu);
    // Une ligne déplacée : absente d'une année, en trop dans l'autre.
    CHECK(ecarts([&](Population& m) { m.get_mut<rc::Year>()[*r] = 2027y; }) ==
          std::vector<AuditFinding>{{AuditKind::ReductionCumulMismatch, kP, 2027y},
                                    {AuditKind::ReductionCumulMismatch, kP, 2029y}});
    // Un doublon.
    CHECK(ecarts([&](Population& m) { add_reduction_cumul(m, kP, 2029y, Cents{0}, Cents{0}); }) == attendu);
    // Portée d'une année : seules ses lignes.
    const auto change = [&](Population& m) { m.get_mut<rc::Revenu>()[*r] += Cents{1}; };
    CHECK(ecarts(change, legislation::AuditScope::only(2029y)) == attendu);
    CHECK(ecarts(change, legislation::AuditScope::only(2030y)).empty());
    // Les trimestres manquants se contrôlent avec la liquidation.
    const PensionId publique{0};
    CHECK(ecarts([&](Population& m) { m.get_mut<pensions::TrimestresManquants>()[publique] += Trimestres{1}; }) ==
          std::vector<AuditFinding>{{AuditKind::PensionAtStartMismatch, kP, 2028y}});
}

namespace {

struct Compte {
    std::size_t lignes = 0;
    std::size_t anciennes_reduites = 0;
    std::size_t nouvelles_reduites = 0;
    std::size_t complementaires = 0;
    std::size_t suspendues = 0;
    std::size_t entieres = 0;  ///< toute la pension de base de la période est retenue
    std::size_t morts_dans_l_annee = 0;
};

/// Simule année par année et compare chaque ligne aux pensions propres dues dans l'année : la
/// somme des mois dus, du premier mois de l'effet au mois du décès, aux montants de l'année. Ces
/// montants se lisent avant la simulation de l'année pour les pensions en cours, et à l'effet pour
/// les nouvelles.
Compte borner(Population& pop, const EngineParams& params, const legislation::ContexteRg& ctx, Year derniere) {
    const AnnualScheduler registre = make_annual_scheduler(params, ctx);
    Compte c;
    for (Year t = pop.first_unsimulated_year(); t <= derniere; t += years{1}) {
        const std::vector<Cents> avant(pop.get<pensions::MonthlyAmount>().begin(),
                                       pop.get<pensions::MonthlyAmount>().end());
        const std::size_t premiere = pop.size<ReductionsCumul>();
        const auto r = simulate(pop, registre,
                                SimulationOptions{.seed = kSeed,
                                                  .last_year = t,
                                                  .validate = ValidateEachYear::Yes,
                                                  .audit = &ctx});
        REQUIRE(r.has_value());
        std::map<PersonId, std::array<Cents, 2>> dues;  // base, complémentaires
        for (const PensionId x : pop.table<Pensions>().row_ids()) {
            if (pop.get<pensions::Kind>()[x] != PensionKind::DroitPropre) {
                continue;
            }
            const PersonId p = pop.get<pensions::Person>()[x];
            const std::optional<Date> deces = pop.get<persons::DeathDate>()[p];
            std::int64_t mois_dus = 0;
            for (unsigned m = 1; m <= 12; ++m) {
                const Date premier = sys_days{t / month{m} / day{1}};
                mois_dus += premier >= pop.get<pensions::Start>()[x] && (!deces || premier <= *deces) ? 1 : 0;
            }
            const Cents mensuel =
                x.value() < avant.size() ? avant[x.value()] : pop.get<pensions::AmountAtStart>()[x];
            dues[p][is_base(pop.get<pensions::Regime>()[x]) ? 0 : 1] += Cents{mensuel.value() * mois_dus};
        }
        for (const ReductionCumulId x : pop.table<ReductionsCumul>().row_ids()) {
            if (x.value() < premiere) {
                continue;
            }
            const PersonId p = pop.get<reductions_cumul::Person>()[x];
            INFO("personne " << p.value() << ", année " << static_cast<int>(t));
            const Cents base = pop.get<reductions_cumul::ReductionBase>()[x];
            const Cents complementaire = pop.get<reductions_cumul::ReductionComplementaire>()[x];
            const Cents suspension = pop.get<reductions_cumul::SuspensionBase>()[x];
            CHECK(pop.get<reductions_cumul::Year>()[x] == t);
            CHECK(base + suspension <= dues[p][0]);
            CHECK(complementaire <= dues[p][1]);
            const bool nouvelles = pop.get<reductions_cumul::Regle>()[x] == RegleCumul::Nouvelles;
            const std::optional<Date> deces = pop.get<persons::DeathDate>()[p];
            ++c.lignes;
            c.anciennes_reduites += !nouvelles && base > Cents{0} ? 1U : 0U;
            c.nouvelles_reduites += nouvelles && base > Cents{0} ? 1U : 0U;
            c.complementaires += complementaire > Cents{0} ? 1U : 0U;
            c.suspendues += suspension > Cents{0} ? 1U : 0U;
            c.entieres += base + suspension == dues[p][0] ? 1U : 0U;
            c.morts_dans_l_annee += deces && year_of(*deces) == t ? 1U : 0U;
        }
    }
    CHECK(describe(validate_droits(pop)) == describe({}));
    CHECK(legislation::audit_legislation(pop, ctx).empty());
    return c;
}

EngineParams beaucoup_de_reprises() {
    EngineParams params;
    params.cumul_emploi.reprise_annual_rates.fill(0.8);
    params.cumul_emploi.arret_annual_rates.fill(0.4);
    return params;
}

}  // namespace

TEST_CASE("cumul simulé : jamais plus que les pensions propres de la période", "[slow][legislation][cumul][omp]") {
    Population pop = population_avec_agents(kSeed, 225);
    EngineParams params = beaucoup_de_reprises();
    params.departure.module = GENERATE(DepartureModule::TauxPlein, DepartureModule::HasardCale);
    const Compte c = borner(pop, params, reference_legislation(), 2036y);
    UNSCOPED_INFO("lignes " << c.lignes << " ; anciennes réduites " << c.anciennes_reduites << " ; nouvelles "
                            << c.nouvelles_reduites << " ; complémentaires " << c.complementaires << " ; suspendues "
                            << c.suspendues << " ; pension entière " << c.entieres << " ; morts "
                            << c.morts_dans_l_annee);
    CHECK(c.lignes > 500);
    CHECK(c.anciennes_reduites > 20);
    CHECK(c.nouvelles_reduites > 10);
    CHECK(c.complementaires > 10);
    CHECK(c.suspendues > 0);
    CHECK(c.entieres > 0);
    CHECK(c.morts_dans_l_annee > 5);
}

TEST_CASE("cumul simulé : les leviers ne changent que les réductions des nouvelles règles",
          "[slow][legislation][cumul][omp]") {
    EngineParams params = beaucoup_de_reprises();
    const Population initiale = population_avec_agents(kSeed, 180);
    const auto simuler = [&](const legislation::ContexteRg& ctx) {
        Population pop = initiale;
        const auto r = simulate(pop, make_annual_scheduler(params, ctx),
                                SimulationOptions{.seed = kSeed, .last_year = 2032y, .audit = &ctx});
        REQUIRE(r.has_value());
        return pop;
    };
    const Population en_vigueur = simuler(reference_legislation());
    legislation::ReformeCumul reforme;
    const int cas = GENERATE(0, 1, 2);
    CAPTURE(cas);
    if (cas == 0) {
        reforme.date_application = ymd(2100, 1, 1);
    } else if (cas == 1) {
        reforme.coefficient_seuil = Taux{0};
        reforme.part_apres_age_legal = Taux{100'000};
    } else {
        reforme.part_avant_age_legal = Taux{0};
        reforme.part_apres_age_legal = Taux{0};
    }
    const TestLegislation reformee{{}, test_hypotheses(), {}, {}, {}, reforme};
    const Population avec = simuler(reformee.context());
    const auto a = person_records(en_vigueur);
    auto b = person_records(avec);
    REQUIRE(a.size() == b.size());
    std::size_t changees = 0;
    std::size_t nouvelles = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        INFO("personne " << i);
        REQUIRE(a[i].reductions_cumul.size() == b[i].reductions_cumul.size());
        for (std::size_t k = 0; k < a[i].reductions_cumul.size(); ++k) {
            const auto& x = a[i].reductions_cumul[k];
            const auto& y = b[i].reductions_cumul[k];
            CHECK(std::get<2>(x) == std::get<2>(y));  // revenu
            if (std::get<1>(x) == RegleCumul::Anciennes) {
                CHECK((x == y));  // parenthèses : Catch2 ne décompose pas un tuple avec Clang et la libstdc++ 14
                continue;
            }
            ++nouvelles;
            changees += x != y ? 1U : 0U;
            const Cents retenu_a = std::get<3>(x) + std::get<4>(x);
            const Cents retenu_b = std::get<3>(y) + std::get<4>(y);
            switch (cas) {
                case 0: CHECK(std::get<1>(y) == RegleCumul::Anciennes); break;
                case 1: CHECK(retenu_b >= retenu_a); break;
                default: CHECK(retenu_b == Cents{0}); break;
            }
            if (cas > 0) {  // la suspension ne dépend d'aucun de ces leviers
                CHECK(std::get<5>(x) == std::get<5>(y));
                CHECK(std::get<6>(x) == std::get<6>(y));
            }
        }
        // Tout le reste est identique. Seule la date d'application déplace le cumul intégral, donc ses droits
        // et les nouvelles pensions, qui comptent dans les ressources de l'ASPA et d'une réversion révisable.
        b[i].reductions_cumul = a[i].reductions_cumul;
        PersonRecord x = a[i];
        if (cas == 0) {
            const auto a_une_nouvelle = [](const PersonRecord& r) {
                return std::ranges::any_of(r.pensions, [](const auto& y) { return is_nouvelle(std::get<1>(y)); });
            };
            const bool reversion_revisee = a_une_nouvelle(x) || a_une_nouvelle(b[i]);
            for (PersonRecord* r : {&x, &b[i]}) {
                if (reversion_revisee) {
                    std::erase_if(r->pensions, [](const auto& y) {
                        return std::get<0>(y) == Regime::Rg && is_reversion(std::get<1>(y));
                    });
                    std::erase_if(r->droits_reversion, [](const auto& y) { return std::get<1>(y) == Regime::Rg; });
                }
                r->droits_cumul.clear();
                std::erase_if(r->pensions, [](const auto& y) { return is_nouvelle(std::get<1>(y)); });
                std::erase_if(r->droits_reversion, [](const auto& y) { return is_nouvelle(std::get<2>(y)); });
                r->allocations.clear();  // l'ASPA compte la nouvelle pension
            }
        }
        CHECK(x == b[i]);
    }
    CHECK(nouvelles > 10);
    CHECK(changees > 0);
}
