// Pensions d'une retraite progressive dans la simulation (J4 bis, tâche 9) : ouverture, service, fin,
// pension complète, décès. La règle elle-même est testée dans test_retraite_progressive.cpp ; le choix
// et l'emploi, dans tests/engine/test_progressive.cpp.

#include "support/engine_support.hpp"
#include "support/essai_naif.hpp"
#include "support/faits_population.hpp"
#include "support/population_gen.hpp"
#include "support/test_scale.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/legislation/adaptation_rg.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/droits_propres.hpp"
#include "microsim/legislation/progressive.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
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
using legislation::PensionsLiquidees;

constexpr rng::Seed kSeed{20'210};
constexpr PersonId kP{0};
constexpr auto kPrive = EpisodeState::EmploymentPrivate;
constexpr auto kPublic = EpisodeState::EmploymentFpSedentaire;

constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

Population rejouer(Population pop) {
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, reference_legislation(), DepartureParams{}, kSeed,
                            rng::Replication{0});
    REQUIRE(r.has_value());
    return std::move(*r);
}

void controler(const Population& pop) {
    CHECK(describe(validate(pop)) == describe({}));
    CHECK(describe(validate_droits(pop)) == describe({}));
    CHECK(legislation::audit_legislation(pop, reference_legislation()).empty());
}

std::optional<PensionId> pension(const Population& pop, PersonId p, Regime regime, PensionKind kind) {
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Person>()[r] == p && pop.get<pensions::Regime>()[r] == regime &&
            pop.get<pensions::Kind>()[r] == kind) {
            return r;
        }
    }
    return std::nullopt;
}

std::optional<PensionId> fraction(const Population& pop, PersonId p, Regime regime) {
    return pension(pop, p, regime, PensionKind::Progressive);
}

/// Montant d'un régime en annuités, revalorisé au 1er janvier de `t`.
Cents revalorise(Cents m, Date effet, Year t) {
    legislation::LotServiceRg lot;
    lot.ajouter(kP, legislation::montant_seul(m), effet);
    REQUIRE(lot.executer(reference_legislation(), t).has_value());
    return lot.montants(0).total;
}

/// Fraction servie, à la main : (100 % − quotité) du montant entier, au centime le plus proche.
Cents part(Cents entier, Quotite q) { return Cents{(entier.value() * (100 - q.value()) + 50) / 100}; }

/// Une carrière : emploi privé jusqu'à un éventuel recrutement, puis public ; à partir de `d`, le
/// même emploi à la quotité, jusqu'à `fin`.
struct Carriere {
    Date naissance = ymd(1966, 2, 10);
    Date debut = ymd(1986, 1, 1);
    std::optional<Date> recrutement = std::nullopt;
    Cents salaire{2'400'000};
    std::optional<Date> d = std::nullopt;
    Quotite quotite{60};
    std::optional<Date> fin = std::nullopt;
};

/// Ajoute la personne et cette carrière. Rien après `fin`, que l'appelant complète.
PersonId ajouter(Population& pop, const Carriere& c) {
    const PersonId p = add_person(pop, add_household(pop), c.naissance);
    const EpisodeState etat = c.recrutement ? kPublic : kPrive;
    if (c.recrutement) {
        add_episode(pop, p, c.debut, *c.recrutement, kPrive, c.salaire);
    }
    add_episode(pop, p, c.recrutement.value_or(c.debut), c.d ? c.d : c.fin, etat, c.salaire);
    if (c.d) {
        add_episode(pop, p, *c.d, c.fin, etat, salaire_a_la_quotite(c.salaire, c.quotite), c.quotite);
    }
    return p;
}

/// Liquidation provisoire de cette carrière si l'emploi cessait le jour `cessation`, en
/// inactivité : la référence des droits arrêtés à l'effet `d`. Le rejeu, qui ne connaît pas cet effet,
/// valide d'après le salaire seul : l'année de `d` est ramenée ici à un trimestre par trimestre civil
/// entier avant l'effet (circulaire CNAV n° 2018-04, § 3.2).
PensionsLiquidees si_l_emploi_cessait(Carriere c, Date cessation, Date d, bool publique) {
    c.d = std::nullopt;
    c.fin = cessation;
    Population pop{year_of(d) + years{1}};
    const PersonId p = ajouter(pop, c);
    add_episode(pop, p, cessation, std::nullopt, EpisodeState::Inactivity, Cents{0});
    pop = rejouer(std::move(pop));
    const Trimestres civils{(static_cast<int>(static_cast<unsigned>(year_month_day{d}.month())) - 1) / 3};
    for (const DroitsRgId r : pop.table<DroitsRg>().row_ids()) {
        if (pop.get<droits_rg::Year>()[r] == year_of(d)) {
            Trimestres& cotises = pop.get_mut<droits_rg::TrimestresCotises>()[r];
            cotises = std::min(cotises, civils);
        }
    }
    const FaitsPopulation f{pop};
    const legislation::DepartEnRetraite demande{.person = p,
                                                .effet_public = publique ? std::optional{d} : std::nullopt,
                                                .effet_rg = d,
                                                .progressive = c.quotite};
    const legislation::ResultatLiquidations r =
        legislation::liquider_droits_propres(reference_legislation(), f.faits, std::span{&demande, 1});
    REQUIRE(r.echecs.empty());
    return r.pensions.front();
}

}  // namespace

