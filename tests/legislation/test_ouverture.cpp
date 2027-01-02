// Âge d'ouverture atteint, sans lire la carrière (ouverture.hpp ; J4, tâche 7). Barèmes légaux :
// legislation/regime_general/rg_parametres.catala_fr et legislation/baremes/fp_ages_durees.csv.

#include "support/engine_support.hpp"

#include "microsim/legislation/ouverture.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using namespace microsim::testing;
using namespace std::chrono;

Date date(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

/// 17 ans de catégorie active (L. 24, I, 1° CPCMR) : 6 209 jours.
constexpr Jours k17Ans{6'209};

}  // namespace

TEMPLATE_TEST_CASE("ouverture : âge légal, et âge anticipé d'un actif", "[fast][legislation]", TestLegislation,
                   NativeTestLegislation) {
    const TestType legislation;
    LotOuverture lot;
    const auto atteint = [&](Date naissance, Date effet, std::optional<Jours> actifs) {
        lot.clear();
        if (actifs) {
            lot.ajouter_agent(PersonId{3}, naissance, effet, *actifs);
        } else {
            lot.ajouter(PersonId{3}, naissance, effet);
        }
        REQUIRE(lot.executer(legislation.context()).has_value());
        REQUIRE(lot.size() == 1);
        CHECK(lot.person(0) == PersonId{3});
        return lot.atteint(0);
    };
    // Né le 20/11/1963 (P1) : âge légal de 62 ans 9 mois, le 20/8/2026.
    CHECK_FALSE(atteint(date(1963, 11, 20), date(2026, 8, 1), std::nullopt));
    CHECK(atteint(date(1963, 11, 20), date(2026, 9, 1), std::nullopt));
    // Née le 15/12/1968 (P2) : 57 ans 9 mois le 15/9/2026 pour une active, 63 ans 9 mois le
    // 15/9/2032 sinon. Un jour de moins que 17 ans ne suffit pas.
    const Date p2 = date(1968, 12, 15);
    CHECK_FALSE(atteint(p2, date(2026, 9, 1), k17Ans));
    CHECK(atteint(p2, date(2026, 10, 1), k17Ans));
    CHECK_FALSE(atteint(p2, date(2026, 10, 1), k17Ans - Jours{1}));
    CHECK_FALSE(atteint(p2, date(2032, 9, 1), std::nullopt));
    CHECK(atteint(p2, date(2032, 10, 1), std::nullopt));
    CHECK(atteint(p2, date(2032, 10, 1), Jours{1}));
}

TEMPLATE_TEST_CASE("ouverture : inapte ou ex-invalide, 62 ans depuis septembre 2023",
                   "[fast][legislation][inaptitude]", TestLegislation, NativeTestLegislation) {
    const TestType legislation;
    const auto atteint = [&](Date naissance, Date effet, std::optional<Date> debut, std::optional<Jours> actifs = {}) {
        LotOuverture lot;
        if (actifs) {
            lot.ajouter_agent(PersonId{3}, naissance, effet, *actifs, std::nullopt, debut);
        } else {
            lot.ajouter(PersonId{3}, naissance, effet, debut);
        }
        REQUIRE(lot.executer(legislation.context()).has_value());
        return lot.atteint(0);
    };
    // Né le 20/11/1963 : 62 ans le 20/11/2025, âge légal le 20/8/2026.
    const Date ne = date(1963, 11, 20);
    CHECK_FALSE(atteint(ne, date(2025, 11, 1), date(2010, 1, 1)));
    CHECK(atteint(ne, date(2025, 12, 1), date(2010, 1, 1)));
    CHECK(atteint(ne, date(2025, 12, 1), date(2010, 1, 1), Jours{1}));
    CHECK_FALSE(atteint(ne, date(2025, 12, 1), std::nullopt));
    // L'état ne compte qu'une fois commencé.
    CHECK_FALSE(atteint(ne, date(2025, 12, 1), date(2026, 1, 1)));
    CHECK(atteint(ne, date(2026, 1, 1), date(2026, 1, 1)));
    // Né le 10/2/1961 : âge légal de 62 ans, le 10/2/2023 ; l'inaptitude n'abaisse rien avant la réforme.
    CHECK_FALSE(atteint(date(1961, 2, 10), date(2023, 2, 1), date(2010, 1, 1)));
    CHECK(atteint(date(1961, 2, 10), date(2023, 3, 1), date(2010, 1, 1)));
}

TEST_CASE("ouverture : lot mixte, réforme de l'âge et date d'effet invalide", "[fast][legislation]") {
    ReformeRg r;
    r.decalage_age_ouverture_droits = months{12};
    const NativeTestLegislation legislation{r};
    LotOuverture lot;
    lot.ajouter(PersonId{0}, date(1963, 11, 20), date(2026, 9, 1));            // 63 ans 9 mois : non
    lot.ajouter_agent(PersonId{1}, date(1968, 12, 15), date(2027, 10, 1), k17Ans);  // 58 ans 9 mois : oui
    lot.ajouter(PersonId{2}, date(1963, 11, 20), date(2027, 9, 1));            // oui
    lot.ajouter_agent(PersonId{3}, date(1968, 12, 15), date(2026, 10, 1), k17Ans);  // non
    REQUIRE(lot.executer(legislation.context()).has_value());
    CHECK_FALSE(lot.atteint(0));
    CHECK(lot.atteint(1));
    CHECK(lot.atteint(2));
    CHECK_FALSE(lot.atteint(3));

    lot.clear();
    lot.ajouter_agent(PersonId{4}, date(1968, 12, 15), date(2027, 10, 2), k17Ans);  // pas un 1er du mois
    const BatchResult echec = lot.executer(legislation.context());
    REQUIRE_FALSE(echec.has_value());
    CHECK(echec.error().size() == 2);  // un par régime
    CHECK(echec.error().front() == LegislationFailure{PersonId{4}, LegislationError::AssertionFailed});
}
