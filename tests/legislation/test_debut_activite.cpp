// Colonne persons::DebutActivite (J4 bis, tâche 2) : écrite par LegislationRg à la fin de l'année
// du 21e anniversaire, au rejeu comme en simulation ; invariant et audit. La règle elle-même est
// testée dans test_carriere_longue.cpp.

#include "support/engine_support.hpp"
#include "support/population_gen.hpp"

#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/debut_activite.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using namespace microsim::testing;

constexpr rng::Seed kSeed{4042};

constexpr Date date(int y, unsigned m, unsigned d) {
    return std::chrono::sys_days{std::chrono::year{y} / std::chrono::month{m} / std::chrono::day{d}};
}

constexpr EpisodeState kPrive = EpisodeState::EmploymentPrivate;
constexpr EpisodeState kPublic = EpisodeState::EmploymentFpSedentaire;

using Debut = std::optional<DebutAvant>;

/// Population observée au 1er janvier 2020. Un an de salaire privé donne quatre trimestres ; les
/// trimestres publics se comptent en jours (90 par trimestre, reste d'au moins 45).
struct Cas {
    Population pop{Year{2020}};
    PersonId deux_regimes, meme_annee, mort, vingt_ans, inactif;

    Cas() {
        const Cents salaire{2'400'000};
        // Né le 15/3/1966 : 1 trimestre public en 1983 (92 jours) et 4 privés en 1984, année de ses
        // 18 ans. Cinq en tout, quatre au plus dans chaque régime : avant 18 ans.
        deux_regimes = personne(date(1966, 3, 15));
        add_episode(pop, deux_regimes, date(1983, 10, 1), date(1984, 1, 1), kPublic, salaire);
        add_episode(pop, deux_regimes, date(1984, 1, 1), std::nullopt, kPrive, salaire);
        // Né le 10/5/1970, rien avant 1991, année de ses 21 ans : 2 trimestres publics et 4 privés
        // la même année, soit quatre et non six. Aucun début d'activité.
        meme_annee = personne(date(1970, 5, 10));
        add_episode(pop, meme_annee, date(1991, 1, 1), date(1991, 7, 1), kPublic, salaire);
        add_episode(pop, meme_annee, date(1991, 7, 1), std::nullopt, kPrive, salaire);
        // Né le 1/2/1996, mort à 19 ans : 4 trimestres en 2014, 221 jours en 2015 (2 × 90 + 41,
        // donc 2). Six à la fin de 2016 : avant 20 ans, connu à la fin de 2017.
        mort = personne(date(1996, 2, 1), date(2015, 8, 10));
        add_episode(pop, mort, date(2014, 1, 1), date(2015, 8, 10), kPublic, salaire);
        // Né le 1/6/1999 : 8 trimestres à la fin de 2019, connu seulement à la fin de 2020.
        vingt_ans = personne(date(1999, 6, 1));
        add_episode(pop, vingt_ans, date(2018, 1, 1), std::nullopt, kPrive, salaire);
        // Né en 1975, jamais employé.
        inactif = personne(date(1975, 3, 1));
        add_episode(pop, inactif, date(1991, 3, 1), std::nullopt, EpisodeState::Inactivity, Cents{0});
    }

    [[nodiscard]] Population rejouee(const ContexteRg& ctx) && {
        auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, ctx, DepartureParams{}, kSeed,
                                rng::Replication{0});
        REQUIRE(r.has_value());
        return std::move(*r);
    }

private:
    PersonId personne(Date naissance, std::optional<Date> deces = std::nullopt) {
        return add_person(pop, add_household(pop), naissance, deces);
    }
};

std::vector<Debut> colonne(const Population& pop) {
    const auto c = pop.get<persons::DebutActivite>();
    return {c.begin(), c.end()};
}

/// NativeBackend dont le début d'activité échoue pour la personne 3.
struct BackendEnPanne : NativeBackend {
    using NativeBackend::NativeBackend;
    [[nodiscard]] BatchResult debut_activite(const DebutActiviteIn& in, const DebutActiviteOut& out) const {
        const BatchResult r = NativeBackend::debut_activite(in, out);
        if (!std::ranges::contains(in.person, PersonId{3})) {
            return r;
        }
        return std::unexpected(std::vector<LegislationFailure>{{PersonId{3}, LegislationError::AssertionFailed}});
    }
};

}  // namespace

