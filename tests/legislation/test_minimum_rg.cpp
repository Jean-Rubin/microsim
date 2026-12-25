// Minimum contributif du régime général (J3, tâche 7).
//
// Les cas types sont ceux de legislation/regime_general/tests/test_rg_minimum.catala_fr
// (calculs détaillés à la main dans ce fichier) : on vérifie ici que l'adaptateur donne
// les mêmes montants que Clerk, avec les barèmes chargés depuis legislation/baremes/. Le
// backend natif délègue cette famille à Catala.

#include "support/engine_support.hpp"
#include "support/population_gen.hpp"

#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/legislation/native_backend.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using namespace microsim::testing;

constexpr Date date(int y, unsigned m, unsigned d) {
    return std::chrono::sys_days{std::chrono::year{y} / std::chrono::month{m} / std::chrono::day{d}};
}

const BaremesRg& baremes() {
    static const BaremesRg b = [] {
        auto r = charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
        REQUIRE(r.has_value());
        return *std::move(r);
    }();
    return b;
}

/// Un départ ; par défaut le cas 1 : taux plein, 172 trimestres tous cotisés, 700 €.
struct Cas {
    Cents pension{70'000};
    Cents complementaire{0};
    std::int32_t decote = 0;
    std::int32_t duree = 172;
    std::int32_t cotises = 172;
    std::int32_t enfants = 2;
    Date effet = date(2026, 1, 1);
};

struct Lot {
    std::vector<PersonId> person;
    std::vector<Date> effet;
    std::vector<Cents> base;
    std::vector<Cents> complementaire;
    std::vector<Trimestres> decote;
    std::vector<Trimestres> duree;
    std::vector<Trimestres> requise;
    std::vector<Trimestres> cotises;
    std::vector<NombreEnfants> enfants;
    std::vector<Cents> complement;
    std::vector<Cents> servi;

    void add(const Cas& c) {
        person.push_back(PersonId{static_cast<std::uint32_t>(person.size() + 100)});
        effet.push_back(c.effet);
        base.push_back(c.pension);
        complementaire.push_back(c.complementaire);
        decote.emplace_back(c.decote);
        duree.emplace_back(c.duree);
        requise.emplace_back(172);
        cotises.emplace_back(c.cotises);
        enfants.emplace_back(c.enfants);
        complement.emplace_back(-1);
        servi.emplace_back(-1);
    }

    template <class Backend>
    BatchResult run(const Backend& backend) {
        return backend.minimum_rg(
            MinimumRgIn{person, effet, base, complementaire, decote, duree, requise, cotises, enfants},
            MinimumRgOut{complement, servi});
    }
};

/// Complément d'un seul départ.
template <class Backend>
Cents complement(const Backend& backend, const Cas& c) {
    Lot lot;
    lot.add(c);
    REQUIRE(lot.run(backend).has_value());
    return lot.complement.front();
}

}  // namespace

