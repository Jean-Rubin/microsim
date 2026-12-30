// Agirc-Arrco : acquisition des points (J3, tâche 5), liquidation et service (tâche 6).
//
// Les cas types sont ceux de legislation/agirc_arrco/tests/ (calculs détaillés à la main
// dans ces fichiers) : on vérifie ici que l'adaptateur donne les mêmes résultats que
// Clerk, avec les barèmes chargés depuis legislation/baremes/. Le backend natif délègue la
// liquidation à Catala, et calcule lui-même les points acquis (J4, tâche 1) et les montants :
// deux tests différentiels sur entrées aléatoires exigent des résultats identiques.

#include "support/engine_support.hpp"
#include "support/population_gen.hpp"
#include "support/temp_dir.hpp"

#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/legislation/agirc_arrco.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/native_backend.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/synthetic.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <omp.h>
#include <rapidcheck.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <tuple>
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

struct Lot {
    std::vector<PersonId> person;
    std::vector<Cents> salaire;
    std::vector<Jours> jours_emploi;
    std::vector<Cents> reference;
    std::vector<Jours> jours_chomage;
    std::vector<CentiPoints> t1;
    std::vector<CentiPoints> t2;

    void add(Cents s, Jours emploi, Cents ref = Cents{0}, Jours chomage = Jours{0}) {
        person.push_back(PersonId{static_cast<std::uint32_t>(person.size() + 100)});
        salaire.push_back(s);
        jours_emploi.push_back(emploi);
        reference.push_back(ref);
        jours_chomage.push_back(chomage);
        t1.emplace_back(-1);
        t2.emplace_back(-1);
    }

    template <class Backend>
    BatchResult run(const Backend& backend, Year annee) {
        return backend.acquisition_agirc_arrco(
            annee, AcquisitionAgircArrcoIn{person, salaire, jours_emploi, reference, jours_chomage},
            AcquisitionAgircArrcoOut{t1, t2});
    }
};

EpisodeColumns columns(const Population& pop) {
    return EpisodeColumns{pop.get<episodes::Start>(), pop.get<episodes::End>(), pop.get<episodes::State>(),
                          pop.get<episodes::Wage>(), pop.get<episodes::Quotite>()};
}

using LignePoints = std::tuple<Year, CentiPoints, CentiPoints>;

std::vector<LignePoints> points_de(const Population& pop, PersonId p) {
    std::vector<LignePoints> out;
    for (const DroitsAgircArrcoId r : pop.table<DroitsAgircArrco>().row_ids()) {
        if (pop.get<droits_agirc_arrco::Person>()[r] == p) {
            out.emplace_back(pop.get<droits_agirc_arrco::Year>()[r], pop.get<droits_agirc_arrco::PointsTranche1>()[r],
                             pop.get<droits_agirc_arrco::PointsTranche2>()[r]);
        }
    }
    return out;
}

}  // namespace