TEST_CASE("retraite progressive simulée : droits de l'année arrêtés à l'effet", "[fast][legislation][progressive]") {
    // L'emploi continue : la ligne de l'année va jusqu'au 31 décembre, mais la liquidation provisoire
    // s'arrête à l'effet. Même résultat que si l'emploi avait cessé : le premier jour du trimestre
    // civil pour le régime général, le jour de l'effet pour les points et les services publics.
    const Date d = GENERATE(ymd(2026, 3, 1), ymd(2026, 6, 1), ymd(2026, 7, 1), ymd(2026, 12, 1), ymd(2027, 1, 1));
    const bool publique = GENERATE(false, true);
    INFO("effet le " << static_cast<unsigned>(year_month_day{d}.month()) << "/" << static_cast<int>(year_of(d))
                     << (publique ? ", polypensionné" : ", privé"));
    const Carriere c{.recrutement = publique ? std::optional{ymd(2001, 6, 1)} : std::nullopt, .d = d};
    Population avant{year_of(d) + years{1}};
    const PersonId p = ajouter(avant, c);
    const Population pop = rejouer(std::move(avant));
    controler(pop);

    const PensionsLiquidees au_jour = si_l_emploi_cessait(c, d, d, publique);
    const PensionsLiquidees au_trimestre =
        publique ? au_jour : si_l_emploi_cessait(c, legislation::arret_du_compte(d), d, false);
    const Year t = year_of(d) + years{1};
    const auto verifier = [&](Regime regime, Cents entier, Cents entier_en_t, Cents plancher) {
        const std::optional<PensionId> r = fraction(pop, p, regime);
        REQUIRE(r.has_value());
        CHECK(pop.get<pensions::Start>()[*r] == d);
        CHECK(pop.get<pensions::AmountAtStart>()[*r].value() == part(entier, c.quotite).value());
        CHECK(pop.get<pensions::MontantEntier>()[*r].value() == entier_en_t.value());
        CHECK(pop.get<pensions::Plancher>()[*r] == revalorise(plancher, d, t));
        CHECK_FALSE(pop.get<pensions::End>()[*r].has_value());
    };
    CHECK(au_trimestre.servies->rg == part(au_trimestre.rg.total, c.quotite));
    verifier(Regime::Rg, au_trimestre.rg.total, revalorise(au_trimestre.rg.total, d, t), au_trimestre.rg_sans_majoration);
    // Agirc-Arrco : les points du jour de l'effet, et la minoration des trimestres du régime général.
    REQUIRE(au_jour.agirc_arrco.has_value());
    const legislation::PensionAgircArrco points{au_jour.agirc_arrco->pension.points,
                                                au_trimestre.agirc_arrco->pension.coefficient,
                                                au_jour.agirc_arrco->pension.majoration};
    const auto valeur = [&](Year y) {
        legislation::LotServiceAgircArrco lot;
        lot.ajouter(p, points);
        REQUIRE(lot.executer(reference_legislation(), y).has_value());
        return lot.montants(0).total;
    };
    verifier(Regime::AgircArrco, valeur(year_of(d)), valeur(t), Cents{0});
    CHECK(pop.get<pensions::Points>()[*fraction(pop, p, Regime::AgircArrco)] == points.points);
    CHECK(pop.get<pensions::Coefficient>()[*fraction(pop, p, Regime::AgircArrco)] == points.coefficient);
    std::size_t lignes = 2;
    if (publique) {
        REQUIRE(au_jour.publique.has_value());
        verifier(au_jour.publique->regime, au_jour.publique->montants.total,
                 revalorise(au_jour.publique->montants.total, d, t), Cents{0});
        ++lignes;
    }
    CHECK(pop.size<Pensions>() == lignes);  // ni RAFP ni pension complète

    // Contre-épreuve : avec la ligne de l'année entière, la pension serait plus élevée. En décembre, le
    // mois de plus ne fait pas un trimestre de services publics.
    const FaitsPopulation f{pop};
    const legislation::DepartEnRetraite demande{
        .person = p, .effet_public = publique ? std::optional{d} : std::nullopt, .effet_rg = d, .progressive = c.quotite};
    const legislation::ResultatLiquidations entiere =
        legislation::liquider_droits_propres(reference_legislation(), f.faits, std::span{&demande, 1});
    REQUIRE(entiere.echecs.empty());
    const Cents annee_entiere = publique ? entiere.pensions[0].publique->montants.total
                                         : entiere.pensions[0].agirc_arrco->montants.total;
    if (!publique || d != ymd(2026, 12, 1)) {
        CHECK(annee_entiere > (publique ? au_jour.publique->montants.total : valeur(year_of(d))));
    }
}

