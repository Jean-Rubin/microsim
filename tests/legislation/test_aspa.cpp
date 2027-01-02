// Allocation de solidarité aux personnes âgées (J3, tâche 9).
//
// Les cas types sont ceux de legislation/commun/tests/test_aspa.catala_fr (calculs
// détaillés à la main dans ce fichier) : on vérifie ici que l'adaptateur donne les mêmes
// montants que Clerk, avec les barèmes chargés depuis legislation/baremes/. Le backend
// natif écarte lui-même les foyers sans droit : test différentiel plus bas.

#include "support/engine_support.hpp"

#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/native_backend.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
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

/// Un foyer ; par défaut le cas 1 : une personne seule de 70 ans, sans ressources.
struct Cas {
    Date calcul = date(2026, 7, 1);
    Date naissance = date(1956, 3, 15);
    std::optional<Date> partenaire = std::nullopt;
    Cents pensions{0};
    Cents activite{0};
    Cents autres{0};
    std::optional<Date> carriere_longue = std::nullopt;
    std::optional<Date> carriere_longue_partenaire = std::nullopt;
    bool demande = true;
    bool demande_partenaire = true;
    std::optional<Date> inaptitude = std::nullopt;
    std::optional<Date> inaptitude_partenaire = std::nullopt;
};

struct Lot {
    std::vector<PersonId> person;
    std::vector<Date> calcul, naissance;
    std::vector<std::optional<Date>> partenaire, carriere_longue, carriere_longue_partenaire;
    std::vector<Cents> pensions, activite, autres, allocation, allocation_partenaire;
    std::vector<std::uint8_t> demande, demande_partenaire;
    std::vector<std::optional<Date>> inaptitude, inaptitude_partenaire;

    void add(const Cas& c) {
        person.push_back(PersonId{static_cast<std::uint32_t>(person.size() + 100)});
        calcul.push_back(c.calcul);
        naissance.push_back(c.naissance);
        partenaire.push_back(c.partenaire);
        carriere_longue.push_back(c.carriere_longue);
        carriere_longue_partenaire.push_back(c.carriere_longue_partenaire);
        pensions.push_back(c.pensions);
        activite.push_back(c.activite);
        autres.push_back(c.autres);
        demande.push_back(c.demande ? 1 : 0);
        demande_partenaire.push_back(c.demande_partenaire ? 1 : 0);
        inaptitude.push_back(c.inaptitude);
        inaptitude_partenaire.push_back(c.inaptitude_partenaire);
        allocation.emplace_back(-1);
        allocation_partenaire.emplace_back(-1);
    }

    template <class Backend>
    BatchResult run(const Backend& backend) {
        return backend.aspa(AspaIn{person, calcul, naissance, partenaire, carriere_longue,
                                   carriere_longue_partenaire, pensions, activite, autres, demande,
                                   demande_partenaire, inaptitude, inaptitude_partenaire},
                            AspaOut{allocation, allocation_partenaire});
    }
};

using Paire = std::pair<Cents, Cents>;

constexpr Paire paire(std::int64_t a, std::int64_t b = 0) { return {Cents{a}, Cents{b}}; }

/// Allocations d'un seul foyer : de la personne, puis du partenaire.
template <class Backend>
Paire montants_dus(const Backend& backend, const Cas& c) {
    Lot lot;
    lot.add(c);
    REQUIRE(lot.run(backend).has_value());
    return {lot.allocation.front(), lot.allocation_partenaire.front()};
}

constexpr Date kDe60Ans = date(1966, 2, 10);
constexpr Date kDe68Ans = date(1958, 5, 20);

}  // namespace