TEMPLATE_TEST_CASE("minimum contributif : cas types", "[fast][legislation]", CatalaBackend, NativeBackend) {
    const TestType backend{baremes()};
    Lot lot;
    lot.add({});                                                                     // 1 : carrière complète
    lot.add({.pension = Cents{50'000}, .cotises = 119});                             // 2 : 119 cotisés
    lot.add({.pension = Cents{50'000}, .cotises = 120});                             // 3 : 120 cotisés
    lot.add({.pension = Cents{30'000}, .duree = 86, .cotises = 80});                 // 4 : 67 ans, carrière courte
    lot.add({.pension = Cents{60'000}, .duree = 130, .cotises = 125});               // 4 bis : montant majoré
    lot.add({.pension = Cents{60'000}, .decote = 1, .duree = 171, .cotises = 171});  // 5 : décote
    lot.add({.pension = Cents{95'000}});                                             // 6 : au-dessus du minimum
    lot.add({.enfants = 3});                                                         // 7 : trois enfants
    lot.add({.complementaire = Cents{60'000}});                                      // 8 : plafond dépassé
    lot.add({.complementaire = Cents{90'000}});                                      // 8 bis : complément effacé
    lot.add({.complementaire = Cents{60'000}, .enfants = 3});                        // 9 : plafond, trois enfants
    lot.add({.duree = 180, .cotises = 175});                                         // 10 : durée longue
    REQUIRE(lot.run(backend).has_value());
    CHECK(lot.complement == std::vector<Cents>{Cents{20'394}, Cents{25'629}, Cents{35'930}, Cents{7'815}, Cents{7'891},
                                               Cents{0}, Cents{0}, Cents{20'394}, Cents{11'089}, Cents{0},
                                               Cents{3'717}, Cents{20'394}});
    CHECK(lot.servi == std::vector<Cents>{Cents{20'394}, Cents{25'629}, Cents{35'930}, Cents{7'815}, Cents{7'891},
                                          Cents{0}, Cents{0}, Cents{22'433}, Cents{11'089}, Cents{0}, Cents{4'089},
                                          Cents{20'394}});
}

TEMPLATE_TEST_CASE("minimum contributif : leviers de réforme", "[fast][legislation]", CatalaBackend, NativeBackend) {
    const auto reforme = [](auto levier) {
        ReformeRg r;
        r.minimum_effet_a_partir_du = date(2026, 1, 1);
        levier(r);
        return TestType{baremes(), r};
    };
    const Cas cotises_119{.pension = Cents{50'000}, .cotises = 119};
    const auto majore = reforme([](ReformeRg& r) { r.coefficient_minimum_majore = Taux{113'405}; });
    CHECK(complement(majore, {}) == Cents{32'511});
    CHECK(complement(majore, cotises_119) == Cents{25'629});  // montant simple : inchangé
    // Au 1er décembre 2025 : 10 720,72 / 12 − 700 = 193,393… €, droit en vigueur.
    CHECK(complement(majore, {.effet = date(2025, 12, 1)}) == Cents{19'339});
    const auto simple = reforme([](ReformeRg& r) { r.coefficient_minimum_simple = Taux{110'000}; });
    CHECK(complement(simple, cotises_119) == Cents{33'192});
    const auto seuil = reforme([](ReformeRg& r) { r.seuil_minimum_majore = Trimestres{100}; });
    CHECK(complement(seuil, cotises_119) == Cents{35'844});
    const auto plafond = reforme([](ReformeRg& r) { r.coefficient_plafond_minimum = Taux{110'000}; });
    CHECK(complement(plafond, {.complementaire = Cents{60'000}}) == Cents{20'394});
}

TEST_CASE("minimum contributif : échecs", "[fast][legislation]") {
    const CatalaBackend backend{baremes()};
    Lot lot;
    lot.add({.effet = date(2012, 12, 1)});  // avant les barèmes publiés
    lot.add({.duree = 100, .cotises = 101});
    lot.add({});
    const BatchResult r = lot.run(backend);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error() == std::vector<LegislationFailure>{{PersonId{100}, LegislationError::MissingBareme},
                                                       {PersonId{101}, LegislationError::AssertionFailed}});
    CHECK(lot.complement[2] == Cents{20'394});
    lot.enfants.pop_back();
    const BatchResult s = lot.run(backend);
    REQUIRE_FALSE(s.has_value());
    CHECK(s.error() == std::vector<LegislationFailure>{{PersonId::invalid(), LegislationError::SizeMismatch}});
}

TEST_CASE("minimum contributif : barèmes projetés depuis 2024", "[fast][legislation]") {
    // Hypothèses du COR. En euros de 2020 : valeurs de docs/sources-J3.md, § 6, calculées
    // à part. Au 1er janvier 2024 : les valeurs publiées.
    const macro::IndicesMacro indices{cor_hypotheses(), Year{2009}, Year{2040}};
    const auto b = baremes_depuis_hypotheses(baremes(), indices, Year{2010}, Year{2040});
    REQUIRE(b.has_value());
    const auto montants = [&](int annee) { return minimum_en_vigueur(b->minimum_contributif, date(annee, 7, 1)); };
    for (const int annee : {2010, 2020}) {  // euros constants avant 2020
        INFO("année " << annee);
        CHECK(montants(annee) == MinimumContributifDate{date(annee, 1, 1), Cents{748'973}, Cents{895'187}});
        CHECK(montant_en_vigueur(b->minimum_contributif_plafond, date(annee, 1, 1)) == Cents{116'437});
    }
    CHECK(montants(2024) == MinimumContributifDate{date(2024, 1, 1), Cents{879'638}, Cents{1'051'361}});
    CHECK(montant_en_vigueur(b->minimum_contributif_plafond, date(2024, 12, 1)) == Cents{136'751});
    // Ensuite, le salaire moyen, sans arrondis enchaînés.
    const double hausse = indices.salaire(Year{2040}) / indices.salaire(Year{2024});
    CHECK(montants(2040)->majore == Cents{std::llround(1'051'361 * hausse)});
    CHECK_FALSE(montants(2009).has_value());
}

TEST_CASE("minimum contributif : revalorisé avec la pension", "[fast][legislation]") {
    // Prix + 1,5 % en 2021 : coefficient de 1,015 au 1er janvier 2022. Chaque montant est
    // revalorisé à part : 903,94 → 917,499 1 ; 203,94 → 206,999 1.
    const ContexteRg& ctx = reference_legislation();
    LotServiceRg lot;
    lot.ajouter(PersonId{1}, MontantsPensionRg{Cents{90'394}, Cents{70'000}, Cents{0}, Cents{70'000}, Cents{20'394}},
                date(2021, 3, 1));
    lot.ajouter(PersonId{2}, MontantsPensionRg{Cents{70'000}, Cents{70'000}, Cents{0}, Cents{70'000}}, date(2021, 3, 1));
    REQUIRE(lot.executer(ctx, Year{2022}).has_value());
    CHECK(lot.montants(0) ==
          MontantsPensionRg{Cents{91'750}, Cents{71'050}, Cents{0}, Cents{71'050}, Cents{20'700}});
    CHECK(lot.montants(1) == MontantsPensionRg{Cents{71'050}, Cents{71'050}, Cents{0}, Cents{71'050}, Cents{0}});
}

TEST_CASE("minimum contributif : de la carrière à la pension", "[fast][legislation]") {
    // Quatre départs au 1er juillet 2019, à 62 ans, avec ou sans la durée requise. Barèmes
    // des hypothèses de test, constants avant 2020.
    const ContexteRg& ctx = reference_legislation();
    const BaremesRg b = *baremes_depuis_hypotheses(baremes(), *ctx.indices, Year{1910}, Year{2030});
    const MinimumContributifDate m = *minimum_en_vigueur(b.minimum_contributif, date(2019, 7, 1));
    const Cents plafond = *montant_en_vigueur(b.minimum_contributif_plafond, date(2019, 7, 1));

    Population pop{Year{2020}};
    const auto retraite = [&](Cents salaire, int debut, EpisodeState emploi = EpisodeState::EmploymentPrivate) {
        const PersonId p = add_person(pop, add_household(pop), date(1957, 1, 10));
        add_episode(pop, p, date(debut, 1, 1), date(2019, 7, 1), emploi, salaire);
        add_episode(pop, p, date(2019, 7, 1), std::nullopt, EpisodeState::Retirement, Cents{0});
        return p;
    };
    const PersonId modeste = retraite(Cents{1'000'000}, 1976);
    const PersonId publique = retraite(Cents{1'000'000}, 1976, EpisodeState::EmploymentFpSedentaire);
    const PersonId aisee = retraite(Cents{3'000'000}, 1976);
    const PersonId decote = retraite(Cents{1'000'000}, 1981);
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, ctx, DepartureParams{}, rng::Seed{0},
                            rng::Replication{0});
    REQUIRE(r.has_value());
    CHECK(validate(*r).empty());
    CHECK(audit_legislation(*r, ctx).empty());

    const auto ligne = [&](PersonId p, Regime regime) {
        std::optional<PensionId> out;
        for (const PensionId k : r->table<Pensions>().row_ids()) {
            if (r->get<pensions::Person>()[k] == p && r->get<pensions::Regime>()[k] == regime) {
                out = k;
            }
        }
        return out;
    };
    const auto base = r->get<pensions::BaseAmount>();
    const auto surcote = r->get<pensions::SurcoteAmount>();
    const auto complement = r->get<pensions::MinimumAmount>();
    const auto servi = r->get<pensions::MonthlyAmount>();

    // Carrière complète et cotisée : portée au montant majoré, avant la surcote, qui se
    // calcule sur la pension et s'ajoute. La complémentaire laisse le total
    // sous le plafond.
    const PensionId pm = *ligne(modeste, Regime::Rg);
    const Cents cible{std::llround(static_cast<double>(m.majore.value()) / 12.0)};
    CHECK(base[pm] < cible);
    CHECK(std::abs((base[pm] + complement[pm] - cible).value()) <= 1);
    CHECK(surcote[pm] > Cents{0});
    CHECK(std::abs((servi[pm] - base[pm] - surcote[pm] - complement[pm]).value()) <= 1);
    CHECK(r->get<pensions::AmountAtStart>()[pm] == servi[pm]);
    const PensionId am = *ligne(modeste, Regime::AgircArrco);
    CHECK(servi[pm] + servi[am] < plafond);
    CHECK(complement[am] == Cents{0});
    // Une carrière publique ne donne ni pension du régime général, donc ni ce minimum, ni
    // points. Il ouvre le minimum garanti : 174 trimestres de services, le montant plein,
    // 16 396,19 € en 2026, soit 15 219,93 € jusqu'en 2020 : 1 268,33 € par mois.
    CHECK_FALSE(ligne(publique, Regime::Rg).has_value());
    CHECK_FALSE(ligne(publique, Regime::AgircArrco).has_value());
    const std::optional<PensionId> sre = ligne(publique, Regime::Sre);
    const PensionId pp = sre ? *sre : *ligne(publique, Regime::Cnracl);
    CHECK(servi[pp] == Cents{126'833});
    CHECK(complement[pp] > Cents{0});
    CHECK(base[pp] + surcote[pp] + complement[pp] == servi[pp]);

    // Au-dessus du minimum : pension calculée, au centime.
    const PensionId pa = *ligne(aisee, Regime::Rg);
    CHECK(complement[pa] == Cents{0});
    CHECK(std::abs((servi[pa] - base[pa] - surcote[pa]).value()) <= 1);

    // Avec une décote : pas de minimum, bien que la pension soit plus basse encore.
    const PensionId pd = *ligne(decote, Regime::Rg);
    CHECK(base[pd] < base[pm]);
    CHECK(r->get<pensions::BaseAmountTauxPlein>()[pd] > base[pd]);
    CHECK(complement[pd] == Cents{0});
    CHECK(servi[pd] == base[pd]);
}