TEST_CASE("retraite progressive simulée : le montant entier est revalorisé, puis la fraction s'applique",
          "[fast][legislation][progressive]") {
    // Salaires et quotités variés : revaloriser la fraction donnerait souvent un centime de moins ou
    // de plus.
    constexpr int kN = 40;
    const Date d = ymd(2026, 4, 1);
    const auto population = [&](Year t0) {
        Population pop{t0};
        for (int i = 0; i < kN; ++i) {
            ajouter(pop, {.recrutement = i % 2 == 0 ? std::optional{ymd(1998, 9, 1)} : std::nullopt,
                          .salaire = Cents{1'500'000 + 61'357 * i},
                          .d = d,
                          .quotite = Quotite{static_cast<std::int8_t>(40 + i)}});
        }
        return rejouer(std::move(pop));
    };
    Population avant = population(2027y);
    std::size_t ecarts = 0;
    std::size_t publiques = 0;
    for (const Year t : {2028y, 2029y}) {
        const Population pop = population(t);
        controler(pop);
        REQUIRE(pop.size<Pensions>() == avant.size<Pensions>());
        for (const PensionId r : pop.table<Pensions>().row_ids()) {
            REQUIRE(pop.get<pensions::Kind>()[r] == PensionKind::Progressive);
            const Quotite q{static_cast<std::int8_t>(40 + static_cast<int>(pop.get<pensions::Person>()[r].value()))};
            const Regime regime = pop.get<pensions::Regime>()[r];
            const Cents entier = pop.get<pensions::MontantEntier>()[r];
            const Cents servie = pop.get<pensions::MonthlyAmount>()[r];
            CHECK(servie == part(entier, q));
            CHECK(pop.get<pensions::BaseAmount>()[r] == servie);
            if (regime == Regime::AgircArrco) {
                legislation::LotServiceAgircArrco lot;
                lot.ajouter(kP, {pop.get<pensions::Points>()[r], pop.get<pensions::Coefficient>()[r],
                                 pop.get<pensions::PointsMajoration>()[r]});
                REQUIRE(lot.executer(reference_legislation(), t).has_value());
                CHECK(entier == lot.montants(0).total);
                continue;
            }
            CHECK(entier == revalorise(avant.get<pensions::MontantEntier>()[r], d, t));
            CHECK(entier > avant.get<pensions::MontantEntier>()[r]);
            CHECK(pop.get<pensions::Plancher>()[r] == revalorise(avant.get<pensions::Plancher>()[r], d, t));
            ecarts += servie != revalorise(avant.get<pensions::MonthlyAmount>()[r], d, t) ? 1U : 0U;
            publiques += regime != Regime::Rg ? 1U : 0U;
        }
        avant = pop;
    }
    CHECK(ecarts > 5);
    CHECK(publiques == kN);
}

TEST_CASE("retraite progressive simulée : la fraction s'éteint avec l'emploi, le plancher reste",
          "[fast][legislation][progressive]") {
    const Date d = ymd(2026, 6, 1);
    struct Cas {
        Date fin;                    ///< dernier emploi à temps partiel
        EpisodeState ensuite;
        std::optional<Date> deces;
        std::optional<Date> extinction;
    };
    const Cas cas = GENERATE(
        // R5 : emploi perdu le 15/3/2028, plus rien dès le 1er avril.
        Cas{ymd(2028, 3, 15), EpisodeState::UnemploymentCompensated, std::nullopt, ymd(2028, 4, 1)},
        Cas{ymd(2028, 4, 1), EpisodeState::UnemploymentCompensated, std::nullopt, ymd(2028, 4, 1)},
        Cas{ymd(2028, 3, 2), EpisodeState::Inactivity, std::nullopt, ymd(2028, 4, 1)},
        Cas{ymd(2028, 12, 20), EpisodeState::Inactivity, std::nullopt, ymd(2029, 1, 1)},
        // Un autre emploi, à temps complet : la fraction est supprimée.
        Cas{ymd(2028, 3, 15), kPrive, std::nullopt, ymd(2028, 4, 1)},
        // Dès le premier mois.
        Cas{ymd(2026, 6, 10), EpisodeState::Inactivity, std::nullopt, ymd(2026, 7, 1)},
        // Mort avant la fin du mois, ou le jour même où la fraction s'éteint, ou en emploi.
        Cas{ymd(2028, 3, 15), EpisodeState::Inactivity, ymd(2028, 3, 25), std::nullopt},
        Cas{ymd(2028, 3, 15), EpisodeState::Inactivity, ymd(2028, 4, 1), ymd(2028, 4, 1)},
        Cas{ymd(2028, 3, 15), EpisodeState::Retirement, ymd(2028, 3, 15), std::nullopt});
    const Carriere c{.recrutement = GENERATE(std::optional<Date>{}, std::optional{ymd(2001, 6, 1)}), .d = d, .fin = cas.fin};
    Population pop{2029y};
    const PersonId p = ajouter(pop, c);
    if (cas.deces) {
        pop.get_mut<persons::DeathDate>()[p] = cas.deces;
    }
    if (cas.deces != cas.fin) {
        add_episode(pop, p, cas.fin, cas.deces, cas.ensuite, cas.ensuite == kPrive ? c.salaire : Cents{0});
    }
    pop = rejouer(std::move(pop));
    controler(pop);
    std::size_t fractions = 0;
    Cents plancher{0};
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        REQUIRE(pop.get<pensions::Kind>()[r] == PensionKind::Progressive);
        ++fractions;
        CHECK(pop.get<pensions::End>()[r] == cas.extinction);
        CHECK((pop.get<pensions::MonthlyAmount>()[r] == Cents{0}) == cas.extinction.has_value());
        CHECK((pop.get<pensions::MontantEntier>()[r] == Cents{0}) == cas.extinction.has_value());
        CHECK(pop.get<pensions::AmountAtStart>()[r] > Cents{0});
        plancher += pop.get<pensions::Plancher>()[r];
    }
    CHECK(fractions == (c.recrutement ? 3U : 2U));
    // Le plancher suit les revalorisations tant que l'assuré vit, fraction servie ou non.
    const PensionsLiquidees x = c.recrutement ? si_l_emploi_cessait(c, d, d, true)
                                              : si_l_emploi_cessait(c, legislation::arret_du_compte(d), d, false);
    Cents attendu = x.rg_sans_majoration;
    for (Year t = 2027y; t <= (cas.deces ? 2028y : 2029y); t += years{1}) {
        attendu = revalorise(attendu, d, t);
    }
    CHECK(plancher == attendu);
}

