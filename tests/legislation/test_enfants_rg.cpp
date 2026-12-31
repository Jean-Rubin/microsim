// Trimestres pour enfants, du modèle à la pension (J2, tâche 6) : liens entre
// parents et enfants (adaptation_rg.hpp), totaux par personne (LotEnfantsRg),
// départ planifié et pension liquidée. Les cas types du droit lui-même sont dans
// test_regime_general.cpp et legislation/regime_general/tests/.

#include "support/engine_support.hpp"
#include "support/population_gen.hpp"

#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/population/replay.hpp"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using namespace microsim::testing;
using namespace std::chrono;

constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

/// Personne en emploi privé continu depuis le 1/10/1978, 9 300 € par an, née le
/// 1/1/1958 : 165 trimestres au 31/12/2019 pour 167 requis (calcul dans
/// tests/engine/test_departure.cpp, « taux plein atteint par la durée en cours
/// d'année »). Sans enfant, elle part le 1/5/2020.
PersonId add_worker(Population& pop, Sex sex) {
    const PersonId p = add_person(pop, add_household(pop), ymd(1958, 1, 1), std::nullopt, sex);
    add_episode(pop, p, ymd(1978, 10, 1), std::nullopt, EpisodeState::EmploymentPrivate, Cents{930'000});
    return p;
}

PersonId add_child(Population& pop, Date birth, const std::vector<std::pair<PersonId, Upbringing>>& parents) {
    const PersonId c = add_person(pop, add_household(pop), birth);
    for (const auto& [p, u] : parents) {
        add_filiation(pop, p, c, u);
    }
    return c;
}

Population replay(Population pop) {
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, reference_legislation(), DepartureParams{},
                            rng::Seed{0}, rng::Replication{0});
    REQUIRE(r.has_value());
    return std::move(*r);
}

}  // namespace

TEST_CASE("enfants : place de chaque parent auprès de l'enfant", "[fast][legislation]") {
    Population pop{2020y};
    const PersonId femme = add_person(pop, add_household(pop), ymd(1970, 1, 1), std::nullopt, Sex::Female);
    const PersonId femme2 = add_person(pop, add_household(pop), ymd(1971, 1, 1), std::nullopt, Sex::Female);
    const PersonId homme = add_person(pop, add_household(pop), ymd(1972, 1, 1), ymd(2015, 3, 4), Sex::Male);
    const PersonId homme2 = add_person(pop, add_household(pop), ymd(1973, 1, 1), std::nullopt, Sex::Male);
    const Date n = ymd(2000, 5, 6);
    using enum Upbringing;
    // Lignes de filiation, dans l'ordre : 0-1, 2-3, 4-5, 6-7, 8, 9.
    add_child(pop, n, {{femme, Raised}, {homme, NotRaised}});
    add_child(pop, n, {{homme, Raised}, {femme, NotRaised}});  // homme inscrit en premier
    add_child(pop, n, {{femme2, Raised}, {femme, Raised}});    // femme2 a accouché (EAD-021)
    add_child(pop, n, {{homme, Raised}, {homme2, Raised}});
    add_child(pop, n, {{femme, Raised}});
    add_child(pop, n, {{homme2, Raised}});
    const FamillesRg f = familles(pop);
    const auto entree = [&](std::uint32_t row) { return f.entree(FiliationId{row}); };
    const std::optional<Date> deces = ymd(2015, 3, 4);

    using enum QualiteParent;
    CHECK(entree(0) == EntreeEnfantRg{n, Mere, Raised, deces});
    CHECK(entree(1) == EntreeEnfantRg{n, Pere, NotRaised, std::nullopt});
    CHECK(entree(2) == EntreeEnfantRg{n, Pere, Raised, std::nullopt});
    CHECK(entree(3) == EntreeEnfantRg{n, Mere, NotRaised, deces});
    CHECK(entree(4) == EntreeEnfantRg{n, MereCoupleMemeSexe, Raised, std::nullopt});
    CHECK(entree(5) == EntreeEnfantRg{n, AutreParentMemeSexe, Raised, std::nullopt});
    CHECK(entree(6) == EntreeEnfantRg{n, AutreParentMemeSexe, Raised, std::nullopt});
    CHECK(entree(7) == EntreeEnfantRg{n, AutreParentMemeSexe, Raised, deces});
    CHECK(entree(8) == EntreeEnfantRg{n, Mere, Raised, std::nullopt});
    CHECK(entree(9) == EntreeEnfantRg{n, Pere, Raised, std::nullopt});

    // Totaux par personne, dans l'ordre des ajouts, y compris une personne sans
    // enfant au milieu du lot. femme : 8 (élevé) + 4 (non élevé) + 2 (moitié de
    // l'éducation) + 8 = 22 trimestres au titre de 4 enfants.
    LotEnfantsRg lot;
    const Date effet = ymd(2035, 1, 1);
    const PersonId sans_enfant{static_cast<PersonId::rep>(pop.size<Persons>() - 1)};
    for (const PersonId p : {femme, sans_enfant, femme2, homme2}) {
        lot.ajouter(f, p, effet);
    }
    REQUIRE(lot.executer(reference_legislation()).has_value());
    REQUIRE(lot.size() == 4);
    CHECK(lot.total(0) == MajorationsEnfantsRg{Trimestres{22}, NombreEnfants{4}, NombreEnfants{4}});
    CHECK(lot.total(1) == MajorationsEnfantsRg{});
    CHECK(lot.total(2) == MajorationsEnfantsRg{Trimestres{6}, NombreEnfants{1}, NombreEnfants{1}});
    // homme2 : 2 avec un homme, 0 comme père seul inscrit ; deux enfants eus.
    CHECK(lot.total(3) == MajorationsEnfantsRg{Trimestres{2}, NombreEnfants{1}, NombreEnfants{2}});

    lot.clear();
    REQUIRE(lot.executer(reference_legislation()).has_value());
    CHECK(lot.size() == 0);
}