TEMPLATE_TEST_CASE("Agirc-Arrco : cas types de l'acquisition", "[fast][legislation]", CatalaBackend, NativeBackend) {
    const TestType backend{baremes()};
    Lot lot;
    lot.add(Cents{3'000'000}, Jours{365});                                  // 0 : cas 1, sous le plafond
    lot.add(Cents{4'806'000}, Jours{365});                                  // 1 : au plafond
    lot.add(Cents{6'000'000}, Jours{365});                                  // 2 : cas 2, au-dessus
    lot.add(Cents{40'000'000}, Jours{365});                                 // 3 : au-delà de huit plafonds
    lot.add(Cents{2'000'000}, Jours{73});                                   // 4 : cas 3, année incomplète
    lot.add(Cents{600'000}, Jours{73}, Cents{1'200'000}, Jours{146});       // 5 : cas 4, chômage
    lot.add(Cents{2'000'000}, Jours{73}, Cents{4'000'000}, Jours{146});     // 6 : idem, au-dessus du plafond
    lot.add(Cents{0}, Jours{0}, Cents{10'000'000}, Jours{73});              // 7 : référence > 4 plafonds
    lot.add(Cents{0}, Jours{0});                                            // 8 : cas 5, aucun emploi privé
    REQUIRE(lot.run(backend, Year{2026}).has_value());
    CHECK(lot.t1 == std::vector<CentiPoints>{CentiPoints{9'214}, CentiPoints{14'760}, CentiPoints{14'760},
                                             CentiPoints{14'760}, CentiPoints{2'952}, CentiPoints{5'528},
                                             CentiPoints{8'856}, CentiPoints{2'952}, CentiPoints{0}});
    CHECK(lot.t2 == std::vector<CentiPoints>{CentiPoints{0}, CentiPoints{0}, CentiPoints{10'055},
                                             CentiPoints{283'298}, CentiPoints{8'748}, CentiPoints{0},
                                             CentiPoints{26'243}, CentiPoints{24'283}, CentiPoints{0}});
}

TEMPLATE_TEST_CASE("Agirc-Arrco : arrondi des points et échecs", "[fast][legislation]", CatalaBackend,
                   NativeBackend) {
    BaremesRg b = baremes();
    SECTION("millième égal à 5 : centième supérieur (cas 6)") {
        // Valeur d'achat fictive de 40 € : 100 € × 6,20 % / 40 = 0,155 → 0,16 ; 99 € : 0,15345 → 0,15.
        b.agirc_arrco_valeur_achat = {{date(2026, 1, 1), ValeurPoint{400'000}}};
        const TestType backend{b};
        Lot lot;
        lot.add(Cents{10'000}, Jours{365});
        lot.add(Cents{9'900}, Jours{365});
        REQUIRE(lot.run(backend, Year{2026}).has_value());
        CHECK(lot.t1 == std::vector<CentiPoints>{CentiPoints{16}, CentiPoints{15}});
    }
    SECTION("année sans valeur d'achat : MissingBareme pour chaque ligne") {
        const TestType backend{b};
        Lot lot;
        lot.add(Cents{3'000'000}, Jours{365});
        lot.add(Cents{3'000'000}, Jours{365});
        const BatchResult r = lot.run(backend, Year{1950});  // les séries commencent en 1957
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error() == std::vector<LegislationFailure>{{PersonId{100}, LegislationError::MissingBareme},
                                                           {PersonId{101}, LegislationError::MissingBareme}});
    }
    SECTION("plus de jours que l'année : la ligne fautive seule échoue") {
        const TestType backend{b};
        Lot lot;
        lot.add(Cents{3'000'000}, Jours{300}, Cents{500'000}, Jours{66});  // 366 jours en 2026
        lot.add(Cents{3'000'000}, Jours{365});
        const BatchResult r = lot.run(backend, Year{2026});
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error() == std::vector<LegislationFailure>{{PersonId{100}, LegislationError::AssertionFailed}});
        CHECK(lot.t1[1] == CentiPoints{9'214});
        // 2024 est bissextile : 366 jours sont acceptés.
        Lot bissextile;
        bissextile.add(Cents{3'000'000}, Jours{366});
        CHECK(bissextile.run(backend, Year{2024}).has_value());
    }
    SECTION("colonnes de longueurs différentes : SizeMismatch") {
        const TestType backend{b};
        Lot lot;
        lot.add(Cents{3'000'000}, Jours{365});
        lot.jours_chomage.clear();
        const BatchResult r = lot.run(backend, Year{2026});
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error() == std::vector<LegislationFailure>{{PersonId::invalid(), LegislationError::SizeMismatch}});
    }
}

TEST_CASE("Agirc-Arrco : valeur d'achat du point, publiée et projetée", "[fast][legislation]") {
    const auto valeur = [](const BaremesRg& b, int annee) {
        return valeur_point_en_vigueur(b.agirc_arrco_valeur_achat, date(annee, 1, 1));
    };
    SECTION("série publiée") {
        CHECK(valeur(baremes(), 2020) == ValeurPoint{173'982});
        CHECK(valeur(baremes(), 2026) == ValeurPoint{201'877});
        // Avant 2019, l'Arrco et l'Agirc.
        CHECK(valeur(baremes(), 2018) == ValeurPoint{167'226});
        CHECK(valeur_point_en_vigueur(baremes().agirc_valeur_achat, date(2018, 1, 1)) == ValeurPoint{58'166});
        CHECK_FALSE(valeur_point_en_vigueur(baremes().agirc_arrco_valeur_achat, date(1956, 12, 31)).has_value());
    }
    SECTION("ligne invalide : erreur avec son fichier et son numéro") {
        const TempDir dir;
        std::filesystem::copy(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes", dir.path(),
                              std::filesystem::copy_options::recursive);
        std::ofstream{dir.path() / "agirc_arrco_valeur_achat.csv"} << "2020-01-01;173982;s\n2021-01-01;0;s\n";
        const auto r = charger_baremes_rg(dir.path());
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().fichier.filename() == "agirc_arrco_valeur_achat.csv");
        CHECK(r.error().ligne == 2);
    }
    SECTION("projection : salaire moyen de l'année précédente") {
        // I_w(2021) = 1,02 × 1,01 = 1,0302. Euros de 2020 constants jusqu'en 2021, puis
        // 17,3982 × 1,0302 = 17,92362… → 17,9236 €.
        const macro::HypothesesMacro h{Year{2020}, {macro::Palier{Year{2021}, Taux{2'000}, Taux{1'000}}}};
        const macro::IndicesMacro idx{h, Year{2017}, Year{2026}};
        const auto b = baremes_depuis_hypotheses(baremes(), idx, Year{2018}, Year{2024});
        REQUIRE(b.has_value());
        CHECK(valeur(*b, 2018) == ValeurPoint{173'982});
        CHECK(valeur(*b, 2021) == ValeurPoint{173'982});
        CHECK(valeur(*b, 2022) == ValeurPoint{179'236});
    }
    SECTION("convention du COR à partir de 2038 : salaire moyen moins 0,86 point") {
        // Croissance nulle : 17,3982 × 0,9914 = 17,24857… ; × 0,9914² = 17,10023…
        const macro::IndicesMacro idx{macro::croissance_nulle(), Year{2017}, Year{2040}};
        const auto b = baremes_depuis_hypotheses(baremes(), idx, Year{2018}, Year{2040});
        REQUIRE(b.has_value());
        CHECK(valeur(*b, 2037) == ValeurPoint{173'982});
        CHECK(valeur(*b, 2038) == ValeurPoint{172'486});
        CHECK(valeur(*b, 2039) == ValeurPoint{171'002});
    }
    SECTION("série publiée jusqu'en 2026, puis salaire moyen de l'année précédente (COR)") {
        const macro::IndicesMacro idx{cor_hypotheses(), Year{2017}, Year{2030}};
        const auto b = baremes_depuis_hypotheses(baremes(), idx, Year{2018}, Year{2030});
        REQUIRE(b.has_value());
        CHECK(valeur(*b, 2019) == ValeurPoint{170'571});
        CHECK(valeur(*b, 2021) == ValeurPoint{173'982});
        CHECK(valeur(*b, 2026) == ValeurPoint{201'877});
        // 20,1877 × 1,0187 × 0,998 = 20,5241 €.
        CHECK(valeur(*b, 2027) == ValeurPoint{205'241});
        CHECK(valeur(*b, 2018) == ValeurPoint{167'226});
        CHECK(valeur_point_en_vigueur(b->agirc_valeur_achat, date(2018, 1, 1)) == ValeurPoint{58'166});
    }
    SECTION("sans valeur observée, un point Agirc vaut 0,347791548 point Arrco") {
        // 17,3982 × 0,347791548 = 6,05094… → 6,0509 € ; 1,4587 × 0,347791548 = 0,50732… → 0,5073 €.
        const macro::IndicesMacro idx{macro::croissance_nulle(), Year{2017}, Year{2026}};
        const auto b = baremes_depuis_hypotheses(baremes(), idx, Year{2018}, Year{2024});
        REQUIRE(b.has_value());
        CHECK(b->agirc_valeur_achat == std::vector{ValeurPointDatee{date(2018, 1, 1), ValeurPoint{60'509}}});
        CHECK(b->agirc_valeur_service == std::vector{ValeurPointDatee{date(2018, 1, 1), ValeurPoint{5'073}}});
    }
}

TEST_CASE("Agirc-Arrco : projection de la valeur de service et du plafond de la majoration", "[fast][legislation]") {
    const auto valeur = [](const BaremesRg& b, int annee) {
        return valeur_point_en_vigueur(b.agirc_arrco_valeur_service, date(annee, 1, 1));
    };
    const auto plafond = [](const BaremesRg& b, int annee) {
        return montant_en_vigueur(b.agirc_arrco_plafond_majoration, date(annee, 1, 1));
    };
    SECTION("jusqu'en 2026 : prix de l'année précédente") {
        // 1,4587 / 1,02⁶ = 1,295283… en euros de 2020 ; I_p(2025) / I_p(2026) = 1 / 1,02 :
        // 1,430098… Plafond : 2 400,55 / 1,02⁶ = 2 131,6197… €.
        const macro::HypothesesMacro h{Year{2020}, {macro::Palier{Year{2021}, Taux{2'000}, Taux{1'000}}}};
        const macro::IndicesMacro idx{h, Year{2017}, Year{2027}};
        const auto b = baremes_depuis_hypotheses(baremes(), idx, Year{2018}, Year{2027});
        REQUIRE(b.has_value());
        CHECK(valeur(*b, 2018) == ValeurPoint{12'953});
        CHECK(valeur(*b, 2021) == ValeurPoint{12'953});
        CHECK(valeur(*b, 2026) == ValeurPoint{14'301});
        CHECK(valeur(*b, 2027) == ValeurPoint{14'587});  // valeur publiée du 1er novembre 2026
        CHECK(plafond(*b, 2020) == Cents{213'162});
        CHECK(plafond(*b, 2027) == Cents{240'055});
    }
    SECTION("ensuite : salaire moyen moins 1,16 point, 0,86 à partir de 2038") {
        // Croissance nulle : 1,4587 × 0,9884 = 1,441779… ; × 0,9884² = 1,425054… ;
        // × 0,9884¹¹ = 1,282998… au 1er novembre 2037 ; puis × 0,9914 = 1,271964…
        // Plafond : 2 400,55 × 0,9884 = 2 372,7036 €.
        const macro::IndicesMacro idx{macro::croissance_nulle(), Year{2017}, Year{2040}};
        for (const int premiere : {2018, 2032}) {  // la première année ne change rien
            INFO("première année " << premiere);
            const auto b = baremes_depuis_hypotheses(baremes(), idx, Year{premiere}, Year{2040});
            REQUIRE(b.has_value());
            CHECK(valeur(*b, 2038) == ValeurPoint{12'830});
            CHECK(valeur(*b, 2039) == ValeurPoint{12'720});
            if (premiere == 2018) {
                CHECK(valeur(*b, 2027) == ValeurPoint{14'587});
                CHECK(valeur(*b, 2028) == ValeurPoint{14'418});
                CHECK(valeur(*b, 2029) == ValeurPoint{14'251});
                CHECK(plafond(*b, 2028) == Cents{237'270});
            }
        }
    }
    SECTION("indices qui s'arrêtent avant 2026 : erreur, pas d'extrapolation") {
        const macro::IndicesMacro idx{macro::croissance_nulle(), Year{2017}, Year{2025}};
        CHECK_FALSE(baremes_depuis_hypotheses(baremes(), idx, Year{2018}, Year{2025}).has_value());
    }
}

TEST_CASE("Agirc-Arrco : du bilan aux entrées, emploi public écarté", "[fast][legislation]") {
    Population pop{Year{2022}};
    const PersonId p = add_person(pop, add_household(pop), date(1980, 5, 10));
    // 2021 : privé 90 jours, chômage 153 jours, fonction publique 122 jours.
    std::vector<EpisodeId> eps;
    eps.push_back(add_episode(pop, p, date(2020, 6, 1), date(2021, 4, 1), EpisodeState::EmploymentPrivate,
                              Cents{2'400'000}));
    eps.push_back(add_episode(pop, p, date(2021, 4, 1), date(2021, 9, 1), EpisodeState::UnemploymentCompensated,
                              Cents{0}));
    eps.push_back(add_episode(pop, p, date(2021, 9, 1), std::nullopt, EpisodeState::EmploymentFpSedentaire,
                              Cents{3'000'000}));
    const Fenetre f = annee_civile(Year{2021});
    const BilanAnnuel b = bilan(columns(pop), eps, f);
    const ChomageIndemnise c = chomage_apres_emploi(columns(pop), eps, Emploi::Prive, f);
    CHECK(acquiert_agirc_arrco(b, c));
    // Salaire : 24 000 × 90 / 365 = 5 917,81 €. Référence : 24 000 × 153 / 365 = 10 060,27 €.
    CHECK(entree_acquisition_agirc_arrco(b, c, 1.0) ==
          EntreeAcquisitionAgircArrco{Cents{591'781}, Jours{90}, Cents{1'006'027}, Jours{153}});
    // I_w = 1,1 : 6 509,591 → 6 509,59 € ; 11 066,297 → 11 066,30 €.
    CHECK(entree_acquisition_agirc_arrco(b, c, 1.1) ==
          EntreeAcquisitionAgircArrco{Cents{650'959}, Jours{90}, Cents{1'106'630}, Jours{153}});

    // 2022, emploi public seul : aucune ligne.
    const Fenetre g = annee_civile(Year{2022});
    CHECK_FALSE(acquiert_agirc_arrco(bilan(columns(pop), eps, g),
                                     chomage_apres_emploi(columns(pop), eps, Emploi::Prive, g)));
}

TEST_CASE("Agirc-Arrco : rejeu d'une carrière construite à la main", "[fast][legislation]") {
    // Barèmes constants avant 2020 : PASS 41 136 €, valeur d'achat 17,3982 €.
    Population pop{Year{2020}};
    const PersonId p = add_person(pop, add_household(pop), date(1980, 5, 10));
    add_episode(pop, p, date(2010, 1, 1), date(2012, 1, 1), EpisodeState::EmploymentPrivate, Cents{3'000'000});
    add_episode(pop, p, date(2012, 1, 1), date(2013, 1, 1), EpisodeState::UnemploymentCompensated, Cents{0});
    add_episode(pop, p, date(2013, 1, 1), date(2014, 1, 1), EpisodeState::EmploymentFpSedentaire, Cents{4'000'000});
    add_episode(pop, p, date(2014, 1, 1), date(2015, 1, 1), EpisodeState::UnemploymentCompensated, Cents{0});
    add_episode(pop, p, date(2015, 1, 1), std::nullopt, EpisodeState::EmploymentPrivate, Cents{8'000'000});
    // Départ au 1er septembre 2019, à 64 ans.
    const PersonId q = add_person(pop, add_household(pop), date(1955, 3, 1));
    add_episode(pop, q, date(2018, 1, 1), date(2019, 9, 1), EpisodeState::EmploymentPrivate, Cents{3'650'000});
    add_episode(pop, q, date(2019, 9, 1), std::nullopt, EpisodeState::Retirement, Cents{0});

    const ContexteRg& ctx = reference_legislation();
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, ctx, DepartureParams{}, rng::Seed{0},
                            rng::Replication{0});
    REQUIRE(r.has_value());

    // Arrco à 6,45 % : 30 000 × 6,45 % / 17,3982 = 111,218… ; le chômage de 2012 donne autant, sur le salaire
    // perdu. 2013 (public) et 2014 (chômage après le public) : aucune ligne.
    // 80 000 € depuis 2015 : 41 136 × 6,61 % / 17,3982 = 156,285… points Arrco (6,20 % en 2019 : 146,591…), et
    // 38 864 × 16,44 % / 6,0509 = 1 055,915… points Agirc ; en 2019, 38 864 × 17 % / 17,3982 = 379,745…
    const CentiPoints bas{11'122};
    const CentiPoints arrco{15'629};
    const CentiPoints t1{14'659};
    const CentiPoints agirc{105'592};
    const CentiPoints t2{37'975};
    const CentiPoints zero{0};
    CHECK(points_de(*r, p) == std::vector<LignePoints>{{Year{2010}, bas, zero}, {Year{2011}, bas, zero},
                                                       {Year{2012}, bas, zero}, {Year{2015}, arrco, agirc},
                                                       {Year{2016}, arrco, agirc}, {Year{2017}, arrco, agirc},
                                                       {Year{2018}, arrco, agirc}, {Year{2019}, t1, t2}});
    // 2018 : 36 500 × 6,61 % / 17,3982 = 138,672… 2019 : du 1er janvier au 31 août, 243
    // jours, donc 24 300 €, et non les 181 jours du compte du régime général (R. 351-1).
    // Plafond réduit : 41 136 × 243 / 365 = 27 386,43 €. 24 300 × 6,20 % / 17,3982 = 86,595…
    CHECK(points_de(*r, q) == std::vector<LignePoints>{{Year{2018}, CentiPoints{13'867}, zero},
                                                       {Year{2019}, CentiPoints{8'660}, zero}});
    // Pension de q : 138,67 + 86,60 = 225,27 points. À 64 ans et demi, il manque 10
    // trimestres pour 67 ans (sa durée est bien plus courte) : coefficient 0,90. Valeur du
    // point en euros de 2020 : 1,4587 / 1,015⁶ = 1,33404… → 1,3340 €.
    //   225,27 × 0,90 × 1,3340 / 12 = 22,5382… → 22,54 € ; sans minoration, 25,0425… → 25,04 €.
    REQUIRE(r->size<Pensions>() == 2);
    const PensionId rg{0};
    const PensionId aa{1};
    CHECK(r->get<pensions::Regime>()[rg] == Regime::Rg);
    CHECK(r->get<pensions::Points>()[rg] == CentiPoints{0});
    CHECK(r->get<pensions::Regime>()[aa] == Regime::AgircArrco);
    CHECK(r->get<pensions::Person>()[aa] == q);
    CHECK(r->get<pensions::Kind>()[aa] == PensionKind::DroitPropre);
    CHECK(r->get<pensions::Start>()[aa] == date(2019, 9, 1));
    CHECK(r->get<pensions::Points>()[aa] == CentiPoints{22'527});
    CHECK(r->get<pensions::Coefficient>()[aa] == Taux{90'000});
    CHECK(r->get<pensions::PointsMajoration>()[aa] == CentiPoints{0});
    CHECK(r->get<pensions::AmountAtStart>()[aa] == Cents{2'254});
    CHECK(r->get<pensions::MonthlyAmount>()[aa] == Cents{2'254});
    CHECK(r->get<pensions::BaseAmount>()[aa] == Cents{2'254});
    CHECK(r->get<pensions::BaseAmountTauxPlein>()[aa] == Cents{2'504});
    CHECK(validate(*r).empty());
    CHECK(validate_droits(*r).empty());
    CHECK(audit_legislation(*r, ctx).empty());
}

TEMPLATE_TEST_CASE("Agirc-Arrco : cas types de la liquidation et du service", "[fast][legislation]", CatalaBackend,
                   NativeBackend) {
    // Barèmes publiés du 1er novembre 2026 : point à 1,4587 €, plafond de 2 400,55 €.
    const TestType backend{baremes()};
    std::vector<PersonId> person;
    std::vector<Date> naissance;
    std::vector<PointsAcquis> points;
    std::vector<Trimestres> decote;
    std::vector<NombreEnfants> enfants;
    const auto add = [&](std::int64_t p, std::int32_t d, std::int32_t e, Date ne = date(1962, 5, 10)) {
        person.push_back(PersonId{static_cast<std::uint32_t>(person.size() + 100)});
        naissance.push_back(ne);
        points.push_back({.depuis_2019 = CentiPoints{p}});
        decote.emplace_back(d);
        enfants.emplace_back(e);
    };
    add(400'000, 0, 2);                             // 0 : cas 1, taux plein
    add(400'000, 8, 0);                             // 1 : cas 2, décote
    add(400'000, 8, 3);                             // 2 : cas 4, trois enfants et décote
    add(2'000'000, 0, 3);                           // 3 : cas 5, plafond de la majoration
    add(2'000'000, 0, 3, date(1951, 8, 1));         // 4 : né avant le 2 août 1951, sans plafond
    add(100'000, 13, 0);                            // 5 : cas 3, deuxième pente de la table
    add(100'000, 20, 0);                            // 6 : décote maximale
    const std::size_t n = person.size();
    const std::vector<Date> effet(n, date(2026, 12, 1));
    std::vector<CentiPoints> acquis(n);
    std::vector<Taux> coefficient(n);
    std::vector<CentiPoints> majoration(n);
    std::vector<Cents> total(n);
    std::vector<Cents> base(n);
    std::vector<Cents> pleine(n);
    REQUIRE(backend
                .liquidation_agirc_arrco(LiquidationAgircArrcoIn{person, naissance, effet, points, decote, enfants},
                                         LiquidationAgircArrcoOut{acquis, coefficient, majoration, total, base, pleine})
                .has_value());
    CHECK(acquis[0] == CentiPoints{400'000});
    CHECK(total == std::vector<Cents>(n, Cents{0}));  // seules les pensions d'avant 2019 ont ici leurs montants
    CHECK(coefficient == std::vector<Taux>{Taux{100'000}, Taux{92'000}, Taux{92'000}, Taux{100'000}, Taux{100'000},
                                           Taux{86'750}, Taux{78'000}});
    CHECK(majoration == std::vector<CentiPoints>{CentiPoints{0}, CentiPoints{0}, CentiPoints{40'000},
                                                 CentiPoints{164'568}, CentiPoints{200'000}, CentiPoints{0},
                                                 CentiPoints{0}});

    const ServiceAgircArrcoIn in{person, acquis, coefficient, majoration};
    // La valeur du 1er novembre 2026 s'applique au 1er janvier 2027.
    REQUIRE(backend.service_agirc_arrco(Year{2027}, in, ServiceAgircArrcoOut{total, base, pleine}).has_value());
    CHECK(total[0] == Cents{48'623});
    CHECK(total[1] == Cents{44'733});
    CHECK(total[2] == Cents{49'596});
    CHECK(total[3] == Cents{263'121});
    CHECK(base[2] == Cents{44'733});
    CHECK(pleine[2] == Cents{48'623});
    // En 2026, valeur du 1er novembre 2025 : 4 000 × 1,4386 / 12 = 479,533… €.
    REQUIRE(backend.service_agirc_arrco(Year{2026}, in, ServiceAgircArrcoOut{total, base, pleine}).has_value());
    CHECK(total[0] == Cents{47'953});

    // 2018, valeur du point Arrco : 4 000 × 1,2513 / 12 = 417,10 €. Avant 1961, aucune valeur.
    REQUIRE(backend.service_agirc_arrco(Year{2018}, in, ServiceAgircArrcoOut{total, base, pleine}).has_value());
    CHECK(total[0] == Cents{41'710});
    const auto avant = backend.service_agirc_arrco(Year{1960}, in, ServiceAgircArrcoOut{total, base, pleine});
    REQUIRE_FALSE(avant.has_value());
    CHECK(avant.error().size() == n);
    CHECK(avant.error().front() == LegislationFailure{PersonId{100}, LegislationError::MissingBareme});
}

TEMPLATE_TEST_CASE("Arrco et Agirc : points acquis avant 2019", "[fast][legislation]", CatalaBackend, NativeBackend) {
    // Cas 1 à 3 de test_aa_avant_2019.catala_fr.
    const TestType backend{baremes()};
    const auto points = [&](int annee, std::int64_t salaire, std::int32_t emploi = 365, std::int64_t reference = 0,
                            std::int32_t chomage = 0) {
        Lot lot;
        lot.add(Cents{salaire}, Jours{emploi}, Cents{reference}, Jours{chomage});
        REQUIRE(lot.run(backend, Year{annee}).has_value());
        return PointsAgircArrco{lot.t1.front(), lot.t2.front()};
    };
    CHECK(points(1990, 1'500'000) == PointsAgircArrco{CentiPoints{10'767}, CentiPoints{0}});
    CHECK(points(1990, 10'000'000) == PointsAgircArrco{CentiPoints{14'339}, CentiPoints{299'427}});
    CHECK(points(1995, 11'000'000) == PointsAgircArrco{CentiPoints{15'127}, CentiPoints{419'614}});
    CHECK(points(2005, 6'000'000) == PointsAgircArrco{CentiPoints{15'382}, CentiPoints{107'993}});
    CHECK(points(2005, 3'019'200) == PointsAgircArrco{CentiPoints{15'382}, CentiPoints{0}});  // au plafond
    CHECK(points(2018, 2'000'000, 146, 3'000'000, 146) == PointsAgircArrco{CentiPoints{12'564}, CentiPoints{51'481}});
}

TEMPLATE_TEST_CASE("Arrco et Agirc : taux et tranches de chaque année avant 2019", "[fast][legislation]", CatalaBackend,
                   NativeBackend) {
    // Taux moyens du COR (sources-J5.md, § 5), recopiés à part des règles. Avec un salaire de référence de
    // 1 € dans les deux régimes, les points d'un salaire de dix plafonds se lisent : plafond × taux à l'Arrco,
    // trois plafonds (sept depuis 1991) × taux à l'Agirc.
    struct Periode {
        int debut, fin;
        std::int64_t arrco, agirc;  // en cent-millièmes
    };
    constexpr std::array kPeriodes{
        Periode{1957, 1963, 5'416, 13'810}, Periode{1964, 1964, 5'416, 13'730}, Periode{1965, 1965, 5'416, 13'660},
        Periode{1966, 1966, 5'416, 13'530}, Periode{1967, 1967, 5'416, 14'120}, Periode{1968, 1968, 5'416, 14'160},
        Periode{1969, 1969, 5'416, 14'180}, Periode{1970, 1970, 5'416, 14'100}, Periode{1971, 1971, 5'416, 14'070},
        Periode{1972, 1972, 5'416, 13'870}, Periode{1973, 1973, 5'416, 14'330}, Periode{1974, 1974, 5'416, 14'240},
        Periode{1975, 1975, 5'416, 14'030}, Periode{1976, 1976, 5'416, 13'940}, Periode{1977, 1977, 5'416, 13'980},
        Periode{1978, 1978, 5'416, 14'030}, Periode{1979, 1979, 5'416, 13'910}, Periode{1980, 1980, 5'416, 13'940},
        Periode{1981, 1981, 5'416, 13'850}, Periode{1982, 1982, 5'416, 13'810}, Periode{1983, 1983, 5'416, 13'880},
        Periode{1984, 1984, 5'416, 13'840}, Periode{1985, 1985, 5'416, 13'850}, Periode{1986, 1987, 5'416, 13'890},
        Periode{1988, 1989, 5'416, 13'900}, Periode{1990, 1990, 5'416, 13'870}, Periode{1991, 1991, 5'416, 14'150},
        Periode{1992, 1992, 5'416, 14'250}, Periode{1993, 1993, 5'416, 14'400}, Periode{1994, 1994, 5'579, 14'650},
        Periode{1995, 1995, 5'600, 14'860}, Periode{1996, 1996, 5'794, 15'160}, Periode{1997, 1997, 6'029, 15'420},
        Periode{1998, 1998, 6'264, 15'690}, Periode{1999, 1999, 6'477, 16'000}, Periode{2000, 2001, 6'487, 16'000},
        Periode{2002, 2003, 6'469, 16'000}, Periode{2004, 2004, 6'458, 16'000}, Periode{2005, 2005, 6'450, 16'000},
        Periode{2006, 2013, 6'450, 16'240}, Periode{2014, 2014, 6'530, 16'344}, Periode{2015, 2018, 6'610, 16'440}};
    BaremesRg b = baremes();
    b.agirc_arrco_valeur_achat = {ValeurPointDatee{date(1957, 1, 1), ValeurPoint{10'000}}};
    b.agirc_valeur_achat = b.agirc_arrco_valeur_achat;
    const TestType backend{b};
    int annees = 0;
    for (const Periode& p : kPeriodes) {
        for (int annee = p.debut; annee <= p.fin; ++annee, ++annees) {
            INFO("année " << annee);
            const std::int64_t plafond = b.valeurs(Year{annee})->plafond_annuel.value();
            Lot lot;
            lot.add(Cents{10 * plafond}, Jours{Year{annee}.is_leap() ? 366 : 365});
            REQUIRE(lot.run(backend, Year{annee}).has_value());
            const auto attendus = [](std::int64_t assiette, std::int64_t taux) {
                return CentiPoints{(assiette * taux + 50'000) / 100'000};
            };
            CHECK(lot.t1.front() == attendus(plafond, p.arrco));
            CHECK(lot.t2.front() == attendus((annee >= 1991 ? 7 : 3) * plafond, p.agirc));
        }
    }
    CHECK(annees == 62);
}

namespace {

/// Une personne : ses points et sa pension à sa date d'effet.
struct UnePension {
    PensionAgircArrco pension;
    std::optional<MontantsAgircArrco> avant_2019;

    friend bool operator==(const UnePension&, const UnePension&) = default;
};
UnePension liquider_une(const ContexteRg& ctx, Date naissance, Date effet, const PointsAcquis& points, int decote,
                        int enfants, NatureLiquidation nature = NatureLiquidation::Definitive) {
    LotLiquidationAgircArrco lot;
    lot.ajouter(PersonId{3}, naissance, effet, points, Trimestres{decote}, NombreEnfants{enfants}, nature);
    REQUIRE(lot.executer(ctx).has_value());
    return {lot.pension(0), lot.montants_avant_2019(0)};
}

constexpr PointsAcquis kPoints2009{.arrco_avant_1999 = CentiPoints{300'000},
                                   .arrco_1999_2011 = CentiPoints{90'000},
                                   .agirc_avant_2012 = CentiPoints{1'000'000}};
constexpr PointsAcquis kPoints2013{.arrco_avant_1999 = CentiPoints{300'000},
                                   .arrco_1999_2011 = CentiPoints{90'000},
                                   .arrco_2012_2018 = CentiPoints{15'000},
                                   .agirc_avant_2012 = CentiPoints{4'000'000},
                                   .agirc_2012_2018 = CentiPoints{100'000}};
constexpr PointsAcquis kPoints2022{.arrco_avant_1999 = CentiPoints{300'000},
                                   .arrco_1999_2011 = CentiPoints{90'000},
                                   .arrco_2012_2018 = CentiPoints{15'000},
                                   .agirc_avant_2012 = CentiPoints{1'000'000},
                                   .agirc_2012_2018 = CentiPoints{100'000},
                                   .depuis_2019 = CentiPoints{50'000}};

}  // namespace

TEMPLATE_TEST_CASE("Arrco et Agirc : pensions prises avant 2019, carrières à cheval", "[fast][legislation]",
                   CatalaBackend, NativeBackend) {
    const TestType backend{baremes()};
    const ContexteRg ctx{LegislationBackendRef{backend}, reference_legislation().indices, test_parts_fp()};
    // Cas 4 : effet en août 2009, au taux plein.
    CHECK(liquider_une(ctx, date(1949, 7, 10), date(2009, 8, 1), kPoints2009, 0, 2) ==
          UnePension{{CentiPoints{737'792}, Taux{100'000}, CentiPoints{0}},
                     MontantsAgircArrco{Cents{72'289}, Cents{72'289}, Cents{72'289}}});
    // Cas 5 : effet en juillet 2013, décote de 8 trimestres.
    CHECK(liquider_une(ctx, date(1952, 3, 15), date(2013, 7, 1), kPoints2013, 8, 0) ==
          UnePension{{CentiPoints{1'830'945}, Taux{92'000}, CentiPoints{0}},
                     MontantsAgircArrco{Cents{174'652}, Cents{174'652}, Cents{189'839}}});
    // Cas 7 de test_aa_liquidation.catala_fr : effet en juillet 2022, points convertis.
    CHECK(liquider_une(ctx, date(1959, 6, 20), date(2022, 7, 1), kPoints2022, 0, 1) ==
          UnePension{{CentiPoints{837'571}, Taux{100'000}, CentiPoints{0}}, std::nullopt});
    // Majorations pour enfants : cas 6 de test_aa_avant_2019, cas 8 de test_aa_liquidation.
    CHECK(liquider_une(ctx, date(1949, 7, 10), date(2009, 8, 1), kPoints2009, 0, 4) ==
          UnePension{{CentiPoints{737'792}, Taux{100'000}, CentiPoints{76'235}},
                     MontantsAgircArrco{Cents{79'770}, Cents{72'289}, Cents{72'289}}});
    CHECK(liquider_une(ctx, date(1952, 3, 15), date(2013, 7, 1), kPoints2013, 8, 3) ==
          UnePension{{CentiPoints{1'830'945}, Taux{92'000}, CentiPoints{118'162}},
                     MontantsAgircArrco{Cents{186'900}, Cents{174'652}, Cents{189'839}}});
    CHECK(liquider_une(ctx, date(1951, 8, 1), date(2013, 7, 1), kPoints2013, 8, 3) ==
          UnePension{{CentiPoints{1'830'945}, Taux{92'000}, CentiPoints{141'590}},
                     MontantsAgircArrco{Cents{189'331}, Cents{174'652}, Cents{189'839}}});
    // Le plafond vaut pour les nés depuis le 2 août 1951 et les effets depuis le 1er janvier 2012.
    const auto majoration_de = [&](Date naissance, Date effet) {
        return liquider_une(ctx, naissance, effet, kPoints2013, 8, 3).pension.majoration;
    };
    CHECK(majoration_de(date(1951, 8, 2), date(2013, 7, 1)) == CentiPoints{118'162});
    CHECK(majoration_de(date(1952, 3, 15), date(2012, 1, 1)) == CentiPoints{118'162});
    CHECK(majoration_de(date(1952, 3, 15), date(2011, 12, 1)) == CentiPoints{141'590});
    for (const auto& [enfants, majoration] : {std::pair{3, 72'301}, std::pair{5, 100'125}, std::pair{8, 127'948}}) {
        CHECK(liquider_une(ctx, date(1959, 6, 20), date(2022, 7, 1), kPoints2022, 0, enfants).pension.majoration ==
              CentiPoints{majoration});
    }
    // Retraite progressive : même plancher de 0,78 avant et après 2019.
    for (const Date effet : {date(2013, 7, 1), date(2022, 7, 1)}) {
        CHECK(liquider_une(ctx, date(1955, 3, 15), effet, kPoints2009, 30, 0, NatureLiquidation::Provisoire)
                  .pension.coefficient == Taux{78'000});
    }
    // Des points de 2019 ou après, dans une pension prise avant : l'assertion de Catala.
    LotLiquidationAgircArrco lot;
    lot.ajouter(PersonId{3}, date(1949, 7, 10), date(2018, 12, 1), kPoints2022, Trimestres{0}, NombreEnfants{0});
    const BatchResult r = lot.executer(ctx);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error() == std::vector<LegislationFailure>{{PersonId{3}, LegislationError::AssertionFailed}});
}

namespace {

/// Points d'une seule année : 100 en première tranche, 7 en seconde.
constexpr PointsAcquis acquis_en(int annee) {
    PointsAcquis p;
    p.ajouter(Year{annee}, CentiPoints{100}, CentiPoints{7});
    return p;
}

// Frontières des périodes : dernière année de l'une, première de la suivante.
static_assert(acquis_en(1998) ==
              PointsAcquis{.arrco_avant_1999 = CentiPoints{100}, .agirc_avant_2012 = CentiPoints{7}});
static_assert(acquis_en(1999) ==
              PointsAcquis{.arrco_1999_2011 = CentiPoints{100}, .agirc_avant_2012 = CentiPoints{7}});
static_assert(acquis_en(2011) == acquis_en(1999));
static_assert(acquis_en(2012) ==
              PointsAcquis{.arrco_2012_2018 = CentiPoints{100}, .agirc_2012_2018 = CentiPoints{7}});
static_assert(acquis_en(2018) == acquis_en(2012));
static_assert(acquis_en(2019) == PointsAcquis{.depuis_2019 = CentiPoints{107}});

}  // namespace

TEST_CASE("Arrco et Agirc : conversion des points, double natif = Catala", "[fast][legislation][omp]") {
    CHECK(points_agirc_convertis(CentiPoints{300'000}) == CentiPoints{104'337});  // circulaire 2020-02-DRJ
    std::uint64_t etat = 1'947;
    const auto tirage = [&etat](std::int64_t borne) {
        etat = etat * 6'364'136'223'846'793'005ULL + 1'442'695'040'888'963'407ULL;
        return static_cast<std::int64_t>((etat >> 33U) % static_cast<std::uint64_t>(borne));
    };
    constexpr std::size_t n = 20'000;
    const CatalaBackend catala{baremes()};
    const ContexteRg ctx{LegislationBackendRef{catala}, reference_legislation().indices, test_parts_fp()};
    LotLiquidationAgircArrco lot;
    std::vector<CentiPoints> attendu;
    std::size_t avant = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const Date effet = date(1985 + static_cast<int>(tirage(45)), 1, 1);
        PointsAcquis p;
        const auto lignes = tirage(6);
        for (std::int64_t k = 0; k < lignes; ++k) {
            const auto recul = static_cast<int>(tirage(40));
            const Year annee = std::max(Year{1957}, year_of(effet) - std::chrono::years{recul});
            const CentiPoints t1{tirage(40'000)};
            const CentiPoints t2{tirage(3) == 0 ? tirage(700'000) : 0};
            p.ajouter(annee, t1, t2);
        }
        avant += year_of(effet) < kPremiereAnneeUnifiee ? 1U : 0U;
        lot.ajouter(PersonId{static_cast<std::uint32_t>(i)}, date(1950, 1, 1), effet, p, Trimestres{0}, NombreEnfants{0});
        attendu.push_back(p.total());
    }
    REQUIRE(lot.executer(ctx).has_value());
    std::size_t ecarts = 0;
    for (std::size_t i = 0; i < n; ++i) {
        ecarts += lot.pension(i).points != attendu[i] ? 1U : 0U;
    }
    CHECK(ecarts == 0);
    CHECK(avant > n / 2);
    CHECK(avant < 9 * n / 10);
}

TEMPLATE_TEST_CASE("Agirc-Arrco : leviers de réforme", "[fast][legislation]", CatalaBackend, NativeBackend) {
    // 1 200 points au taux plein : la pension mensuelle vaut cent fois la valeur du point.
    const auto mensuelle = [](const TestType& backend, int annee) {
        const std::vector<PersonId> person{PersonId{1}};
        const std::vector<CentiPoints> points{CentiPoints{120'000}};
        const std::vector<Taux> coefficient{Taux{100'000}};
        const std::vector<CentiPoints> majoration{CentiPoints{0}};
        std::vector<Cents> total(1);
        std::vector<Cents> base(1);
        std::vector<Cents> pleine(1);
        REQUIRE(backend
                    .service_agirc_arrco(Year{annee}, ServiceAgircArrcoIn{person, points, coefficient, majoration},
                                         ServiceAgircArrcoOut{total, base, pleine})
                    .has_value());
        return total[0];
    };
    ReformeAgircArrco r;
    r.effet_a_partir_du = date(2027, 1, 1);
    SECTION("coefficient de 0,95 sur la valeur de service, à partir de sa date d'effet") {
        // 1,4587 × 0,95 = 1,385765 → 1,3858 €.
        r.coefficient_valeur_service = Taux{95'000};
        const TestType backend{baremes(), {}, r};
        CHECK(mensuelle(backend, 2026) == Cents{14'386});
        CHECK(mensuelle(backend, 2027) == Cents{13'858});
        CHECK(mensuelle(backend, 2028) == Cents{13'858});
    }
    SECTION("sous-indexation d'un point par an, cumulée") {
        // 2027 : 1,4386 × (1,4587 / 1,4386 − 0,01) = 1,4587 − 0,014386 = 1,444314 → 1,4443 €.
        // 2028, valeur publiée inchangée : 1,444314 × 0,99 = 1,42987… → 1,4299 €.
        r.sous_indexation = Taux{1'000};
        const TestType backend{baremes(), {}, r};
        CHECK(mensuelle(backend, 2026) == Cents{14'386});
        CHECK(mensuelle(backend, 2027) == Cents{14'443});
        CHECK(mensuelle(backend, 2028) == Cents{14'299});
    }
    SECTION("taux et valeur d'achat (cas 7 de l'acquisition)") {
        r.effet_a_partir_du = date(2026, 1, 1);
        r.taux_tranche_1 = Taux{7'000};
        r.coefficient_valeur_achat = Taux{110'000};
        const TestType backend{baremes(), {}, r};
        Lot reforme;
        reforme.add(Cents{3'000'000}, Jours{365});
        REQUIRE(reforme.run(backend, Year{2026}).has_value());
        CHECK(reforme.t1.front() == CentiPoints{9'457});
        // Année précédente : comme sans réforme.
        Lot avant;
        avant.add(Cents{3'000'000}, Jours{365});
        REQUIRE(avant.run(backend, Year{2025}).has_value());
        Lot droit;
        droit.add(Cents{3'000'000}, Jours{365});
        REQUIRE(droit.run(TestType{baremes()}, Year{2025}).has_value());
        CHECK(avant.t1 == droit.t1);
    }
    SECTION("sans date d'effet, aucun levier n'agit") {
        r.effet_a_partir_du.reset();
        r.coefficient_valeur_service = Taux{95'000};
        CHECK(mensuelle(TestType{baremes(), {}, r}, 2027) == Cents{14'587});
    }
}

namespace {

/// Barèmes de 1960 à 2050, sauf les plafonds de 1975 et 2021, et les salaires de référence de l'Arrco
/// avant 1962 et de l'Agirc avant 1964 (MissingBareme) : plafonds de 5 000 à 95 000 €, mais nul en 2030
/// (assertion) et de 10 milliards d'euros en 2031 (hors du domaine natif). Valeurs d'achat de 5 à 40 €,
/// une année sur trois multiple de 5 € (salaire_a_mi_chemin) ; de 1 à 9 € pour l'Agirc.
const BaremesRg& baremes_acquisition_varies() {
    static const BaremesRg b = [] {
        BaremesRg r;
        for (int y = 1960; y <= 2050; ++y) {
            const std::int64_t plafond = y == 2030   ? 0
                                         : y == 2031 ? 1'000'000'000'000
                                                     : 500'000 + (std::int64_t{y} * 7'919'333) % 9'000'000;
            if (y != 2021 && y != 1975) {
                r.annuel.push_back(ValeursAnnuellesRg{Year{y}, Cents{plafond}, Cents{1'000}});
            }
            if (y >= 1964 && y < 2019) {
                r.agirc_valeur_achat.push_back({date(y, 1, 1), ValeurPoint{10'000 + (y * 104'729) % 80'000}});
            }
            if (y >= 1962) {
                const std::int32_t v = y % 3 == 0 ? 50'000 * (1 + y % 8) : 50'000 + (y * 104'729) % 350'000;
                r.agirc_arrco_valeur_achat.push_back({date(y, 1, 1), ValeurPoint{v}});
            }
        }
        return r;
    }();
    return b;
}

/// Leviers absents une fois sur deux ; valeurs extrêmes rares : valeur d'achat réduite à
/// zéro (assertion), taux négatif ou supérieur à 1 000 % (hors du domaine natif).
ReformeAgircArrco leviers_acquisition() {
    const auto parfois = [](const rc::Gen<std::int32_t>& g) {
        return *rc::gen::inRange(0, 2) == 0 ? std::optional<Taux>{Taux{*g}} : std::nullopt;
    };
    const auto taux = rc::gen::weightedOneOf<std::int32_t>(
        {{18, rc::gen::inRange<std::int32_t>(0, 40'001)}, {1, rc::gen::inRange<std::int32_t>(-5'000, 0)},
         {1, rc::gen::inRange<std::int32_t>(1'000'000, 5'000'000)}});
    ReformeAgircArrco r;
    if (*rc::gen::inRange(0, 4) != 0) {
        r.effet_a_partir_du = date(*rc::gen::inRange(2018, 2051), 1, 1);
    }
    r.taux_tranche_1 = parfois(taux);
    r.taux_tranche_2 = parfois(taux);
    r.coefficient_valeur_achat = parfois(rc::gen::weightedOneOf<std::int32_t>(
        {{18, rc::gen::inRange<std::int32_t>(50'000, 200'001)}, {1, rc::gen::inRange<std::int32_t>(0, 2)}}));
    return r;
}

/// Salaires autour des seuils de la règle (plafond réduit aux jours, 4 et 8 plafonds, à
/// un centime près) ou quelconques.
Cents salaire_quelconque(std::int64_t plafond, std::int64_t jours, std::int64_t jours_annee) {
    if (*rc::gen::inRange(0, 3) == 0) {
        const std::int64_t k = *rc::gen::element<std::int64_t>(1, 4, 8);
        const std::int64_t seuil = k * ((2 * plafond * jours + jours_annee) / (2 * jours_annee));
        return Cents{std::max<std::int64_t>(0, seuil + *rc::gen::inRange<std::int64_t>(-1, 2))};
    }
    return Cents{*rc::gen::inRange<std::int64_t>(0, 80'000'000)};
}

/// Salaire sous le plafond dont les points de tranche 1 tombent juste entre deux centièmes,
/// au taux de 6,20 % et pour une valeur d'achat de 5 m € : points en centièmes =
/// centimes × 6 200 / (500 000 m), un demi-entier pour 1 250 m × un nombre impair.
Cents salaire_a_mi_chemin(std::int64_t m) { return Cents{1'250 * m * (2 * *rc::gen::inRange<std::int64_t>(0, 20) + 1)}; }

/// Vide si les deux backends donnent les mêmes échecs et les mêmes points.
std::string compare_points(Lot lot, const CatalaBackend& catala, const NativeBackend& natif, Year annee) {
    Lot autre = lot;
    const BatchResult c = lot.run(catala, annee);
    const BatchResult n = autre.run(natif, annee);
    std::ostringstream os;
    if (c != n) {
        os << "échecs différents : Catala " << (c ? 0 : c.error().size()) << ", natif "
           << (n ? 0 : n.error().size()) << '\n';
    }
    // Une ligne en échec garde sa valeur initiale (−1) dans les deux backends.
    for (std::size_t i = 0; i < lot.person.size(); ++i) {
        if (lot.t1[i] != autre.t1[i] || lot.t2[i] != autre.t2[i]) {
            os << "année " << static_cast<int>(annee) << ", ligne " << i << " (" << lot.salaire[i].value() << ", "
               << lot.jours_emploi[i].value() << " j ; " << lot.reference[i].value() << ", "
               << lot.jours_chomage[i].value() << " j) : Catala " << lot.t1[i].value() << " + " << lot.t2[i].value()
               << " ; natif " << autre.t1[i].value() << " + " << autre.t2[i].value() << '\n';
        }
    }
    return os.str();
}

}  // namespace

TEST_CASE("Agirc-Arrco : points natifs = Catala, entrées et leviers aléatoires", "[fast][legislation]") {
    const BaremesRg& b = baremes_acquisition_varies();
    const bool ok = rc::check("NativeBackend::acquisition_agirc_arrco = CatalaBackend", [&b] {
        const ReformeAgircArrco reforme = leviers_acquisition();
        const Year annee{*rc::gen::inRange(1960, 2051)};
        const std::int64_t jours_annee = annee.is_leap() ? 366 : 365;
        const ValeursAnnuellesRg* v = b.valeurs(annee);
        const std::int64_t plafond = v != nullptr ? v->plafond_annuel.value() : 4'000'000;
        Lot lot;
        const auto n = *rc::gen::inRange<std::size_t>(0, 13);
        const std::int64_t achat =
            valeur_point_en_vigueur(b.agirc_arrco_valeur_achat, date(static_cast<int>(annee), 1, 1))
                .value_or(ValeurPoint{0})
                .value();
        for (std::size_t i = 0; i < n; ++i) {
            if (achat > 0 && achat % 50'000 == 0 && *rc::gen::inRange(0, 3) == 0) {
                lot.add(salaire_a_mi_chemin(achat / 50'000), Jours{static_cast<std::int32_t>(jours_annee)});
                continue;
            }
            // Année pleine une fois sur trois ; le chômage prend une part du reste.
            const auto emploi = *rc::gen::inRange(0, 3) == 0 ? jours_annee
                                                             : *rc::gen::inRange<std::int64_t>(0, jours_annee + 1);
            const auto chomage = *rc::gen::inRange<std::int64_t>(0, jours_annee - emploi + 1);
            lot.add(salaire_quelconque(plafond, emploi, jours_annee), Jours{static_cast<std::int32_t>(emploi)},
                    salaire_quelconque(plafond, chomage, jours_annee), Jours{static_cast<std::int32_t>(chomage)});
        }
        // Un lot sur trois a une ligne hors du domaine : montant ou jours négatifs, et le plus
        // souvent un jour de trop.
        if (n > 0 && *rc::gen::inRange(0, 3) == 0) {
            const auto i = *rc::gen::inRange<std::size_t>(0, n);
            switch (*rc::gen::inRange(0, 8)) {
                case 0: lot.salaire[i] = Cents{-1}; break;
                case 1: lot.reference[i] = Cents{-1}; break;
                case 2: lot.jours_emploi[i] = Jours{-1}; break;
                case 3: lot.jours_chomage[i] = Jours{-1}; break;
                default:
                    lot.jours_chomage[i] = Jours{static_cast<std::int32_t>(jours_annee) + 1 - lot.jours_emploi[i].value()};
            }
        }
        const std::string diff =
            compare_points(lot, CatalaBackend{b, {}, reforme}, NativeBackend{b, {}, reforme}, annee);
        if (!diff.empty()) {
            RC_FAIL(diff);
        }
    });
    CHECK(ok);
}

TEST_CASE("Agirc-Arrco : montants natifs = Catala, entrées aléatoires", "[fast][legislation]") {
    // Générateur congruentiel : seules des entrées variées et reproductibles comptent ici.
    std::uint64_t etat = 20'201;
    const auto tirage = [&etat](std::int64_t borne) {
        etat = etat * 6'364'136'223'846'793'005ULL + 1'442'695'040'888'963'407ULL;
        return static_cast<std::int64_t>((etat >> 33U) % static_cast<std::uint64_t>(borne));
    };
    constexpr std::size_t n = 5'000;
    std::vector<PersonId> person;
    std::vector<CentiPoints> points;
    std::vector<Taux> coefficient;
    std::vector<CentiPoints> majoration;
    for (std::size_t i = 0; i < n; ++i) {
        person.push_back(PersonId{static_cast<std::uint32_t>(i)});
        points.emplace_back(tirage(5'000'000));
        coefficient.emplace_back(static_cast<std::int32_t>(100'000 - 250 * tirage(89)));
        majoration.emplace_back(tirage(4) == 0 ? tirage(200'000) : 0);
    }
    ReformeAgircArrco r;
    r.effet_a_partir_du = date(2025, 1, 1);
    r.coefficient_valeur_service = Taux{98'765};
    r.sous_indexation = Taux{430};
    BaremesRg b = baremes();
    // Point à 1,20 € en 2030 : 0,05 point donne un demi-centime exact par mois (→ 1 centime).
    b.agirc_arrco_valeur_service.push_back({date(2030, 1, 1), ValeurPoint{12'000}});
    points[0] = CentiPoints{5};
    coefficient[0] = Taux{100'000};
    majoration[0] = CentiPoints{0};
    const auto executer = [&](const auto& backend, Year annee) {
        std::vector<Cents> total(n);
        std::vector<Cents> base(n);
        std::vector<Cents> pleine(n);
        const BatchResult res =
            backend.service_agirc_arrco(annee, ServiceAgircArrcoIn{person, points, coefficient, majoration},
                                        ServiceAgircArrcoOut{total, base, pleine});
        return std::tuple{res, total, base, pleine};
    };
    for (const ReformeAgircArrco& reforme : {ReformeAgircArrco{}, r}) {
        const CatalaBackend catala{b, {}, reforme};
        const NativeBackend natif{b, {}, reforme};
        for (const int annee : {2019, 2024, 2026, 2027, 2030}) {
            INFO("année " << annee);
            // Double parenthèse : clang 19 refuse un std::tuple comme opérande de Catch2.
            CHECK((executer(natif, Year{annee}) == executer(catala, Year{annee})));
        }
    }
    CHECK(std::get<1>(executer(NativeBackend{b}, Year{2030}))[0] == Cents{1});

    // Une ligne hors du domaine : mêmes échecs, et les autres lignes calculées.
    coefficient[17] = Taux{0};
    majoration[42] = CentiPoints{-1};
    const CatalaBackend catala{b};
    const NativeBackend natif{b};
    const auto x = executer(natif, Year{2026});
    const auto y = executer(catala, Year{2026});
    REQUIRE_FALSE(std::get<0>(x).has_value());
    CHECK(std::get<0>(x).error() ==
          std::vector<LegislationFailure>{{PersonId{17}, LegislationError::AssertionFailed},
                                          {PersonId{42}, LegislationError::AssertionFailed}});
    CHECK(std::get<0>(x) == std::get<0>(y));
    CHECK(std::get<1>(x)[43] == std::get<1>(y)[43]);
}

TEST_CASE("Agirc-Arrco : lot par tranches, identique avec 1 et 4 threads", "[fast][legislation][omp]") {
    const ContexteRg& ctx = reference_legislation();
    constexpr std::size_t n = 20'000;  // 2 tranches de 16 384 lignes au plus
    const auto acquerir = [&](int threads, std::size_t par_lot) {
        const int saved = omp_get_max_threads();
        omp_set_num_threads(threads);
        std::vector<PointsAgircArrco> out;
        LotAcquisitionAgircArrco lot;
        for (std::size_t debut = 0; debut < n; debut += par_lot) {
            lot.commencer(ctx, Year{2026});
            for (std::size_t i = debut; i < std::min(n, debut + par_lot); ++i) {
                const auto k = static_cast<std::int32_t>(i);
                BilanAnnuel b;
                b.salaire[static_cast<std::size_t>(Emploi::Prive)] = Cents{(std::int64_t{k} * 7'919) % 9'000'000};
                b.jours[state_index(EpisodeState::EmploymentPrivate)] = Jours{365 - k % 200};
                lot.ajouter(PersonId{static_cast<std::uint32_t>(i)}, b,
                            ChomageIndemnise{Jours{k % 200}, Cents{10'000 * (k % 200)}});
            }
            REQUIRE(lot.executer(ctx).has_value());
            for (std::size_t i = 0; i < lot.size(); ++i) {
                out.push_back(lot.points(i));
            }
        }
        omp_set_num_threads(saved);
        return out;
    };
    const auto reference = acquerir(1, 5'000);
    REQUIRE(reference.size() == n);
    CHECK(acquerir(1, n) == reference);
    CHECK(acquerir(4, n) == reference);
    // Une année hors des indices fait échouer tout le lot, sans extrapolation.
    LotAcquisitionAgircArrco lot;
    lot.commencer(ctx, Year{2200});
    lot.ajouter(PersonId{7}, BilanAnnuel{}, ChomageIndemnise{});
    const BatchResult r = lot.executer(ctx);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error() == std::vector<LegislationFailure>{{PersonId{7}, LegislationError::MissingBareme}});
}

TEST_CASE("Agirc-Arrco : valeur du point réformée dans la simulation, effets sur le régime général",
          "[fast][long][legislation][omp]") {
    // Coefficient de 0,90 au 1er janvier 2023. Les pensions en cours changent toutes à cette
    // date, et l'audit recalcule les mêmes montants. Au régime général, une complémentaire
    // plus basse ne peut qu'augmenter le minimum contributif des départs suivants (plafond
    // des pensions personnelles) et les réversions (ressources), dont certaines ne s'ouvrent qu'alors.
    ReformeAgircArrco reforme;
    reforme.effet_a_partir_du = date(2023, 1, 1);
    reforme.coefficient_valeur_service = Taux{90'000};
    const TestLegislation droit;
    const TestLegislation reformee{{}, test_hypotheses(), reforme};
    const rng::Seed graine{20201};
    SyntheticParams sp;
    sp.households = 60;
    auto generee = generate_synthetic_population(graine, sp);
    REQUIRE(generee.has_value());
    auto initiale =
        rejouer_droits(std::move(*generee), droit.context(), DepartureParams{}, graine, rng::Replication{0});
    REQUIRE(initiale.has_value());
    const auto simuler = [&](const ContexteRg& ctx, Year derniere) {
        Population pop = *initiale;
        const EngineParams params;
        REQUIRE(simulate(pop, make_annual_scheduler(params, ctx),
                         SimulationOptions{.seed = graine, .last_year = derniere, .validate = ValidateEachYear::No})
                    .has_value());
        CHECK(audit_legislation(pop, ctx).empty());
        CHECK(validate_droits(pop).empty());
        return pop;
    };
    // Fin 2021 : montants du 1er janvier 2022, avant la réforme.
    const Population avant_d = simuler(droit.context(), Year{2021});
    const Population avant_r = simuler(reformee.context(), Year{2021});
    CHECK(std::ranges::equal(avant_d.get<pensions::MonthlyAmount>(), avant_r.get<pensions::MonthlyAmount>()));

    const Population d = simuler(droit.context(), Year{2024});
    const Population r = simuler(reformee.context(), Year{2024});
    // Mêmes pensions, dans le même ordre ; en plus, sous réforme, des réversions du régime général que les
    // ressources écartaient sans elle.
    const auto cle = [](const Population& pop, PensionId id) {
        return std::tuple{pop.get<pensions::Person>()[id], pop.get<pensions::Regime>()[id],
                          pop.get<pensions::Kind>()[id], pop.get<pensions::Start>()[id]};
    };
    std::vector<PensionId> reformee_de;
    for (const PensionId id : r.table<Pensions>().row_ids()) {
        const std::size_t k = reformee_de.size();
        if (k < d.size<Pensions>() && cle(d, PensionId{static_cast<PensionId::rep>(k)}) == cle(r, id)) {
            reformee_de.push_back(id);
            continue;
        }
        CHECK(r.get<pensions::Regime>()[id] == Regime::Rg);
        CHECK(r.get<pensions::Kind>()[id] == PensionKind::Reversion);
        CHECK(r.get<pensions::Start>()[id] >= date(2023, 1, 1));
    }
    REQUIRE(reformee_de.size() == d.size<Pensions>());
    std::size_t complementaires = 0;
    for (const PensionId id : d.table<Pensions>().row_ids()) {
        const PensionId id_r = reformee_de[id.value()];
        const std::int64_t x = d.get<pensions::MonthlyAmount>()[id].value();
        const std::int64_t y = r.get<pensions::MonthlyAmount>()[id_r].value();
        const auto deces = d.get<persons::DeathDate>()[d.get<pensions::Person>()[id]];
        const bool servie = !deces || *deces >= date(2025, 1, 1);
        if (deces && *deces < date(2023, 1, 1)) {
            CHECK(x == y);
        } else if (d.get<pensions::Regime>()[id] == Regime::Rg) {
            const Cents dx = d.get<pensions::MinimumAmount>()[id];
            const Cents dy = r.get<pensions::MinimumAmount>()[id_r];
            if (d.get<pensions::Kind>()[id] == PensionKind::Reversion) {
                CHECK(y >= x);
            } else if (d.get<pensions::Start>()[id] < date(2023, 1, 1) || dx == dy) {
                CHECK(x == y);
            } else {
                CHECK(dy > dx);
                CHECK(y > x);
            }
        } else if (servie && d.get<pensions::Regime>()[id] == Regime::AgircArrco) {
            ++complementaires;
            // Valeur du point arrondie au dix-millième, montant au centime.
            CHECK(std::abs(10 * y - 9 * x) <= 10 + x / 1'000);
        }
    }
    CHECK(complementaires > 5);
}