TEST_CASE("retraite progressive simulée : pension complète, son plancher et la fin de la fraction",
          "[fast][legislation][progressive]") {
    // Vingt bonnes années, puis du chômage : déjà le taux plein. Les années à temps partiel entrent dans
    // les vingt-cinq meilleures, et le salaire annuel moyen baisse (R3).
    const Date d = ymd(2026, 6, 1);
    const Date depart = ymd(2030, 1, 1);
    const bool perte = GENERATE(false, true);  // l'emploi à temps partiel est perdu en 2028
    Population pop{2031y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1966, 2, 10));
    add_episode(pop, p, ymd(1983, 1, 1), ymd(2003, 1, 1), kPrive, Cents{3'000'000});
    add_episode(pop, p, ymd(2003, 1, 1), ymd(2025, 7, 1), EpisodeState::UnemploymentCompensated, Cents{0});
    add_episode(pop, p, ymd(2025, 7, 1), d, kPrive, Cents{900'000});
    const Date fin = perte ? ymd(2028, 3, 15) : depart;
    add_episode(pop, p, d, fin, kPrive, Cents{450'000}, Quotite{50});
    if (perte) {
        add_episode(pop, p, fin, depart, EpisodeState::Inactivity, Cents{0});
    }
    add_episode(pop, p, depart, std::nullopt, EpisodeState::Retirement, Cents{0});
    pop = rejouer(std::move(pop));
    controler(pop);
    const std::optional<PensionId> provisoire = fraction(pop, p, Regime::Rg);
    const std::optional<PensionId> complete = pension(pop, p, Regime::Rg, PensionKind::DroitPropre);
    REQUIRE(provisoire.has_value());
    REQUIRE(complete.has_value());
    CHECK(pop.get<pensions::Start>()[*complete] == depart);
    CHECK(pop.get<pensions::End>()[*provisoire] == (perte ? ymd(2028, 4, 1) : depart));
    CHECK(pop.get<pensions::Plancher>()[*provisoire] == Cents{0});  // il ne sert plus

    // Plancher : montant provisoire entier, revalorisé aux 1ers janvier 2027 à 2030.
    const FaitsPopulation f{pop};
    const legislation::PeriodeProgressive periode{.person = p, .effet = d, .quotite = Quotite{50}, .fin_emploi = fin};
    const legislation::ResultatLiquidations r = legislation::liquider_progressives(
        reference_legislation(), f.faits, pop.get<droits_agirc_arrco::Year>(), 2026y, std::span{&periode, 1});
    REQUIRE(r.echecs.empty());
    Cents plancher = r.pensions[0].rg_sans_majoration;
    for (Year t = 2027y; t <= 2030y; t += years{1}) {
        plancher = revalorise(plancher, d, t);
    }
    // Sans plancher, la pension serait plus faible.
    const legislation::DepartEnRetraite sans{.person = p, .effet_public = std::nullopt, .effet_rg = depart};
    const legislation::ResultatLiquidations libre =
        legislation::liquider_droits_propres(reference_legislation(), f.faits, std::span{&sans, 1});
    REQUIRE(libre.echecs.empty());
    INFO("plancher " << plancher.value() << ", sans lui " << libre.pensions[0].rg.base.value() << " et surcote "
                     << libre.pensions[0].rg.surcote.value());
    CHECK(libre.pensions[0].rg.base + libre.pensions[0].rg.surcote < plancher);
    // Montants du 1er janvier 2031.
    const Cents base = pop.get<pensions::BaseAmount>()[*complete];
    const Cents surcote = pop.get<pensions::SurcoteAmount>()[*complete];
    CHECK(std::abs((base + surcote - revalorise(plancher, depart, 2031y)).value()) <= 1);
}

TEST_CASE("retraite progressive simulée : mort pendant elle, la réversion est celle d'un actif",
          "[fast][legislation][progressive]") {
    // Même carrière, mêmes salaires perçus : l'un est en retraite progressive, l'autre a pris un emploi
    // moins payé, à temps complet. Au régime général et à l'Agirc-Arrco, leurs droits sont les mêmes.
    const Date d = ymd(2026, 6, 1);
    const Date deces = ymd(2028, 5, 20);
    const auto population = [&](Quotite q) {
        Population pop{2031y};
        const PersonId p = add_person(pop, add_household(pop), ymd(1966, 2, 10), deces);
        const PersonId veuve = add_person(pop, add_household(pop), ymd(1965, 3, 10), std::nullopt, Sex::Female);
        add_episode(pop, p, ymd(1986, 1, 1), d, kPrive, Cents{2'400'000});
        add_episode(pop, p, d, deces, kPrive, Cents{1'440'000}, q);
        add_episode(pop, veuve, ymd(1985, 1, 1), std::nullopt, EpisodeState::Inactivity, Cents{0});
        add_union(pop, p, veuve, ymd(1992, 6, 1), deces, UnionEndReason::Widowhood, ymd(1992, 6, 1));
        return rejouer(std::move(pop));
    };
    const Population progressive = population(Quotite{60});
    const Population actif = population(kTempsPlein);
    controler(progressive);
    controler(actif);
    std::size_t fractions = 0;
    std::vector<PensionId> reversions;
    for (const PensionId r : progressive.table<Pensions>().row_ids()) {
        if (progressive.get<pensions::Kind>()[r] == PensionKind::Progressive) {
            ++fractions;
            // Figée au décès, comme toute pension.
            CHECK_FALSE(progressive.get<pensions::End>()[r].has_value());
            CHECK(progressive.get<pensions::MonthlyAmount>()[r] > Cents{0});
        } else {
            reversions.push_back(r);
        }
    }
    CHECK(fractions == 2);
    REQUIRE(reversions.size() == 2);
    REQUIRE(actif.size<Pensions>() == 2);
    for (const PensionId r : actif.table<Pensions>().row_ids()) {
        const PensionId x = reversions[r.value()];
        CHECK(progressive.get<pensions::Regime>()[x] == actif.get<pensions::Regime>()[r]);
        CHECK(progressive.get<pensions::Kind>()[x] == PensionKind::Reversion);
        CHECK(progressive.get<pensions::Start>()[x] == actif.get<pensions::Start>()[r]);
        CHECK(progressive.get<pensions::MonthlyAmount>()[x] == actif.get<pensions::MonthlyAmount>()[r]);
        CHECK(progressive.get<pensions::AmountAtStart>()[x] == actif.get<pensions::AmountAtStart>()[r]);
        CHECK(actif.get<pensions::MonthlyAmount>()[r] > Cents{0});
    }
}

TEST_CASE("retraite progressive simulée : fonctionnaire polypensionné jusqu'à ses pensions complètes",
          "[fast][legislation][progressive][fonction_publique]") {
    // R4 : né en 1966, privé puis public depuis 2001. Départ en 2030 à la pension publique ; celle du
    // régime général, avec une décote ce jour-là, attend le taux plein.
    const Date d = ymd(2026, 6, 1);
    const Date depart = ymd(2030, 1, 1);
    const auto population = [&](Year t0) {
        Population pop{t0};
        const PersonId p = add_person(pop, add_household(pop), ymd(1966, 2, 10));
        add_episode(pop, p, ymd(1988, 1, 1), ymd(2001, 6, 1), kPrive, Cents{2'400'000});
        add_episode(pop, p, ymd(2001, 6, 1), d, kPublic, Cents{3'600'000});
        const bool parti = t0 > year_of(depart);
        add_episode(pop, p, d, parti ? std::optional{depart} : std::nullopt, kPublic, Cents{2'160'000}, Quotite{60});
        if (parti) {
            add_episode(pop, p, depart, std::nullopt, EpisodeState::Retirement, Cents{0});
        }
        return rejouer(std::move(pop));
    };
    // Pendant : une fraction par régime, de la même quotité, et aucune RAFP malgré ses points.
    const Population pendant = population(2030y);
    controler(pendant);
    CHECK(pendant.size<Pensions>() == 3);
    const std::optional<PensionId> sre = fraction(pendant, kP, Regime::Sre);
    const Regime publique = sre ? Regime::Sre : Regime::Cnracl;
    for (const Regime r : {publique, Regime::Rg, Regime::AgircArrco}) {
        const std::optional<PensionId> x = fraction(pendant, kP, r);
        REQUIRE(x.has_value());
        CHECK(pendant.get<pensions::MonthlyAmount>()[*x] == part(pendant.get<pensions::MontantEntier>()[*x], Quotite{60}));
    }
    CHECK_FALSE(pension(pendant, kP, Regime::Rafp, PensionKind::DroitPropre).has_value());

    // Au départ : toutes les fractions s'éteignent, même au régime général dont la pension attend.
    const Population juste_apres = population(2031y);
    controler(juste_apres);
    for (const Regime r : {publique, Regime::Rg, Regime::AgircArrco}) {
        const std::optional<PensionId> x = fraction(juste_apres, kP, r);
        REQUIRE(x.has_value());
        CHECK(juste_apres.get<pensions::End>()[*x] == depart);
        CHECK(juste_apres.get<pensions::MonthlyAmount>()[*x] == Cents{0});
    }
    CHECK(pension(juste_apres, kP, publique, PensionKind::DroitPropre).has_value());
    CHECK(pension(juste_apres, kP, Regime::Rafp, PensionKind::DroitPropre).has_value());
    REQUIRE_FALSE(pension(juste_apres, kP, Regime::Rg, PensionKind::DroitPropre).has_value());
    // Le plancher, lui, continue de suivre les revalorisations jusqu'à elle.
    const Cents plancher = juste_apres.get<pensions::Plancher>()[*fraction(juste_apres, kP, Regime::Rg)];
    CHECK(plancher == revalorise(pendant.get<pensions::Plancher>()[*fraction(pendant, kP, Regime::Rg)], d, 2031y));
    const Population plus_tard = population(2036y);
    controler(plus_tard);
    const std::optional<PensionId> rg = pension(plus_tard, kP, Regime::Rg, PensionKind::DroitPropre);
    REQUIRE(rg.has_value());
    CHECK(plus_tard.get<pensions::Start>()[*rg] > ymd(2031, 1, 1));
    CHECK(plus_tard.get<pensions::Plancher>()[*fraction(plus_tard, kP, Regime::Rg)] == Cents{0});
}

TEST_CASE("retraite progressive simulée : agent public jamais affilié au régime général",
          "[fast][legislation][progressive][fonction_publique]") {
    const Date d = ymd(2026, 6, 1);
    Population pop{2028y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1966, 2, 10));
    add_episode(pop, p, ymd(1988, 1, 1), d, kPublic, Cents{3'600'000});
    add_episode(pop, p, d, std::nullopt, kPublic, Cents{1'800'000}, Quotite{50});
    pop = rejouer(std::move(pop));
    controler(pop);
    // Une seule ligne, publique : rien au régime général, pas même une pension nulle.
    REQUIRE(pop.size<Pensions>() == 1);
    const PensionId r{0};
    CHECK(is_public_base(pop.get<pensions::Regime>()[r]));
    CHECK(pop.get<pensions::Kind>()[r] == PensionKind::Progressive);
    CHECK(pop.get<pensions::Start>()[r] == d);
    CHECK(pop.get<pensions::MonthlyAmount>()[r] == part(pop.get<pensions::MontantEntier>()[r], Quotite{50}));
    CHECK(pop.get<pensions::MonthlyAmount>()[r] > Cents{0});
}

TEST_CASE("retraite progressive simulée : départ pour carrière longue", "[fast][legislation][progressive]") {
    // Né en 1966, salarié depuis l'été de ses 16 ans : l'âge abaissé passe avant l'âge légal. La
    // retraite progressive commence à 60 ans, le départ suit deux ans après, au taux plein.
    const Date d = ymd(2026, 3, 1);
    const Date depart = ymd(2028, 3, 1);
    Population pop{2029y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1966, 2, 10));
    add_episode(pop, p, ymd(1982, 7, 1), d, kPrive, Cents{2'400'000});
    add_episode(pop, p, d, depart, kPrive, Cents{1'200'000}, Quotite{50});
    add_episode(pop, p, depart, std::nullopt, EpisodeState::Retirement, Cents{0});
    pop = rejouer(std::move(pop));
    controler(pop);
    const std::optional<PensionId> rg = pension(pop, p, Regime::Rg, PensionKind::DroitPropre);
    REQUIRE(rg.has_value());
    CHECK(pop.get<pensions::Start>()[*rg] == depart);
    CHECK(depart < add_years(ymd(1966, 2, 10), years{63}));
    CHECK(pop.get<pensions::BaseAmount>()[*rg] == pop.get<pensions::BaseAmountTauxPlein>()[*rg]);
    CHECK(pop.get<pensions::End>()[*fraction(pop, p, Regime::Rg)] == depart);
    // Les deux droits étaient ouverts à 60 ans : l'assuré choisit (EAD-064).
    const FaitsPopulation f{pop};
    const legislation::DepartEnRetraite des_60_ans{.person = p, .effet_public = std::nullopt, .effet_rg = d};
    CHECK(legislation::liquider_droits_propres(reference_legislation(), f.faits, std::span{&des_60_ans, 1}).echecs.empty());
}

TEST_CASE("retraite progressive simulée : l'audit relève chaque écart d'une ligne",
          "[fast][legislation][progressive][audit]") {
    const Date d = ymd(2026, 6, 1);
    Population pop{2029y};
    ajouter(pop, {.recrutement = ymd(2001, 6, 1), .d = d});
    pop = rejouer(std::move(pop));
    REQUIRE(pop.size<Pensions>() == 3);
    const AuditFinding attendu{AuditKind::PensionProgressiveMismatch, kP, 2026y};
    const auto audit = [&](auto&& change, legislation::AuditScope portee = legislation::AuditScope::full()) {
        Population m = pop;
        change(m);
        return legislation::audit_legislation(m, reference_legislation(), portee);
    };
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        INFO("régime " << static_cast<int>(pop.get<pensions::Regime>()[r]));
        const auto un = [&]<class C>(C, auto delta) {
            return audit([&](Population& m) { m.get_mut<C>()[r] += delta; }) == std::vector{attendu};
        };
        CHECK(un(pensions::MonthlyAmount{}, Cents{1}));
        CHECK(un(pensions::AmountAtStart{}, Cents{1}));
        CHECK(un(pensions::BaseAmount{}, Cents{1}));
        CHECK(un(pensions::BaseAmountTauxPlein{}, Cents{1}));
        CHECK(un(pensions::MontantEntier{}, Cents{1}));
        CHECK(un(pensions::Plancher{}, Cents{1}));
        CHECK(un(pensions::Points{}, CentiPoints{1}));
        CHECK(un(pensions::Coefficient{}, Taux{1}));
        CHECK(audit([&](Population& m) { m.get_mut<pensions::Start>()[r] = ymd(2026, 7, 1); }) == std::vector{attendu});
        CHECK(audit([&](Population& m) { m.get_mut<pensions::End>()[r] = ymd(2028, 7, 1); }) == std::vector{attendu});
        // Une pension due manque, et la ligne changée est elle-même injustifiée.
        const auto manque = audit([&](Population& m) { m.get_mut<pensions::Kind>()[r] = PensionKind::Reversion; });
        CHECK(std::ranges::contains(manque, attendu));
    }
    // En trop : l'emploi est à temps complet. Hors de la portée d'une autre année.
    const auto temps_complet = [](Population& m) { m.get_mut<episodes::Quotite>()[EpisodeId{2}] = kTempsPlein; };
    CHECK(std::ranges::contains(audit(temps_complet), attendu));
    const auto faux = [](Population& m) { m.get_mut<pensions::MontantEntier>()[PensionId{0}] += Cents{1}; };
    CHECK(audit(faux, legislation::AuditScope::only(2026y)) == std::vector{attendu});
    CHECK(audit(faux, legislation::AuditScope::only(2027y)).empty());
}