TEST_CASE("enfants : départ avancé et pension de la mère, du père et du père survivant", "[fast][legislation]") {
    Population pop{2020y};
    const PersonId mere = add_worker(pop, Sex::Female);
    const PersonId pere = add_worker(pop, Sex::Male);
    const PersonId veuf_2010 = add_worker(pop, Sex::Male);
    const PersonId veuf_2009 = add_worker(pop, Sex::Male);
    const auto defunte = [&] {
        return add_person(pop, add_household(pop), ymd(1970, 1, 1), ymd(2015, 1, 1), Sex::Female);
    };
    using enum Upbringing;
    add_child(pop, ymd(1990, 1, 1), {{mere, Raised}, {pere, Raised}});
    add_child(pop, ymd(2010, 1, 1), {{defunte(), Raised}, {veuf_2010, Raised}});
    add_child(pop, ymd(2009, 12, 31), {{defunte(), Raised}, {veuf_2009, Raised}});
    pop = replay(std::move(pop));

    const auto planned = [&](PersonId p) { return pop.get<persons::PlannedRetirement>()[p]; };
    // 165 + 8 = 173, et 165 + 4 = 169 : la durée requise (167) est atteinte dès
    // l'âge d'ouverture, le 1/1/2020. Les deux autres attendent le 1/7/2020 :
    // compte arrêté au 1/4 (1 trimestre), puis au 1/7 (3), voir test_departure.cpp.
    CHECK(planned(mere) == ymd(2020, 1, 1));
    CHECK(planned(pere) == ymd(2020, 7, 1));
    CHECK(planned(veuf_2010) == ymd(2020, 1, 1));
    CHECK(planned(veuf_2009) == ymd(2020, 7, 1));

    // Départs effectifs et pensions de 2020. Pas de validate : les enfants de ce
    // test n'ont pas d'épisodes.
    const ContexteRg& ctx = reference_legislation();
    const EngineParams params = quiet_params();
    const AnnualScheduler scheduler = make_annual_scheduler(params, ctx);
    REQUIRE(simulate(pop, scheduler,
                     SimulationOptions{.seed = rng::Seed{1}, .last_year = 2020y, .validate = ValidateEachYear::No})
                .has_value());
    REQUIRE(pop.size<Pensions>() == 8);  // régime général et Agirc-Arrco pour chacun
    CHECK(audit_legislation(pop, ctx).empty());

    const auto droits = group_by<droits_rg::Person>(pop.table<DroitsRg>(), pop.size<Persons>());
    const DroitsRgColumns dr{pop.get<droits_rg::Year>(), pop.get<droits_rg::SalairePorteAuCompte>(),
                             pop.get<droits_rg::TrimestresCotises>(), pop.get<droits_rg::TrimestresAssimiles>(), pop.get<droits_rg::TrimestresAvpf>()};
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Regime>()[r] != Regime::Rg) {
            continue;
        }
        const PersonId p = pop.get<pensions::Person>()[r];
        const Date effet = pop.get<pensions::Start>()[r];
        CHECK(effet == (p == mere || p == veuf_2010 ? ymd(2020, 1, 1) : ymd(2020, 7, 1)));
        const MajorationsEnfantsRg attendues =
            p == mere        ? MajorationsEnfantsRg{Trimestres{8}, NombreEnfants{1}, NombreEnfants{1}}
            : p == veuf_2010 ? MajorationsEnfantsRg{Trimestres{4}, NombreEnfants{1}, NombreEnfants{1}}
                             : MajorationsEnfantsRg{Trimestres{0}, NombreEnfants{0}, NombreEnfants{1}};
        LotLiquidationRg liq;
        liq.ouvrir(p, ymd(1958, 1, 1), effet, attendues);
        liq.carriere(dr, droits[p]);
        liq.fermer();
        REQUIRE(liq.executer(ctx).has_value());
        INFO("personne " << p.value());
        // Le minimum contributif s'ajoute à la pension liquidée (au 1/1/2021, coefficient de 1).
        CHECK(pop.get<pensions::AmountAtStart>()[r] == liq.pension_mensuelle(0) + pop.get<pensions::MinimumAmount>()[r]);
        CHECK(liq.trimestres_decote(0) == Trimestres{0});
    }

    SECTION("un fait postérieur à la date d'effet ne change pas l'audit") {
        // Décès de la mère après la pension du père, et enfant né après celle du veuf.
        pop.get_mut<persons::DeathDate>()[mere] = ymd(2020, 12, 31);
        const PersonId tardif = add_person(pop, add_household(pop), ymd(2020, 6, 1));
        add_filiation(pop, veuf_2010, tardif);
        add_filiation(pop, mere, tardif);
        for (const AuditFinding& f : audit_legislation(pop, ctx)) {
            // La mère n'est plus revalorisée au 1/1/2021 : ni sa pension, ni ses parties.
            CHECK((f.kind == AuditKind::PensionMismatch || f.kind == AuditKind::PensionComponentsMismatch));
            CHECK(f.person == mere);
        }
    }
}