TEST_CASE("début d'activité : fixé à la fin de l'année des 21 ans", "[fast][legislation][carriere_longue]") {
    CHECK(annee_du_debut_d_activite(date(1999, 12, 31)) == Year{2020});
    const ContexteRg& ctx = reference_legislation();
    Population pop = Cas{}.rejouee(ctx);
    const std::vector<Debut> a_t0{DebutAvant::Ans18, std::nullopt, DebutAvant::Ans20, std::nullopt, std::nullopt};
    CHECK(colonne(pop) == a_t0);
    CHECK(describe(validate(pop)) == describe({}));
    CHECK(audit_legislation(pop, ctx).empty());

    // En simulation, contrôlée et auditée chaque année : la valeur de 2020, puis plus rien ne change.
    const EngineParams params = quiet_params();
    const AnnualScheduler scheduler = make_annual_scheduler(params, ctx);
    std::vector<Debut> attendu = a_t0;
    attendu[3] = DebutAvant::Ans20;
    for (const Year y : {Year{2020}, Year{2023}}) {
        REQUIRE(simulate(pop, scheduler, SimulationOptions{.seed = kSeed, .last_year = y, .audit = &ctx}).has_value());
        CHECK(colonne(pop) == attendu);
    }
    CHECK(audit_legislation(pop, ctx).empty());
}

TEST_CASE("début d'activité : l'audit le recalcule", "[fast][legislation][carriere_longue][audit]") {
    const ContexteRg& ctx = reference_legislation();
    const Cas cas;
    const PersonId p = cas.deux_regimes;
    Population pop = Cas{}.rejouee(ctx);
    auto debut = pop.get_mut<persons::DebutActivite>();
    const auto ecart = [](PersonId q, int annee) {
        return std::vector<AuditFinding>{{AuditKind::DebutActiviteMismatch, q, Year{annee}}};
    };
    SECTION("autre valeur, dans la portée de son année seulement") {
        debut[p] = DebutAvant::Ans20;
        CHECK(audit_legislation(pop, ctx) == ecart(p, 1987));
        CHECK(audit_legislation(pop, ctx, AuditScope::only(Year{1987})) == ecart(p, 1987));
        CHECK(audit_legislation(pop, ctx, AuditScope::only(Year{1986})).empty());
    }
    SECTION("absente") {
        debut[p] = std::nullopt;
        CHECK(audit_legislation(pop, ctx) == ecart(p, 1987));
    }
    SECTION("présente à tort") {
        debut[cas.meme_annee] = DebutAvant::Ans21;
        CHECK(audit_legislation(pop, ctx) == ecart(cas.meme_annee, 1991));
        CHECK(validate(pop).empty());  // il a des trimestres : seule la règle dit qu'ils manquent
    }
    SECTION("connue trop tôt") {
        debut[cas.vingt_ans] = DebutAvant::Ans20;
        CHECK(audit_legislation(pop, ctx) == ecart(cas.vingt_ans, 2020));
    }
}

TEST_CASE("validate : début d'activité possible", "[fast][population][carriere_longue]") {
    const Cas cas;
    Population pop = Cas{}.rejouee(reference_legislation());
    auto debut = pop.get_mut<persons::DebutActivite>();
    const auto faute = [](PersonId p) { return std::vector<Violation>{{InvariantId::DebutActiviteInconsistent, p}}; };
    SECTION("avant la fin de l'année des 21 ans") {
        debut[cas.vingt_ans] = DebutAvant::Ans20;
        CHECK(validate(pop) == faute(cas.vingt_ans));
    }
    SECTION("aucun trimestre à cet âge") {
        // Premier trimestre en 1983 (public), année des 17 ans : 18 ans est possible, pas 16.
        debut[cas.deux_regimes] = DebutAvant::Ans16;
        CHECK(validate(pop) == faute(cas.deux_regimes));
    }
    SECTION("aucun trimestre à cet âge, au régime général") {
        debut[cas.meme_annee] = DebutAvant::Ans20;
        CHECK(validate(pop) == faute(cas.meme_annee));
        debut[cas.meme_annee] = DebutAvant::Ans21;
        CHECK(validate(pop).empty());
    }
    SECTION("aucun trimestre du tout") {
        debut[cas.inactif] = DebutAvant::Ans21;
        CHECK(validate(pop) == faute(cas.inactif));
    }
}

TEST_CASE("début d'activité : un échec est journalisé et n'écrit rien", "[fast][legislation][carriere_longue]") {
    Population pop = Cas{}.rejouee(reference_legislation());
    const BasicTestLegislation<BackendEnPanne> loi;
    const EngineParams params = quiet_params();
    const AnnualScheduler scheduler = make_annual_scheduler(params, loi.context());
    REQUIRE_FALSE(simulate(pop, scheduler,
                           SimulationOptions{.seed = kSeed, .last_year = Year{2020}, .validate = ValidateEachYear::No})
                      .has_value());
    REQUIRE(pop.size<LegislationLog>() == 1);
    CHECK(pop.get<legislation_log::Person>()[LegislationLogId{0}] == PersonId{3});
    CHECK(pop.get<legislation_log::Call>()[LegislationLogId{0}] == LegislationCall::DebutActivite);
    CHECK_FALSE(pop.get<persons::DebutActivite>()[PersonId{3}].has_value());
}