TEST_CASE("retraite progressive simulée : invariants entre l'emploi et les fractions", "[fast][population][progressive]") {
    const Date d = ymd(2026, 6, 1);
    Population pop{2029y};
    ajouter(pop, {.d = d, .fin = ymd(2028, 3, 15)});
    add_episode(pop, kP, ymd(2028, 3, 15), std::nullopt, EpisodeState::Inactivity, Cents{0});
    pop = rejouer(std::move(pop));
    const PensionId rg = *fraction(pop, kP, Regime::Rg);
    using V = std::vector<Violation>;
    const auto droits = [&](auto&& change) {
        Population m = pop;
        change(m);
        return validate_droits(m);
    };
    CHECK(droits([](Population&) {}) == V{});
    const V dates{{InvariantId::PensionProgressiveMismatch, rg}};
    CHECK(droits([&](Population& m) { m.get_mut<pensions::End>()[rg] = ymd(2028, 5, 1); }) == dates);
    CHECK(droits([&](Population& m) { m.get_mut<pensions::End>()[rg] = std::nullopt; }) == dates);
    // Une seule date dans tous les régimes ; et sans fraction du régime général à celle de l'emploi,
    // l'emploi est aussi en défaut.
    CHECK(droits([&](Population& m) { m.get_mut<pensions::Start>()[rg] = ymd(2026, 7, 1); }) ==
          V{{InvariantId::PensionProgressiveMismatch, rg}, {InvariantId::EmploiProgressifSansPension, EpisodeId{1}}});
    // Un plancher qui survit à la pension complète.
    Population complete{2031y};
    ajouter(complete, {.d = d, .fin = ymd(2030, 1, 1)});
    add_episode(complete, kP, ymd(2030, 1, 1), std::nullopt, EpisodeState::Retirement, Cents{0});
    complete = rejouer(std::move(complete));
    CHECK(validate_droits(complete).empty());
    const PensionId x = *fraction(complete, kP, Regime::Rg);
    complete.get_mut<pensions::Plancher>()[x] = Cents{1};
    CHECK(validate(complete).empty());
    CHECK(validate_droits(complete) == V{{InvariantId::PensionProgressiveMismatch, x}});
}

