// Minimum contributif du régime général (J3, tâche 7 ; J4, tâche 8 : tous régimes).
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
    std::int32_t requise = 172;
    std::int32_t autres_regimes = 0;  ///< trimestres cotisés ailleurs, ajoutés aux deux durées
    MontantsPensionRg publique{};
    Cents rente{0};
};

/// Polypensionné des cas 12 à 17 : 92 trimestres au régime général, 80 dans la fonction
/// publique.
Cas polypensionne(MontantsPensionRg publique = {}, std::int32_t autres_regimes = 80) {
    return {.pension = Cents{33'824},
            .duree = 92,
            .cotises = 92,
            .effet = date(2026, 9, 1),
            .requise = 170,
            .autres_regimes = autres_regimes,
            .publique = publique};
}

/// Pension publique : montant servi, base, surcote, minimum garanti.
MontantsPensionRg publique(std::int64_t servie, std::int64_t base, std::int64_t surcote = 0, std::int64_t minimum = 0) {
    return {Cents{servie}, Cents{base}, Cents{surcote}, Cents{base}, Cents{minimum}};
}

struct Lot {
    std::vector<PersonId> person;
    std::vector<Date> effet;
    std::vector<Cents> base;
    std::vector<Cents> complementaire;
    std::vector<Cents> publique_servie;
    std::vector<Cents> publique_base;
    std::vector<Cents> publique_surcote;
    std::vector<Cents> publique_minimum;
    std::vector<Cents> rente;
    std::vector<Trimestres> decote;
    std::vector<Trimestres> duree;
    std::vector<Trimestres> duree_tous_regimes;
    std::vector<Trimestres> requise;
    std::vector<Trimestres> cotises;
    std::vector<Trimestres> cotises_tous_regimes;
    std::vector<NombreEnfants> enfants;
    std::vector<Cents> surcote;  ///< vide : nulle
    std::vector<Cents> complement;
    std::vector<Cents> servi;

    void add(const Cas& c) {
        person.push_back(PersonId{static_cast<std::uint32_t>(person.size() + 100)});
        effet.push_back(c.effet);
        base.push_back(c.pension);
        complementaire.push_back(c.complementaire);
        publique_servie.push_back(c.publique.total);
        publique_base.push_back(c.publique.base);
        publique_surcote.push_back(c.publique.surcote);
        publique_minimum.push_back(c.publique.minimum);
        rente.push_back(c.rente);
        decote.emplace_back(c.decote);
        duree.emplace_back(c.duree);
        duree_tous_regimes.emplace_back(c.duree + c.autres_regimes);
        requise.emplace_back(c.requise);
        cotises.emplace_back(c.cotises);
        cotises_tous_regimes.emplace_back(c.cotises + c.autres_regimes);
        enfants.emplace_back(c.enfants);
        complement.emplace_back(-1);
        servi.emplace_back(-1);
    }

    template <class Backend>
    BatchResult run(const Backend& backend) {
        return backend.minimum_rg(
            MinimumRgIn{person, effet, base, complementaire, publique_servie, publique_base, publique_surcote,
                        publique_minimum, rente, decote, duree, duree_tous_regimes, requise, cotises,
                        cotises_tous_regimes, enfants, surcote},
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

TEMPLATE_TEST_CASE("minimum contributif : pensions prises de 1983 à 2012", "[fast][legislation][historique]",
                   CatalaBackend, NativeBackend) {
    // Cas 18 de test_rg_minimum.catala_fr : 120 trimestres au régime général, dont 60 cotisés, et 50
    // dans un autre régime. Montants lus dans le barème.
    const TestType backend{baremes()};
    const auto cas = [&](Date effet, std::int64_t pension, std::int64_t surcote, std::int32_t proratisation) {
        Lot lot;
        lot.add({.pension = Cents{pension},
                 .complementaire = Cents{200'000},
                 .duree = 120,
                 .cotises = 60,
                 .effet = effet,
                 .requise = proratisation,
                 .autres_regimes = 50});
        lot.surcote = {Cents{surcote}};
        REQUIRE(lot.run(backend).has_value());
        return lot.complement.front();
    };
    CHECK(cas(date(1992, 6, 1), 30'000, 0, 150) == Cents{5'456});
    CHECK(cas(date(2005, 6, 1), 38'000, 1'000, 154) == Cents{652});
    CHECK(cas(date(2009, 3, 1), 40'000, 1'000, 160) == Cents{2'171});  // dernier effet de la règle de 2004
    CHECK(cas(date(2009, 4, 1), 40'000, 1'000, 160) == Cents{1'671});
    CHECK(cas(date(2010, 6, 1), 40'000, 1'000, 160) == Cents{2'046});
    CHECK(cas(date(2012, 6, 1), 40'000, 1'000, 160) == Cents{0});
}

TEMPLATE_TEST_CASE("minimum contributif : cas types d'un polypensionné", "[fast][legislation]", CatalaBackend,
                   NativeBackend) {
    // Cas 12 à 17 : calculs dans test_rg_minimum.catala_fr, P8 dans docs/sources-J4.md, § 9.
    const TestType backend{baremes()};
    const MontantsPensionRg p8 = publique(100'588, 100'588);
    const MontantsPensionRg minimum_garanti = publique(95'644, 67'059, 1'676, 26'909);
    std::vector<std::pair<Cas, Cents>> cas{
        {polypensionne(p8), Cents{10'077}},                                      // 12 : écrêté par la pension publique
        {polypensionne(), Cents{14'526}},                                        // sans elle
        {polypensionne(publique(96'138, 96'138)), Cents{14'526}},                // juste sous le plafond
        {polypensionne({}, 78), Cents{15'095}},                                  // 13 : 170 tous régimes, puis 160
        {polypensionne({}, 68), Cents{15'095}},
        {polypensionne({}, 27), Cents{7'105}},  // 14, sur 170 : 119 cotisés ; 756,291 6 × 92 / 170 − 338,24
        {polypensionne({}, 28), Cents{15'095}},                                  // 120
        {polypensionne(publique(105'617, 100'588, 5'029)), Cents{10'077}},       // 15 : surcote publique
        {polypensionne(minimum_garanti), Cents{14'526}},                         // 16 : minimum garanti
    };
    cas.emplace_back(polypensionne(p8), Cents{8'877});  // 12 : avec une rente RAFP
    cas.back().first.rente = Cents{1'200};
    cas.emplace_back(polypensionne(minimum_garanti), Cents{13'021});
    cas.back().first.complementaire = Cents{2'000};
    cas.emplace_back(polypensionne({}, 20), Cents{49'795});  // 13 : le régime général suffit
    cas.back().first.duree = 170;
    cas.back().first.autres_regimes = 28;
    Lot lot;
    LotMinimumRg faits;
    for (const auto& [c, attendu] : cas) {
        lot.add(c);
        faits.ajouter(lot.person.back(), FaitsMinimumRg{.effet = c.effet,
                                                        .pension_base = c.pension,
                                                        .pension_complementaire = c.complementaire,
                                                        .publique = c.publique,
                                                        .rente_rafp = c.rente,
                                                        .decote = Trimestres{c.decote},
                                                        .duree_assurance = Trimestres{c.duree},
                                                        .duree_tous_regimes = lot.duree_tous_regimes.back(),
                                                        .duree_proratisation = Trimestres{c.requise},
                                                        .cotises = Trimestres{c.cotises},
                                                        .cotises_tous_regimes = lot.cotises_tous_regimes.back(),
                                                        .enfants_eus = NombreEnfants{c.enfants}});
    }
    REQUIRE(lot.run(backend).has_value());
    const ContexteRg ctx{LegislationBackendRef{backend}, reference_legislation().indices, test_parts_fp()};
    REQUIRE(faits.executer(ctx).has_value());
    for (std::size_t i = 0; i < cas.size(); ++i) {
        INFO("cas de rang " << i);
        CHECK(lot.complement[i] == cas[i].second);
        CHECK(faits.complement(i) == cas[i].second);
        CHECK(faits.complement_servi(i) == cas[i].second);
    }
    // Trois enfants : la majoration de la pension publique compte, sa surcote non.
    Cas enfants = polypensionne(publique(116'179, 100'588, 5'029));
    enfants.enfants = 3;
    CHECK(complement(backend, enfants) == Cents{0});
    enfants.publique = publique(69'300, 60'000, 3'000);
    CHECK(complement(backend, enfants) == Cents{14'526});
    ReformeRg r;
    r.seuil_minimum_majore = Trimestres{100};
    r.minimum_effet_a_partir_du = date(2026, 1, 1);
    CHECK(complement(TestType{baremes(), r}, polypensionne({}, 27)) == Cents{15'095});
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

TEMPLATE_TEST_CASE("majoration exceptionnelle de septembre 2023 : cas types", "[fast][legislation][historique]",
                   CatalaBackend, NativeBackend) {
    // Cas 19 de test_rg_minimum.catala_fr ; les trois premiers sont ceux de la circulaire CNAV n° 2023-21.
    struct CasMajoration {
        Cas cas;
        Cents servie, surcote, complement, attendue;
    };
    const std::vector<CasMajoration> cas{
        {{.pension = Cents{71094}, .complementaire = Cents{47000}, .decote = 0, .duree = 150, .cotises = 147, .effet = date(2020, 4, 1), .requise = 167, .autres_regimes = 30}, Cents{71094}, Cents{0}, Cents{0}, Cents{5035}},
        {{.pension = Cents{61094}, .complementaire = Cents{0}, .decote = 0, .duree = 170, .cotises = 146, .effet = date(2020, 4, 1), .requise = 167, .autres_regimes = 0}, Cents{71094}, Cents{0}, Cents{10000}, Cents{8742}},
        {{.pension = Cents{91094}, .complementaire = Cents{0}, .decote = 0, .duree = 167, .cotises = 160, .effet = date(2022, 4, 1), .requise = 167, .autres_regimes = 0}, Cents{91094}, Cents{0}, Cents{0}, Cents{0}},
        {{.pension = Cents{71094}, .complementaire = Cents{62000}, .decote = 0, .duree = 150, .cotises = 147, .effet = date(2020, 4, 1), .requise = 167, .autres_regimes = 30}, Cents{71094}, Cents{0}, Cents{0}, Cents{2129}},
        {{.pension = Cents{71094}, .complementaire = Cents{47000}, .decote = 0, .duree = 150, .cotises = 147, .effet = date(2020, 4, 1), .requise = 167, .autres_regimes = 30}, Cents{78194}, Cents{7100}, Cents{0}, Cents{5035}},
        {{.pension = Cents{30000}, .complementaire = Cents{0}, .decote = 0, .duree = 150, .cotises = 119, .effet = date(2020, 4, 1), .requise = 167, .autres_regimes = 0}, Cents{30000}, Cents{0}, Cents{0}, Cents{0}},
        {{.pension = Cents{30000}, .complementaire = Cents{0}, .decote = 1, .duree = 150, .cotises = 147, .effet = date(2020, 4, 1), .requise = 167, .autres_regimes = 0}, Cents{30000}, Cents{0}, Cents{0}, Cents{0}},
        {{.pension = Cents{30000}, .complementaire = Cents{0}, .decote = 0, .duree = 150, .cotises = 147, .effet = date(2023, 9, 1), .requise = 167, .autres_regimes = 0}, Cents{30000}, Cents{0}, Cents{0}, Cents{0}},
    };
    const auto majorations = [&](const auto& backend) {
        Lot lot;
        std::vector<Cents> servie;
        std::vector<Cents> complement;
        for (const CasMajoration& c : cas) {
            lot.add(c.cas);
            lot.surcote.push_back(c.surcote);
            servie.push_back(c.servie);
            complement.push_back(c.complement);
        }
        std::vector<Cents> r(cas.size(), Cents{-1});
        const MinimumRgIn faits{lot.person, lot.effet, lot.base, lot.complementaire, lot.publique_servie,
                                lot.publique_base, lot.publique_surcote, lot.publique_minimum, lot.rente, lot.decote,
                                lot.duree, lot.duree_tous_regimes, lot.requise, lot.cotises,
                                lot.cotises_tous_regimes, lot.enfants, lot.surcote};
        REQUIRE(backend.majoration_exceptionnelle_rg(MajorationExceptionnelleIn{faits, servie, complement}, r).has_value());
        return r;
    };
    const std::vector<Cents> r = majorations(TestType{baremes()});
    for (std::size_t i = 0; i < cas.size(); ++i) {
        INFO("cas de rang " << i);
        CHECK(r[i] == cas[i].attendue);
    }
    // Sans barème publié (barèmes d'hypothèses) : aucune majoration.
    BaremesRg sans = baremes();
    sans.majoration_exceptionnelle.clear();
    CHECK(majorations(TestType{sans}) == std::vector<Cents>(cas.size(), Cents{0}));
}

TEST_CASE("minimum contributif : échecs", "[fast][legislation]") {
    const CatalaBackend backend{baremes()};
    Lot lot;
    lot.add({.effet = date(1983, 3, 1)});  // avant les barèmes publiés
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

TEST_CASE("minimum contributif : barèmes publiés, puis projetés depuis 2026", "[fast][legislation]") {
    const macro::IndicesMacro indices{cor_hypotheses(), Year{2009}, Year{2040}};
    const auto b = baremes_depuis_hypotheses(baremes(), indices, Year{2010}, Year{2040});
    REQUIRE(b.has_value());
    const auto montants = [&](int annee) { return minimum_en_vigueur(b->minimum_contributif, date(annee, 7, 1)); };
    // Barème de la CNAV depuis avril 1983 (26 400 F, soit 4 024,65 €) ; aucun plafond avant 2012.
    CHECK(montants(1983) == MinimumContributifDate{date(1983, 4, 1), Cents{402'465}, Cents{402'465}});
    CHECK(montants(2010) == MinimumContributifDate{date(2010, 4, 1), Cents{714'775}, Cents{781'053}});
    CHECK_FALSE(montant_en_vigueur(b->minimum_contributif_plafond, date(2011, 12, 31)).has_value());
    CHECK(montant_en_vigueur(b->minimum_contributif_plafond, date(2012, 1, 1)) == Cents{100'500});
    // Le relèvement de septembre 2023 ne vaut plus pour les pensions prises avant lui.
    CHECK(montants(2023)->majore < Cents{950'000});
    CHECK(minimum_en_vigueur(b->minimum_contributif, date(2023, 9, 1))->majore == Cents{1'017'086});
    CHECK(montants(2024) == MinimumContributifDate{date(2024, 1, 1), Cents{879'638}, Cents{1'051'361}});
    // Le plafond suit le SMIC, relevé aussi en novembre 2024.
    CHECK(montant_en_vigueur(b->minimum_contributif_plafond, date(2024, 10, 31)) == Cents{136'751});
    CHECK(montant_en_vigueur(b->minimum_contributif_plafond, date(2024, 12, 1)) == Cents{139'444});
    // Après 2026, le salaire moyen, sans arrondis enchaînés.
    const double hausse = indices.salaire(Year{2040}) / indices.salaire(Year{2026});
    CHECK(montants(2040)->majore == Cents{std::llround(1'084'722 * hausse)});
    CHECK_FALSE(montants(1982).has_value());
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

namespace {

/// Emploi privé, puis public, jusqu'au départ.
struct Parcours {
    Date naissance;
    int debut;           ///< 1er janvier, emploi privé
    int recrutement;     ///< 1er janvier, emploi public
    Date depart;
    EpisodeState emploi_public;
    Cents salaire_prive;
    Cents salaire_public;
    int chomage = 0;  ///< années de chômage indemnisé entre les deux
};

PersonId ajouter(Population& pop, const Parcours& c) {
    const PersonId p = add_person(pop, add_household(pop), c.naissance);
    const Date recrutement = date(c.recrutement, 1, 1);
    const Date fin_du_prive = date(c.recrutement - c.chomage, 1, 1);
    add_episode(pop, p, date(c.debut, 1, 1), fin_du_prive, EpisodeState::EmploymentPrivate, c.salaire_prive);
    if (c.chomage > 0) {
        add_episode(pop, p, fin_du_prive, recrutement, EpisodeState::UnemploymentCompensated, Cents{0});
    }
    add_episode(pop, p, recrutement, c.depart, c.emploi_public, c.salaire_public);
    add_episode(pop, p, c.depart, std::nullopt, EpisodeState::Retirement, Cents{0});
    return p;
}

/// Ligne de droit propre d'une personne. Regime::Sre : la pension publique, quel que soit le
/// versant.
PensionId ligne_de(const Population& pop, PersonId p, Regime regime) {
    PensionId out = PensionId::invalid();
    for (const PensionId k : pop.table<Pensions>().row_ids()) {
        const Regime r = pop.get<pensions::Regime>()[k];
        if (pop.get<pensions::Person>()[k] == p && pop.get<pensions::Kind>()[k] == PensionKind::DroitPropre &&
            (r == regime || (is_public_base(r) && is_public_base(regime)))) {
            CHECK_FALSE(out.is_valid());
            out = k;
        }
    }
    REQUIRE(out.is_valid());
    return out;
}

}  // namespace

TEMPLATE_TEST_CASE("minimum contributif : pensions du même jour, durées tous régimes et plafond",
                   "[fast][legislation][fonction_publique]", TestLegislation, NativeTestLegislation) {
    // Départs le 1/7/2019, services sédentaires : toutes les pensions prennent effet ce jour-là,
    // RAFP comprise. Barèmes des hypothèses de test, constants avant 2020.
    const TestType legislation;
    const ContexteRg& ctx = legislation.context();
    const BaremesRg b = *baremes_depuis_hypotheses(baremes(), *ctx.indices, Year{1910}, Year{2030});
    const Date depart = date(2019, 7, 1);
    const MinimumContributifDate m = *minimum_en_vigueur(b.minimum_contributif, depart);
    const Cents plafond = *montant_en_vigueur(b.minimum_contributif_plafond, depart);
    constexpr EpisodeState kFp = EpisodeState::EmploymentFpSedentaire;
    constexpr Cents k7000{700'000};
    Population pop{Year{2020}};
    // Né le 10/1/1957, 166 trimestres requis. 24 ans dans le privé, 96 trimestres, puis 19 ans et
    // demi de services, 78 trimestres : 174 tous régimes.
    const PersonId ecrete = ajouter(pop, {date(1957, 1, 10), 1976, 2000, depart, kFp, k7000, Cents{1'500'000}});
    // Le même, mieux payé : même minimum garanti, mais sa RAFP est une rente.
    const PersonId rente = ajouter(pop, {date(1957, 1, 10), 1976, 2000, depart, kFp, k7000, Cents{3'450'000}});
    // Le même, recruté en 2012 : 144 et 30 trimestres, loin du plafond.
    const PersonId sous_plafond = ajouter(pop, {date(1957, 1, 10), 1976, 2012, depart, kFp, k7000, Cents{1'500'000}});
    // Né le 10/1/1952, taux plein par l'âge, 164 trimestres requis. 40 trimestres dans le privé,
    // 24 de chômage, 74 de services : 138 tous régimes, dont 114 cotisés.
    const PersonId cotises_114 = ajouter(pop, {date(1952, 1, 10), 1985, 2001, depart, kFp, k7000, Cents{1'500'000}, 6});
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, ctx, DepartureParams{}, rng::Seed{0},
                            rng::Replication{0});
    REQUIRE(r.has_value());
    CHECK(audit_legislation(*r, ctx).empty());

    const auto euros = [](Cents c) { return static_cast<double>(c.value()); };
    const auto base = [&](PersonId p) { return euros(r->get<pensions::BaseAmount>()[ligne_de(*r, p, Regime::Rg)]); };
    const auto complement = [&](PersonId p) {
        const PensionId rg = ligne_de(*r, p, Regime::Rg);
        CHECK(r->get<pensions::Start>()[rg] == depart);
        CHECK(r->get<pensions::BaseAmountTauxPlein>()[rg] == r->get<pensions::BaseAmount>()[rg]);
        return euros(r->get<pensions::MinimumAmount>()[rg]);
    };
    const auto effet = [&](PersonId p, Regime regime) {
        return euros(r->get<pensions::AmountAtStart>()[ligne_de(*r, p, regime)]);
    };
    // Pensions personnelles, sans complément ni surcote. Le plafond compte la complémentaire sans son
    // coefficient temporaire (EAD-079) : ici 1,10, car l'emploi dès 1976 ouvre une carrière longue à 60 ans.
    const auto complementaire = [&](PersonId p) {
        return euros(r->get<pensions::BaseAmountTauxPlein>()[ligne_de(*r, p, Regime::AgircArrco)]);
    };
    const auto total = [&](PersonId p) {
        return base(p) + effet(p, Regime::Sre) + complementaire(p) + effet(p, Regime::Rafp);
    };
    for (const PersonId p : {ecrete, rente}) {
        CHECK(std::abs(effet(p, Regime::AgircArrco) - 1.1 * complementaire(p)) <= 1.0);
        // La pension publique est portée au minimum garanti.
        CHECK(r->get<pensions::MinimumAmount>()[ligne_de(*r, p, Regime::Sre)] > Cents{0});
        CHECK(complement(p) > 100.0);
        CHECK(complement(p) < euros(m.majore) / 12.0 * 96.0 / 174.0 - base(p) - 100.0);
        CHECK(std::abs(total(p) + complement(p) - euros(plafond)) <= 1.0);
    }
    CHECK(r->get<pensions::Capital>()[ligne_de(*r, ecrete, Regime::Rafp)] > Cents{0});  // hors du total
    CHECK(effet(rente, Regime::Rafp) > 1'000.0);
    CHECK(complement(rente) < complement(ecrete) - 1'000.0);

    // Sous le plafond : 174 au dénominateur, non 166 ; montant simple sous 120 cotisés.
    CHECK(std::abs(complement(sous_plafond) + base(sous_plafond) - euros(m.majore) / 12.0 * 144.0 / 174.0) <= 1.0);
    CHECK(total(sous_plafond) + complement(sous_plafond) < euros(plafond));
    CHECK(std::abs(complement(cotises_114) + base(cotises_114) - euros(m.simple) / 12.0 * 64.0 / 164.0) <= 1.0);
    CHECK(total(cotises_114) + complement(cotises_114) < euros(plafond));
}

TEMPLATE_TEST_CASE("majoration exceptionnelle de septembre 2023 : de la carrière au montant servi",
                   "[fast][legislation][fonction_publique][historique]", TestLegislation, NativeTestLegislation) {
    // Départs le 1/2/2019, dès 62 ans, avec plus que les 166 trimestres requis, sans surcote ; prix, salaires et barèmes
    // observés. Montants de 2023 : 100 € au plus, minimum de 847,57 € et plafond de 1 352,23 €.
    const TestType legislation{ReformeRg{}, cor_hypotheses()};
    const ContexteRg& ctx = legislation.context();
    const Date depart = date(2019, 2, 1);
    Population pop{Year{2020}};
    // 43 ans au régime général, 172 trimestres.
    const PersonId complet = add_person(pop, add_household(pop), date(1957, 1, 10));
    add_episode(pop, complet, date(1976, 1, 1), depart, EpisodeState::EmploymentPrivate, Cents{1'200'000});
    add_episode(pop, complet, depart, std::nullopt, EpisodeState::Retirement, Cents{0});
    // 24 ans dans le privé, 96 trimestres, puis 19 ans de services publics.
    const PersonId ecrete = ajouter(pop, {date(1957, 1, 10), 1976, 2000, depart, EpisodeState::EmploymentFpSedentaire,
                                          Cents{1'200'000}, Cents{3'800'000}});
    auto rejouee = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, ctx, DepartureParams{}, rng::Seed{0},
                                  rng::Replication{0});
    REQUIRE(rejouee.has_value());
    Population& r = *rejouee;
    const EngineParams params = quiet_params();  // doit survivre au scheduler
    const auto simuler = [&](int derniere) {
        const AnnualScheduler scheduler = make_annual_scheduler(params, ctx);
        REQUIRE(simulate(r, scheduler, SimulationOptions{.seed = rng::Seed{1}, .last_year = Year{derniere}}).has_value());
    };
    simuler(2022);
    const auto servie = [&](PersonId p, Regime regime) {
        return r.get<pensions::MonthlyAmount>()[ligne_de(r, p, regime)].value();
    };
    const auto minimum = [&](PersonId p) { return r.get<pensions::MinimumAmount>()[ligne_de(r, p, Regime::Rg)].value(); };
    const std::int64_t rg_complet = servie(complet, Regime::Rg), minimum_complet = minimum(complet);
    const std::int64_t rg_ecrete = servie(ecrete, Regime::Rg), minimum_ecrete = minimum(ecrete);
    const std::int64_t autres = servie(ecrete, Regime::AgircArrco) + servie(ecrete, Regime::Sre) + servie(ecrete, Regime::Rafp);
    simuler(2023);
    CHECK(audit_legislation(r, ctx).empty());
    const auto majoration = [&](PersonId p) {
        return r.get<pensions::MajorationExceptionnelle>()[ligne_de(r, p, Regime::Rg)].value();
    };
    // Pension de 2024 : revalorisée de 5,3 %, majoration comprise. De même pour la part du minimum.
    const auto revalorise = [](std::int64_t c) { return (c * 1'053 + 500) / 1'000; };
    // Carrière complète : portée au minimum de septembre 2023.
    CHECK(majoration(complet) == std::min<std::int64_t>(10'000, 84'757 - rg_complet));
    CHECK(servie(complet, Regime::Rg) == revalorise(rg_complet + majoration(complet)));
    CHECK(minimum(complet) == revalorise(minimum_complet + majoration(complet)));
    // Polypensionné : 100 × 96 / 166 = 57,83 €, ramenés à ce que laisse le plafond.
    CHECK(majoration(ecrete) == 135'223 - rg_ecrete - autres);
    CHECK(majoration(ecrete) > 100);
    CHECK(majoration(ecrete) < 5'783);
    CHECK(servie(ecrete, Regime::Rg) == revalorise(rg_ecrete + majoration(ecrete)));
    CHECK(minimum(ecrete) == revalorise(minimum_ecrete + majoration(ecrete)));
}

TEMPLATE_TEST_CASE("minimum contributif : pension publique servie depuis dix ans",
                   "[fast][legislation][fonction_publique][effet_rg]", TestLegislation,
                   NativeTestLegislation) {
    // Né le 15/3/1962, agent actif parti le 1/4/2019, à 57 ans. Privé de 1980 à 1989, puis
    // 29 ans et 3 mois de services : 157 trimestres pour 169 requis. La pension du régime
    // général attend 67 ans, le 1/4/2029. La RAFP, une rente, a pris effet le 1/10/2024.
    const TestType legislation;
    const ContexteRg& ctx = legislation.context();
    const BaremesRg b = *baremes_depuis_hypotheses(baremes(), *ctx.indices, Year{1910}, Year{2035});
    const Date effet = date(2029, 4, 1);
    const MinimumContributifDate m = *minimum_en_vigueur(b.minimum_contributif, effet);
    const Cents plafond = *montant_en_vigueur(b.minimum_contributif_plafond, effet);
    Population pop{Year{2020}};
    const PersonId p = ajouter(pop, {date(1962, 3, 15), 1980, 1990, date(2019, 4, 1), EpisodeState::EmploymentFpActive,
                                     Cents{700'000}, Cents{3'750'000}});
    auto rejouee = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, ctx, DepartureParams{}, rng::Seed{0},
                                  rng::Replication{0});
    REQUIRE(rejouee.has_value());
    Population& r = *rejouee;
    const EngineParams params = quiet_params();  // doit survivre au scheduler
    const auto simuler = [&](int derniere) {
        const AnnualScheduler scheduler = make_annual_scheduler(params, ctx);
        const auto s = simulate(r, scheduler, SimulationOptions{.seed = rng::Seed{1}, .last_year = Year{derniere}});
        REQUIRE(s.has_value());
    };
    simuler(2028);
    // Pensions servies en 2029, donc le mois de l'effet au régime général.
    const auto servie = [&](Regime regime) { return r.get<pensions::MonthlyAmount>()[ligne_de(r, p, regime)]; };
    const Cents publique = servie(Regime::Sre);
    const Cents rafp = servie(Regime::Rafp);
    CHECK(rafp > Cents{1'000});
    CHECK(publique > r.get<pensions::AmountAtStart>()[ligne_de(r, p, Regime::Sre)] + Cents{10'000});
    simuler(2030);
    CHECK(audit_legislation(r, ctx).empty());

    const PensionId rg = ligne_de(r, p, Regime::Rg);
    const PensionId aa = ligne_de(r, p, Regime::AgircArrco);
    REQUIRE(r.get<pensions::Start>()[rg] == effet);
    // Montants à l'effet : la ligne a été revalorisée deux fois depuis.
    const double hausse = ctx.indices->prix(Year{2030}) / ctx.indices->prix(Year{2028});
    const double base = static_cast<double>(r.get<pensions::BaseAmount>()[rg].value()) / hausse;
    const double complement = static_cast<double>(r.get<pensions::MinimumAmount>()[rg].value()) / hausse;
    const double theorique = static_cast<double>(m.majore.value()) / 12.0 * 40.0 / 169.0 - base;
    INFO("base " << base << ", complément " << complement << ", théorique " << theorique);
    CHECK(complement > 100.0);
    CHECK(complement < theorique - 100.0);
    const Cents autres = r.get<pensions::AmountAtStart>()[aa] + publique + rafp;
    CHECK(std::abs(base + complement + static_cast<double>((autres - plafond).value())) < 3.0);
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