TEMPLATE_TEST_CASE("ASPA : cas types", "[fast][legislation]", CatalaBackend, NativeBackend) {
    const TestType backend{baremes()};
    const std::vector<std::pair<Cas, Paire>> cas{
        {{}, paire(104'359)},                                                                // 1 : seul
        {{.calcul = date(2026, 3, 1), .naissance = date(1961, 3, 15)}, paire(0)},            // 2 : 64 ans
        {{.calcul = date(2026, 4, 1), .naissance = date(1961, 3, 15)}, paire(104'359)},      // 65 ans
        {{.calcul = date(2026, 4, 1), .naissance = date(1961, 4, 1)}, paire(104'359)},
        {{.calcul = date(2026, 4, 1), .naissance = date(1961, 4, 2)}, paire(0)},
        {{.pensions = Cents{40'000 + 12'000 + 15'000 + 4'550}}, paire(32'809)},              // 3 : réversions
        {{.pensions = Cents{52'000}}, paire(52'359)},
        {{.pensions = Cents{104'360}}, paire(0)},                                            // 4 : nulle
        {{.pensions = Cents{104'300}}, paire(59)},
        {{.partenaire = kDe60Ans}, paire(104'359)},                                          // 5 : un allocataire
        {{.partenaire = kDe60Ans, .pensions = Cents{90'000}}, paire(72'018)},
        {{.naissance = kDe60Ans, .partenaire = date(1956, 3, 15), .pensions = Cents{90'000}}, paire(0, 72'018)},
        {{.partenaire = kDe68Ans}, paire(81'009, 81'009)},                                   // 6 : deux allocataires
        {{.partenaire = kDe68Ans, .pensions = Cents{100'000}}, paire(31'009, 31'009)},
        {{.naissance = kDe60Ans, .partenaire = date(1970, 2, 10)}, paire(0)},                // 7 : aucun droit
        {{.pensions = Cents{50'000}, .activite = Cents{1'000'000}}, paire(25'717)},          // 8 : activité
        {{.pensions = Cents{50'000}, .activite = Cents{600'000}}, paire(54'359)},
        {{.pensions = Cents{50'000}, .autres = Cents{600'000}}, paire(4'359)},
        {{.partenaire = kDe60Ans, .activite = Cents{3'000'000}}, paire(3'170)},              // 9 : couple
        {{.naissance = date(1960, 3, 10), .pensions = Cents{15'000 + 22'000 + 1'000 + 18'000 + 33'493}},
         paire(14'866)},                                                                     // 11 : polypensionnée
        // 13 : un seul membre du couple demande, puis aucun
        {{.partenaire = kDe68Ans, .demande_partenaire = false}, paire(104'359)},
        {{.partenaire = kDe68Ans, .pensions = Cents{100'000}, .demande_partenaire = false}, paire(62'018)},
        {{.partenaire = kDe68Ans, .pensions = Cents{100'000}, .demande = false}, paire(0, 62'018)},
        {{.partenaire = kDe68Ans, .demande = false, .demande_partenaire = false}, paire(0)},
        {{.demande = false}, paire(0)},
        {{.partenaire = kDe60Ans, .demande = false}, paire(0)},
        // 12 : carrière longue, 62 ans pour un effet à compter du 1/9/2023
        {{.calcul = date(2026, 3, 1), .naissance = date(1964, 3, 15), .carriere_longue = date(2025, 1, 1)}, paire(0)},
        {{.calcul = date(2026, 4, 1), .naissance = date(1964, 3, 15), .carriere_longue = date(2025, 1, 1)},
         paire(104'359)},
        {{.calcul = date(2026, 4, 1), .naissance = date(1962, 3, 15), .carriere_longue = date(2023, 8, 1)}, paire(0)},
        {{.calcul = date(2026, 4, 1), .naissance = date(1962, 3, 15), .carriere_longue = date(2023, 9, 1)},
         paire(104'359)},
        {{.calcul = date(2026, 4, 1), .naissance = kDe60Ans, .partenaire = date(1964, 3, 15),
          .pensions = Cents{90'000}, .carriere_longue_partenaire = date(2025, 1, 1)},
         paire(0, 72'018)},
        {{.calcul = date(2026, 4, 1), .naissance = date(1957, 5, 20), .partenaire = date(1964, 3, 15),
          .pensions = Cents{90'000}, .carriere_longue_partenaire = date(2025, 1, 1)},
         paire(36'009, 36'009)},
        // 14 : inapte ou ex-invalide, dès l'effet de sa pension
        {{.naissance = date(1964, 1, 15), .pensions = Cents{50'000}, .inaptitude = date(2026, 2, 1)}, paire(54'359)},
        {{.naissance = date(1964, 1, 15), .pensions = Cents{50'000}}, paire(0)},
        {{.naissance = date(1964, 1, 15), .pensions = Cents{50'000}, .inaptitude = date(2026, 8, 1)}, paire(0)},
        {{.partenaire = date(1964, 1, 15), .inaptitude_partenaire = date(2026, 2, 1)}, paire(81'009, 81'009)},
    };
    Lot lot;
    for (const auto& [c, attendu] : cas) {
        lot.add(c);
    }
    REQUIRE(lot.run(backend).has_value());
    for (std::size_t i = 0; i < cas.size(); ++i) {
        CAPTURE(i);
        CHECK(Paire{lot.allocation[i], lot.allocation_partenaire[i]} == cas[i].second);
    }
}

TEMPLATE_TEST_CASE("ASPA : leviers de réforme", "[fast][legislation]", CatalaBackend, NativeBackend) {
    // Cas 10. Montants relevés de 10 % (seul) et 5 % (couple), âge de 64 ans, au
    // 1/1/2027 ; l'année suivante n'a pas de barème publié, d'où les montants de 2026.
    BaremesRg b = baremes();
    b.annuel.push_back({Year{2027}, b.annuel.back().plafond_annuel, b.annuel.back().smic_horaire_1er_janvier});
    const TestType backend{b,
                           {},
                           {},
                           ReformeAspa{.effet_a_partir_du = date(2027, 1, 1),
                                       .coefficient_montant_seul = Taux{110'000},
                                       .coefficient_montant_couple = Taux{105'000},
                                       .age = std::chrono::months{64 * 12},
                                       .age_carriere_longue = std::chrono::months{63 * 12}}};
    const Date avant = date(2026, 12, 1);
    const Date apres = date(2027, 1, 1);
    CHECK(montants_dus(backend, {.calcul = avant}) == paire(104'359));
    CHECK(montants_dus(backend, {.calcul = apres}) == paire(114'795));  // allocation déjà servie comprise
    CHECK(montants_dus(backend, {.calcul = apres, .partenaire = kDe68Ans}) == paire(85'059, 85'059));
    // 64 ans en mars 2026.
    CHECK(montants_dus(backend, {.calcul = avant, .naissance = date(1962, 3, 15)}) == paire(0));
    CHECK(montants_dus(backend, {.calcul = apres, .naissance = date(1962, 3, 15)}) == paire(114'795));
    // Carrière longue : 62 ans avant la réforme, 63 ans ensuite. Nés en mars 1964 et 1963.
    const std::optional<Date> parti = date(2025, 1, 1);
    CHECK(montants_dus(backend, {.calcul = avant, .naissance = date(1964, 3, 15), .carriere_longue = parti}) ==
          paire(104'359));
    CHECK(montants_dus(backend, {.calcul = apres, .naissance = date(1964, 3, 15), .carriere_longue = parti}) ==
          paire(0));
    CHECK(montants_dus(backend, {.calcul = apres, .naissance = date(1963, 3, 15), .carriere_longue = parti}) ==
          paire(114'795));
}

TEMPLATE_TEST_CASE("ASPA : erreurs par ligne et de taille", "[fast][legislation]", CatalaBackend, NativeBackend) {
    const TestType backend{baremes()};
    Lot lot;
    lot.add({.calcul = date(2013, 1, 1), .naissance = date(1940, 1, 1)});  // avant la première ligne d'aspa.csv
    lot.add({.calcul = date(2026, 7, 2)});                                 // pas un 1er du mois
    lot.add({});
    lot.add({.pensions = Cents{-1}});
    const BatchResult r = lot.run(backend);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error() == std::vector<LegislationFailure>{{PersonId{100}, LegislationError::MissingBareme},
                                                       {PersonId{101}, LegislationError::AssertionFailed},
                                                       {PersonId{103}, LegislationError::AssertionFailed}});
    CHECK(lot.allocation[2] == Cents{104'359});
    Lot sans_demande = lot;
    sans_demande.demande.pop_back();
    const BatchResult demande = sans_demande.run(backend);
    REQUIRE_FALSE(demande.has_value());
    CHECK(demande.error() == std::vector<LegislationFailure>{{PersonId::invalid(), LegislationError::SizeMismatch}});
    lot.autres.pop_back();
    const BatchResult taille = lot.run(backend);
    REQUIRE_FALSE(taille.has_value());
    CHECK(taille.error() == std::vector<LegislationFailure>{{PersonId::invalid(), LegislationError::SizeMismatch}});
}

TEST_CASE("ASPA : ressources et allocation ne dépassent jamais le plafond du foyer", "[fast][legislation]") {
    // Balayage : pensions de 0 à 1 800 € par mois, quatre foyers. L'allocation décroît avec
    // les ressources, ne dépend pas de l'ordre des membres, et comble l'écart au plafond à
    // un centime par allocataire et par mois près, sauf couple à un seul allocataire.
    const CatalaBackend backend{baremes()};
    const AspaDatee m = *aspa_en_vigueur(baremes().aspa, date(2026, 7, 1));
    for (const std::optional<Date> partenaire : {std::optional<Date>{}, std::optional{kDe60Ans}, std::optional{kDe68Ans}}) {
        const Cents plafond = partenaire ? m.couple : m.seul;
        Cents precedente{1'000'000};
        for (std::int64_t p = 0; p <= 180'000; p += 7'321) {
            CAPTURE(p, partenaire.has_value());
            const Paire a = montants_dus(backend, {.partenaire = partenaire, .pensions = Cents{p}});
            const Cents total = a.first + a.second;
            CHECK(total <= precedente);
            CHECK(a.first * std::int64_t{12} <= m.seul);
            CHECK(((total == Cents{0}) || (total + Cents{p}) * std::int64_t{12} <= plafond));
            if (partenaire) {
                const Paire inverse = montants_dus(
                    backend, {.naissance = *partenaire, .partenaire = date(1956, 3, 15), .pensions = Cents{p}});
                CHECK(inverse == Paire{a.second, a.first});
            }
            if (partenaire != std::optional{kDe60Ans} && Cents{p} * std::int64_t{12} < plafond) {
                CHECK((total + Cents{p} + Cents{2}) * std::int64_t{12} > plafond);
            }
            precedente = total;
        }
    }
}

TEST_CASE("ASPA : le tri natif des foyers sans droit donne les mêmes résultats que Catala", "[fast][legislation]") {
    // Grille autour des seuils : âge requis à un jour près (levier compris, 29 février),
    // pensions à quelques centimes du plafond, avant et après la date d'effet de la réforme.
    BaremesRg b = baremes();
    b.annuel.push_back({Year{2027}, b.annuel.back().plafond_annuel, b.annuel.back().smic_horaire_1er_janvier});
    const ReformeAspa hausse{.effet_a_partir_du = date(2027, 1, 1),
                             .coefficient_montant_seul = Taux{113'333},
                             .coefficient_montant_couple = Taux{91'111},
                             .age = std::chrono::months{62 * 12 + 5},
                             .age_carriere_longue = std::chrono::months{61 * 12}};
    const ReformeAspa supprimee{.effet_a_partir_du = std::nullopt,
                                .coefficient_montant_seul = Taux{0},
                                .coefficient_montant_couple = Taux{0},
                                .age = std::nullopt,
                                .age_carriere_longue = std::nullopt};
    for (const ReformeAspa& reforme : {ReformeAspa{}, hausse, supprimee}) {
        const CatalaBackend catala{b, {}, {}, reforme};
        const NativeBackend natif{b, {}, {}, reforme};
        Lot lot;
        for (const Date calcul : {date(2024, 3, 1), date(2026, 7, 1), date(2027, 1, 1)}) {
            const AspaDatee m = *aspa_en_vigueur(b.aspa, calcul);
            const std::chrono::year_month_day c{calcul};
            std::vector<Date> naissances{date(1960, 2, 29), date(1959, 2, 28), date(1959, 3, 1), date(1990, 1, 1)};
            for (const std::chrono::months age : {std::chrono::months{65 * 12}, std::chrono::months{62 * 12 + 5},
                                                  std::chrono::months{62 * 12}, std::chrono::months{61 * 12}}) {
                const Date pile{c - age};
                naissances.insert(naissances.end(), {pile, pile - std::chrono::days{1}, pile + std::chrono::days{1}});
            }
            std::vector<Cents> pensions{Cents{0}, Cents{300'000}};
            for (const std::int64_t annuel : {m.seul.value(), m.couple.value(), m.seul.value() * 113'333 / 100'000,
                                              m.couple.value() * 91'111 / 100'000}) {
                for (std::int64_t ecart = -1; ecart <= 2; ++ecart) {
                    pensions.emplace_back(annuel / 12 + ecart);
                }
            }
            // Effets d'une carrière longue autour du 1er septembre 2023 et de la date de calcul, chacun
            // à son tour : le pas, premier avec les tailles des autres boucles, les croise toutes.
            const std::array<std::optional<Date>, 5> effets{std::nullopt, date(2023, 8, 1), date(2023, 9, 1), calcul,
                                                            calcul + std::chrono::days{31}};
            std::size_t tour = 0;
            const auto effet = [&] { return effets[tour++ % effets.size()]; };
            for (const Date naissance : naissances) {
                for (const Cents p : pensions) {
                    for (const Cents activite : {Cents{0}, Cents{1'500'000}}) {
                        lot.add({.calcul = calcul, .naissance = naissance, .pensions = p, .activite = activite,
                                 .carriere_longue = effet(), .inaptitude = effets[(tour / 3) % effets.size()]});
                        for (const Date partenaire : naissances) {
                            lot.add({.calcul = calcul,
                                     .naissance = naissance,
                                     .partenaire = partenaire,
                                     .pensions = p,
                                     .activite = activite,
                                     .carriere_longue = effet(),
                                     .carriere_longue_partenaire = effets[(tour / 5) % effets.size()],
                                     .demande = tour % 4 != 0,
                                     .demande_partenaire = tour % 3 != 0,
                                     .inaptitude = effets[(tour / 7) % effets.size()],
                                     .inaptitude_partenaire = effets[(tour / 11) % effets.size()]});
                        }
                    }
                }
            }
        }
        // Lignes refusées, qui auraient été écartées sur leurs pensions ou leur âge.
        lot.add({.calcul = date(2026, 7, 2), .pensions = Cents{900'000}});
        lot.add({.pensions = Cents{900'000}, .activite = Cents{-1}});
        lot.add({.naissance = date(1990, 1, 1), .autres = Cents{-1}});
        lot.add({.calcul = date(2013, 1, 1), .naissance = date(1990, 1, 1)});
        Lot lot_natif = lot;
        const BatchResult attendu = lot.run(catala);
        const BatchResult obtenu = lot_natif.run(natif);
        REQUIRE_FALSE(attendu.has_value());
        CHECK(attendu.error().size() == 4);
        REQUIRE_FALSE(obtenu.has_value());
        CHECK(obtenu.error() == attendu.error());
        std::size_t servis = 0;
        for (std::size_t i = 0; i + 4 < lot.person.size(); ++i) {
            if (lot.allocation[i] != lot_natif.allocation[i] ||
                lot.allocation_partenaire[i] != lot_natif.allocation_partenaire[i]) {
                CAPTURE(i, lot.calcul[i], lot.naissance[i], lot.pensions[i].value());
                CHECK(lot_natif.allocation[i] == lot.allocation[i]);
                CHECK(lot_natif.allocation_partenaire[i] == lot.allocation_partenaire[i]);
            }
            servis += lot.allocation[i] + lot.allocation_partenaire[i] > Cents{0} ? 1U : 0U;
        }
        CHECK((servis > 0) == (reforme != supprimee));
    }
}

TEST_CASE("ASPA : barème publié et projeté", "[fast][legislation]") {
    const auto publie = [&](Date d) { return aspa_en_vigueur(baremes().aspa, d); };
    CHECK(publie(date(2026, 7, 1)) == AspaDatee{date(2026, 1, 1), Cents{1'252'314}, Cents{1'944'221}});
    CHECK(publie(date(2022, 6, 30))->seul == Cents{1'100'144});
    CHECK(publie(date(2022, 7, 1))->seul == Cents{1'144'149});  // hausse en cours d'année
    CHECK_FALSE(publie(date(2013, 3, 31)).has_value());

    // Barèmes de simulation : série publiée à ses dates, première valeur ramenée aux prix de l'année
    // précédente avant 2013, prix de l'année précédente après 2026.
    const macro::IndicesMacro indices{cor_hypotheses(), Year{2009}, Year{2040}};
    const auto b = baremes_depuis_hypotheses(baremes(), indices, Year{2010}, Year{2040});
    REQUIRE(b.has_value());
    const auto projete = [&](int annee) { return aspa_en_vigueur(b->aspa, date(annee, 7, 1)); };
    for (const int annee : {2013, 2020, 2021, 2022, 2026}) {
        INFO("année " << annee);
        CHECK(projete(annee) == publie(date(annee, 7, 1)));
    }
    // 2010 : 9 447,21 € en avril 2013 × 93.6992 / 98.8242 (prix de 2009 et de 2012).
    CHECK(projete(2010) == AspaDatee{date(2010, 1, 1), Cents{895'728}, Cents{1'390'668}});
    // 2040 : 19 442,21 × 1,0187 × 1,0161 × 1,0175^12.
    CHECK(projete(2040)->couple == Cents{2'478'229});
    CHECK_FALSE(projete(2009).has_value());
}