namespace {

/// Ce que deviennent les retraites progressives d'une simulation.
struct Bilan {
    std::size_t ouvertes = 0;
    std::size_t publiques = 0;
    std::size_t rg_seul = 0;            ///< ancien agent, services rétablis ou affilié au seul privé
    std::size_t finies_par_un_depart = 0;
    std::size_t carriere_longue = 0;
    std::size_t emploi_perdu = 0;
    std::size_t morts = 0;
    std::size_t reversions = 0;         ///< dont l'assuré est mort pendant elle
    std::size_t rg_differe = 0;         ///< pension complète du régime général après le départ
    std::size_t emploi_de_retraite = 0;
};

Bilan bilan_des_retraites_progressives(const Population& pop) {
    Bilan b;
    std::vector<std::optional<PensionId>> rg(pop.size<Persons>());
    std::vector<unsigned char> mort_pendant(pop.size<Persons>(), 0);
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        const PersonId p = pop.get<pensions::Person>()[r];
        if (pop.get<pensions::Kind>()[r] != PensionKind::Progressive) {
            continue;
        }
        if (is_public_base(pop.get<pensions::Regime>()[r])) {
            ++b.publiques;
        }
        if (pop.get<pensions::Regime>()[r] != Regime::Rg) {
            continue;
        }
        rg[p.value()] = r;
        ++b.ouvertes;
        const std::optional<Date> fin = pop.get<pensions::End>()[r];
        const std::optional<Date> depart = pop.get<persons::DateDepart>()[p];
        const std::optional<Date> deces = pop.get<persons::DeathDate>()[p];
        b.finies_par_un_depart += fin && fin == depart ? 1U : 0U;
        b.carriere_longue += fin && fin == depart && pop.get<persons::DepartAnticipe>()[p] ? 1U : 0U;
        b.emploi_perdu += fin && fin != depart ? 1U : 0U;
        if (!fin && deces) {
            ++b.morts;
            mort_pendant[p.value()] = 1;
        }
    }
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        const PersonId p = pop.get<pensions::Person>()[r];
        b.reversions += pop.get<pensions::Kind>()[r] == PensionKind::Reversion &&
                                mort_pendant[pop.get<pensions::Origin>()[r].value()] != 0
                            ? 1U
                            : 0U;
        b.rg_differe += pop.get<pensions::Regime>()[r] == Regime::Rg && pop.get<pensions::Kind>()[r] == PensionKind::DroitPropre &&
                                rg[p.value()] && pop.get<pensions::Start>()[r] > pop.get<persons::DateDepart>()[p]
                            ? 1U
                            : 0U;
    }
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        const PersonId p = pop.get<episodes::Person>()[e];
        b.emploi_de_retraite += rg[p.value()] && is_employment(pop.get<episodes::State>()[e]) &&
                                        pop.get<persons::DateDepart>()[p] &&
                                        pop.get<episodes::Start>()[e] >= *pop.get<persons::DateDepart>()[p]
                                    ? 1U
                                    : 0U;
    }
    return b;
}

}  // namespace

TEST_CASE("retraite progressive simulée : chaque année contrôlée et auditée", "[slow][legislation][progressive][omp]") {
    // Tous disposés, dans une population où l'emploi public est fréquent. simulate() arrête l'exécution
    // à la première violation, au premier échec législatif ou au premier écart de l'audit.
    Population pop = population_avec_agents(kSeed, slow_test_size(400));
    EngineParams params;
    params.departure.module = GENERATE(DepartureModule::TauxPlein, DepartureModule::HasardCale);
    params.departure.progressive.propension = {1.0, 1.0};
    params.cumul_emploi.reprise_annual_rates.fill(0.3);
    const AnnualScheduler scheduler = make_annual_scheduler(params, reference_legislation());
    const auto r = simulate(pop, scheduler, SimulationOptions{.seed = kSeed, .last_year = 2045y,
                                                               .validate = ValidateEachYear::Yes,
                                                               .audit = &reference_legislation()});
    INFO((r ? std::string{"ok"} : describe(r.error().violations)));
    if (!r) {
        for (const AuditFinding& x : r.error().audit) {
            UNSCOPED_INFO("audit " << static_cast<int>(x.kind) << ", personne " << x.person.value() << ", année "
                                   << static_cast<int>(x.year));
        }
        for (const LegislationLogId x : r.error().legislation) {
            UNSCOPED_INFO("journal " << static_cast<int>(pop.get<legislation_log::Call>()[x]) << " "
                                     << static_cast<int>(pop.get<legislation_log::Error>()[x]) << ", personne "
                                     << pop.get<legislation_log::Person>()[x].value());
        }
    }
    REQUIRE(r.has_value());
    controler(pop);
    const Bilan b = bilan_des_retraites_progressives(pop);
    INFO(b.ouvertes << " ouvertes, " << b.publiques << " publiques, " << b.finies_par_un_depart << " finies par un départ dont "
                    << b.carriere_longue << " pour carrière longue, " << b.emploi_perdu << " par la perte de l'emploi, "
                    << b.morts << " par un décès, " << b.reversions << " réversions, " << b.rg_differe
                    << " pensions du régime général différées, " << b.emploi_de_retraite << " emplois de retraités");
    // Sous sanitizers, dix fois moins de ménages : les seuils suivent, et l'on n'y attend pas d'événement rare.
    CHECK(b.ouvertes > slow_test_size(100));
    CHECK(b.publiques > 10);
    CHECK(b.finies_par_un_depart > slow_test_size(50));
    CHECK(b.carriere_longue > 0);
    CHECK(b.emploi_perdu > slow_test_size(5));
    CHECK(b.morts > 0);
    if constexpr (!kSanitizedBuild) {
        CHECK(b.reversions > 0);
    }
    CHECK(b.rg_differe > 0);
    CHECK(b.emploi_de_retraite > 5);
}
