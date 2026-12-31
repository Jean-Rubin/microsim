// Ressources de la réversion du régime général et de l'ASPA d'une personne liée à la fonction
// publique (J4, tâche 10) : cas P10 de docs/sources-J4.md, § 9. Puis celles d'un retraité qui
// travaille, a une seconde pension ou une retraite progressive (J4 bis, tâche 10) : cas D1 de
// docs/sources-J4bis.md, § 9.
//
// Premier groupe : avancer_dossiers sur des pensions données au centime, en 2026, barèmes publiés
// (ceux de 2026 repris en 2027). Clerk vérifie la même règle sur les totaux
// (test_rg_reversion.catala_fr, cas 15). Second groupe : familles rejouées de 2014 à 2019, puis
// simulées ; rejouer() y fait aussi passer l'audit, qui recalcule ces ressources de son côté.

#include "support/engine_support.hpp"
#include "support/person_trajectory.hpp"
#include "support/population_gen.hpp"

#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/module_aspa.hpp"
#include "microsim/legislation/native_backend.hpp"
#include "microsim/legislation/reversion_rg.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace microsim::legislation;
using namespace std::chrono;

constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

/// Barèmes publiés ; ceux de 2026 valent aussi en 2027, sans revalorisation.
const BaremesRg& publies() {
    static const BaremesRg b = [] {
        auto r = charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
        REQUIRE(r.has_value());
        ValeursAnnuellesRg v = r->annuel.back();
        REQUIRE(v.annee == 2026y);
        v.annee = 2027y;
        r->annuel.push_back(v);
        r->revalorisation_pensions.push_back({ymd(2027, 1, 1), Taux{100'000}});
        r->revalorisation_pensions_publiques.push_back({ymd(2027, 1, 1), Taux{100'000}});
        return *std::move(r);
    }();
    return b;
}

const macro::IndicesMacro& indices() {
    static const macro::IndicesMacro i{cor_hypotheses(), Year{1950}, Year{2040}};
    return i;
}

// --- Réversion du régime général : pensions données ---------------------------------------

constexpr Date kDeces = ymd(2026, 5, 20);
constexpr Date kEffet = ymd(2026, 6, 1);
constexpr Date kAncien = ymd(2022, 9, 1);

/// Montants mensuels d'une pension de base : `majoration` pour enfants en plus du reste.
MontantsPensionRg montants(std::int64_t base, std::int64_t majoration = 0, std::int64_t minimum = 0) {
    return {.total = Cents{base + minimum + majoration},
            .base = Cents{base},
            .surcote = Cents{0},
            .base_taux_plein = Cents{base},
            .minimum = Cents{minimum}};
}

struct Propre {
    std::int64_t montant;
    std::int64_t majoration = 0;
    std::int64_t minimum = 0;
    Date effet = kAncien;
    MoisCivils suspendue{};  ///< mois de 2026
    bool suspendue_en_decembre = false;  ///< de 2025
};

struct Fraction {
    std::int64_t montant;
    Date effet;
    std::optional<Date> fin = std::nullopt;
};

/// Veuve de 66 ans, seule, d'un assuré à 800 € par mois pour 160 trimestres : le cas P10. Des
/// pensions propres de 700, 600 + 60 et 40 € ; des réversions publique de 500 € et RAFP de 30 €,
/// ouvertes le même jour que celle du régime général ; celle de l'Agirc-Arrco est ancienne.
struct Veuve {
    Date deces = kDeces;
    std::int64_t base_du_defunt = 80'000;
    Date naissance = ymd(1960, 3, 10);
    std::optional<Date> mort = std::nullopt;
    std::optional<Propre> rg = Propre{.montant = 70'000};
    MontantsAgircArrco agirc_arrco{};  ///< avec la pension du régime général
    std::optional<Propre> publique = Propre{.montant = 60'000, .majoration = 6'000};
    std::optional<Propre> rafp = Propre{.montant = 4'000};  ///< capital si le montant est nul
    std::int64_t reversion_publique = 50'000;
    std::int64_t reversion_rafp = 3'000;
    std::int64_t reversion_agirc_arrco = 0;
    Date effet_agirc_arrco = kAncien;  ///< de sa réversion
    Date effet_publiques = kEffet;
    bool suspendues = false;
    int annees_de_services = 0;  ///< depuis le 1er janvier 2000
    CentiPoints points_rafp{0};
    std::optional<Propre> nouvelle_rg = std::nullopt;
    std::optional<Propre> nouvelle_agirc_arrco = std::nullopt;
    std::optional<Fraction> fraction = std::nullopt;
    Cents salaire{0};  ///< annuel, en euros de 2026, d'un emploi repris en 2024
    /// Partenaire depuis 2024 : pensions du régime général, publique et de la RAFP.
    bool en_couple = false;
    std::optional<Propre> nouvelle_du_partenaire = std::nullopt;
};

/// Droit après l'année 2026 : montants du 1er janvier 2027.
template <class B>
DossierReversion droit_en_2026(const Veuve& v, const BaremesRg& baremes = publies()) {
    const B backend{baremes};
    const ContexteRg ctx{LegislationBackendRef{backend}, &indices(), test_parts_fp()};
    Population pop{2026y};
    const PersonId mari = add_person(pop, add_household(pop), ymd(1955, 3, 10), v.deces, Sex::Male);
    const PersonId veuve = add_person(pop, add_household(pop), v.naissance, v.mort);
    const PersonId autre = add_person(pop, add_household(pop), ymd(1955, 3, 10), std::nullopt, Sex::Male);
    add_union(pop, veuve, mari, ymd(1980, 6, 12), v.en_couple ? ymd(2023, 1, 1) : v.deces,
              v.en_couple ? UnionEndReason::Separation : UnionEndReason::Widowhood, ymd(1980, 6, 12));
    if (v.en_couple) {
        add_union(pop, veuve, autre, ymd(2024, 1, 1), std::nullopt, UnionEndReason::Ongoing);
    }
    // Un trimestre au régime général : la pension, si elle manque, reste à demander.
    add_droits_rg(pop, veuve, 1985y, Cents{100'000}, Trimestres{1}, Trimestres{0});
    if (v.annees_de_services > 0) {
        add_episode(pop, veuve, ymd(2000, 1, 1), ymd(2000 + v.annees_de_services, 1, 1),
                    EpisodeState::EmploymentFpSedentaire, Cents{2'000'000});
    }
    for (int a = 0; a < std::max(v.annees_de_services, v.points_rafp > CentiPoints{0} ? 1 : 0); ++a) {
        add_droits_fp(pop, veuve, Year{2000 + a}, Cents{1'600'000}, Jours{365}, Jours{0}, Trimestres{4},
                      VersantFp::Etat, a == 0 ? v.points_rafp : CentiPoints{0});
    }

    if (v.salaire > Cents{0}) {
        add_episode(pop, veuve, ymd(2024, 1, 1), std::nullopt, EpisodeState::EmploymentPrivate,
                    Cents{std::llround(static_cast<double>(v.salaire.value()) / indices().salaire(2026y))});
    }

    PensionsPropresRg propres{pop.size<Persons>()};
    propres.ajouter(mari, {.effet = ymd(2020, 1, 1), .montants = montants(v.base_du_defunt)});
    const auto ajouter = [&](PersonId p, const std::optional<Propre>& rg, const std::optional<Propre>& publique,
                             const std::optional<Propre>& rafp) {
        if (rg) {
            propres.ajouter(p, {.effet = rg->effet, .montants = montants(rg->montant, rg->majoration, rg->minimum)});
        }
        if (publique) {
            propres.ajouter_publique(
                p, {publique->effet, montants(publique->montant, publique->majoration, publique->minimum)});
            propres.suspendre(p, publique->suspendue, publique->suspendue_en_decembre);
        }
        if (rafp) {
            propres.ajouter_rafp(p, {rafp->effet, Cents{rafp->montant}});
        }
    };
    ajouter(veuve, v.rg, v.publique, v.rafp);
    if (v.rg) {
        propres.ajouter_agirc_arrco(veuve, v.agirc_arrco);
    }
    if (v.en_couple) {
        ajouter(autre, Propre{.montant = 50'000}, Propre{.montant = 110'000, .majoration = 11'000},
                Propre{.montant = 6'000});
        if (v.nouvelle_du_partenaire) {
            propres.ajouter_nouvelle(autre, {v.nouvelle_du_partenaire->effet, Cents{v.nouvelle_du_partenaire->montant}});
        }
    }
    if (v.nouvelle_rg) {
        propres.ajouter_nouvelle(veuve, {v.nouvelle_rg->effet, Cents{v.nouvelle_rg->montant}});
    }
    if (v.nouvelle_agirc_arrco) {
        propres.ajouter_nouvelle_agirc_arrco(veuve,
                                             {v.nouvelle_agirc_arrco->effet, Cents{v.nouvelle_agirc_arrco->montant}});
    }
    if (v.fraction) {
        propres.ajouter_fraction(veuve, {v.fraction->effet, v.fraction->fin, Cents{v.fraction->montant}});
    }
    // Servies de leur effet au 1er janvier suivant compris, ou jamais.
    const std::uint16_t mois = v.suspendues ? std::uint16_t{0} : mois_dus(2026y, v.effet_publiques, std::nullopt);
    const RentesReversion publiques{2026y,
                                    {{veuve, v.effet_publiques, Cents{v.reversion_publique}, mois},
                                     // celle d'une autre personne ne compte pas
                                     {autre, kAncien, Cents{90'000}, 0x1FFF},
                                     {veuve, v.effet_publiques, Cents{v.reversion_rafp}, mois}}};
    const RentesReversion agirc_arrco{2026y,
                                      {{autre, kAncien, Cents{90'000}, 0x1FFF},
                                       {veuve, v.effet_agirc_arrco, Cents{v.reversion_agirc_arrco},
                                        mois_dus(2026y, v.effet_agirc_arrco, std::nullopt)}}};

    const auto unions_de = group_by<unions::PartnerA, unions::PartnerB>(pop.table<Unions>(), pop.size<Persons>());
    const auto episodes_de = group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>());
    const auto droits_de = group_by<droits_rg::Person>(pop.table<DroitsRg>(), pop.size<Persons>());
    const auto lignes_de = group_by<droits_fp::Person>(pop.table<DroitsFp>(), pop.size<Persons>());
    const FamillesRg liens = familles(pop);
    const EpisodeColumns ep{pop.get<episodes::Start>(), pop.get<episodes::End>(), pop.get<episodes::State>(),
                            pop.get<episodes::Wage>(), pop.get<episodes::Quotite>()};
    const FaitsReversion faits{
        .birth = pop.get<persons::BirthDate>(),
        .death = pop.get<persons::DeathDate>(),
        .unions = {pop.get<unions::PartnerA>(), pop.get<unions::PartnerB>(), pop.get<unions::Start>(),
                   pop.get<unions::End>(), pop.get<unions::MarriageDate>()},
        .unions_de = unions_de,
        .ep = ep,
        .episodes_de = episodes_de,
        .dr = {pop.get<droits_rg::Year>(), pop.get<droits_rg::SalairePorteAuCompte>(),
               pop.get<droits_rg::TrimestresCotises>(), pop.get<droits_rg::TrimestresAssimiles>(), pop.get<droits_rg::TrimestresAvpf>()},
        .droits_de = droits_de,
        .familles = liens,
        .publics = {.fp = {pop.get<droits_fp::Year>(), pop.get<droits_fp::Traitement>(),
                           pop.get<droits_fp::JoursSedentaires>(), pop.get<droits_fp::JoursActifs>(),
                           pop.get<droits_fp::Trimestres>(),
                           pop.get<droits_fp::TraitementTempsPlein>(), pop.get<droits_fp::JoursLiquidables>()},
                    .lignes_de = lignes_de,
                    .ep = ep,
                    .episodes_de = episodes_de,
                    .versant = pop.get<persons::Versant>(),
                    .depart = pop.get<persons::DateDepart>()},
        .points_rafp = pop.get<droits_fp::PointsRafp>()};

    std::vector<DossierReversion> dossiers{{.beneficiaire = veuve,
                                            .defunt = mari,
                                            .duree_assurance = Trimestres{160},
                                            .base = Cents{v.base_du_defunt},
                                            .base_taux_plein = Cents{v.base_du_defunt}}};
    const EchecsReversion echecs = avancer_dossiers(
        ctx, faits, propres, {.publiques = publiques, .agirc_arrco = agirc_arrco}, 2026y, dossiers);
    for (const LegislationFailure& e : echecs) {
        FAIL("personne " << e.person.value() << ", erreur " << static_cast<int>(e.error));
    }
    CHECK(dossiers[0].date_effet == first_of_month_plus(v.deces, months{1}));
    return dossiers[0];
}

using enum EtatDroitReversion;

}  // namespace

TEMPLATE_TEST_CASE("ressources de la réversion : cas type P10", "[fast][legislation][fonction_publique][reversion]",
                   CatalaBackend, NativeBackend) {
    // Plafond : 2 080 × 12,02 € = 25 001,60 €, soit 2 083,4667 € par mois. Réversion théorique :
    // 54 % de 800 € = 432 €. Ressources : 700 + 600 + 40 + 500 + 30 = 1 870 €, sans les 60 € de
    // majoration ; 1 870 + 432 - 2 083,4667 = 218,5333 €. Servie : 432 - 218,5333 = 213,4667 €.
    const auto servie = [](const Veuve& v) { return droit_en_2026<TestType>(v).pension_a_l_effet; };
    SECTION("réversion réduite, à titre définitif") {
        const DossierReversion d = droit_en_2026<TestType>({});
        CHECK(d.pension_a_l_effet == Cents{21'347});
        CHECK(d.etat == DefinitiveReduite);
        CHECK(d.date_definitive == kEffet);
        CHECK(d.servi_annee == Cents{21'347} * std::int64_t{7});
    }
    SECTION("le mois du décès du bénéficiaire est dû, même s'il commence ce jour-là") {
        // Effet au 1er juin 2026.
        CHECK(droit_en_2026<TestType>({.mort = ymd(2026, 9, 30)}).servi_annee == Cents{21'347} * std::int64_t{4});
        CHECK(droit_en_2026<TestType>({.mort = ymd(2026, 10, 1)}).servi_annee == Cents{21'347} * std::int64_t{5});
        CHECK(droit_en_2026<TestType>({.mort = ymd(2026, 10, 2)}).servi_annee == Cents{21'347} * std::int64_t{5});
    }
    SECTION("chaque ressource compte pour son montant") {
        // Sans la réversion publique, 432 € : 1 370 + 432 = 1 802 €, sous le plafond.
        CHECK(servie({.reversion_publique = 0}) == Cents{43'200});
        // Une réversion Agirc-Arrco n'en est pas une (R. 353-1, 2° CSS).
        CHECK(servie({.reversion_agirc_arrco = 50'000}) == Cents{21'347});
        // 30, 40, 200 et 300 € de moins.
        CHECK(servie({.reversion_rafp = 0}) == Cents{24'347});
        CHECK(servie({.rafp = Propre{.montant = 0}}) == Cents{25'347});  // capital
        CHECK(servie({.publique = Propre{.montant = 40'000, .majoration = 6'000}}) == Cents{41'347});
        CHECK(servie({.publique = Propre{.montant = 60'000}}) == Cents{21'347});
        // Le complément du minimum garanti en fait partie.
        CHECK(servie({.publique = Propre{.montant = 40'000, .majoration = 6'000, .minimum = 20'000}}) ==
              Cents{21'347});
    }
    SECTION("réversions suspendues") {
        const DossierReversion d = droit_en_2026<TestType>({.suspendues = true});
        CHECK(d.pension_a_l_effet == Cents{43'200});
        CHECK(d.etat == DefinitiveEntiere);
    }
    SECTION("majoration de la complémentaire : comptée") {
        // Circulaire CNAV n° 2006-6, § 13 : la majoration n'est exclue que des pensions de base.
        // Agirc-Arrco de 150 €, majorée de 15 €, RG de 550 € : 550 + 165 = 715 € au lieu de 700.
        // 213,4667 - 15 = 198,4667 €.
        CHECK(servie({.rg = Propre{.montant = 55'000, .majoration = 5'500},
                      .agirc_arrco = {Cents{16'500}, Cents{15'000}, Cents{15'000}}}) == Cents{19'847});
    }
    SECTION("pensions du partenaire, majorations comprises") {
        // Ménage : 1,6 × 2 083,4667 = 3 333,5467 €. Elle : 700 + 600 + 40 = 1 340 € ; réversions
        // suspendues. Lui : 500 + 1 100 + 110 + 60 = 1 770 €, car seule la majoration de la veuve
        // est exclue (circulaire n° 2006-6, § 13). Total 3 110 + 432 = 3 542 €, soit 208,4533 €
        // de trop : 223,5467 €.
        CHECK(servie({.suspendues = true, .en_couple = true}) == Cents{22'355});
    }
}

TEMPLATE_TEST_CASE("ressources de la réversion : retraitée qui travaille, seconde pension, retraite progressive",
                   "[fast][legislation][cumul][reversion]", CatalaBackend, NativeBackend) {
    const auto servie = [](const Veuve& v) { return droit_en_2026<TestType>(v).pension_a_l_effet; };
    SECTION("cas D1 : salaire abattu, pension avant réduction") {
        // De mars à mai, 92 jours sur 365 : 17 853,20 € par an font 4 499,98 € en trois mois, soit
        // 1 499,99 € par mois, comptés 1 049,9953 € dès 55 ans. Pension de 700 €, dont la réduction
        // de cumul ne change rien. 700 + 1 049,9953 + 432 - 2 083,4667 = 98,5286 € de trop :
        // 333,4714 €.
        const Veuve d1{.publique = std::nullopt,
                       .rafp = std::nullopt,
                       .reversion_publique = 0,
                       .reversion_rafp = 0,
                       .salaire = Cents{1'785'320}};
        CHECK(servie(d1) == Cents{33'347});
        // Réduite de 200 €, elle laisserait la réversion entière : 500 + 1 050 + 432 = 1 982 €.
        Veuve reduite = d1;
        reduite.rg = Propre{.montant = 50'000};
        CHECK(servie(reduite) == Cents{43'200});
    }
    SECTION("pension publique suspendue") {
        // P10 sans ses 600 € : 1 270 + 432 = 1 702 €, sous le plafond. L'état de mai vaut pour les
        // trois mois (R. 815-42, al. 2 CSS).
        const auto suspendue = [&](std::initializer_list<month> mois) {
            Propre p{.montant = 60'000, .majoration = 6'000};
            for (const month m : mois) {
                p.suspendue.ajouter(m);
            }
            return servie({.publique = p});
        };
        CHECK(suspendue({March, April, May}) == Cents{43'200});
        CHECK(suspendue({May}) == Cents{43'200});
        CHECK(suspendue({March, April}) == Cents{21'347});
        CHECK(suspendue({June}) == Cents{21'347});
        // Réversion au 1er janvier : l'état de décembre 2025.
        const auto en_janvier = [&](bool en_decembre) {
            Propre p{.montant = 60'000, .majoration = 6'000, .suspendue_en_decembre = en_decembre};
            p.suspendue.ajouter(January);
            return servie({.deces = ymd(2025, 12, 20), .publique = p, .effet_publiques = kAncien});
        };
        CHECK(en_janvier(true) == Cents{43'200});
        CHECK(en_janvier(false) == Cents{21'347});
    }
    SECTION("secondes pensions") {
        // P10, et 100 € au régime général depuis janvier, 50 € à l'Agirc-Arrco depuis mai : 300 et
        // 50 € sur le trimestre, soit 116,6667 € par mois. 213,4667 - 116,6667 = 96,80 €.
        const Veuve v{.nouvelle_rg = Propre{.montant = 10'000, .effet = ymd(2026, 1, 1)},
                      .nouvelle_agirc_arrco = Propre{.montant = 5'000, .effet = ymd(2026, 5, 1)}};
        const DossierReversion d = droit_en_2026<TestType>(v);
        CHECK(d.pension_a_l_effet == Cents{9'680});
        // Elles ne comptent pas parmi les pensions personnelles qui fixent la date définitive.
        CHECK(d.etat == DefinitiveReduite);
        CHECK(d.date_definitive == kEffet);
        // Cas du partenaire : 223,5467 - 100 = 123,5467 €.
        CHECK(servie({.suspendues = true,
                      .en_couple = true,
                      .nouvelle_du_partenaire = Propre{.montant = 10'000, .effet = ymd(2026, 1, 1)}}) == Cents{12'355});
    }
    SECTION("retraite progressive en cours") {
        // La fraction servie, 1 340 €, tient lieu des pensions de P10 : même réversion, mais toujours
        // révisable, puisque la pension complète reste à demander.
        const Veuve v{.rg = std::nullopt,
                      .publique = std::nullopt,
                      .rafp = std::nullopt,
                      .fraction = Fraction{.montant = 134'000, .effet = ymd(2025, 10, 1)}};
        const DossierReversion d = droit_en_2026<TestType>(v);
        CHECK(d.pension_a_l_effet == Cents{21'347});
        CHECK(d.etat == Revisable);
        CHECK_FALSE(d.date_definitive.has_value());
        // Un mois sur trois seulement : 446,67 € au lieu de 1 340. 976,67 + 432 € : entière.
        Veuve recente = v;
        recente.fraction->effet = ymd(2026, 5, 1);
        CHECK(servie(recente) == Cents{43'200});
    }
    SECTION("pension complète après une retraite progressive") {
        // Fraction de 700 € jusqu'en avril, pension complète de 1 340 € dès mai : le nouveau montant
        // vaut pour les trois mois, et non pour le seul mois de mai. Comme P10.
        const Veuve v{.rg = Propre{.montant = 134'000, .effet = ymd(2026, 5, 1)},
                      .publique = std::nullopt,
                      .rafp = std::nullopt,
                      .fraction = Fraction{.montant = 70'000, .effet = ymd(2025, 10, 1), .fin = ymd(2026, 5, 1)}};
        CHECK(servie(v) == Cents{21'347});
        // Emploi perdu en mars, pension en mai : elle a versé une mensualité. 446,67 + 530 + 432 €.
        Veuve interrompue = v;
        interrompue.fraction->fin = ymd(2026, 4, 1);
        CHECK(servie(interrompue) == Cents{43'200});
    }
}

TEMPLATE_TEST_CASE("réversion du régime général : revalorisation en cours d'année, pension du défunt",
                   "[fast][legislation][reversion]", CatalaBackend, NativeBackend) {
    // + 4 % au 1er juillet 2026 et + 1 % au 1er janvier 2027. La pension du défunt, prise en 2020,
    // est au niveau du 1er janvier 2026 : 800 € × 1,04 × 1,01 = 840,32 €, que le décès, donc l'effet
    // de la réversion, précède ou suive le 1er juillet.
    BaremesRg b = publies();
    b.revalorisation_pensions.pop_back();
    b.revalorisation_pensions.push_back({ymd(2026, 7, 1), Taux{104'000}});
    b.revalorisation_pensions.push_back({ymd(2027, 1, 1), Taux{101'000}});
    for (const Date deces : {kDeces, ymd(2026, 10, 20)}) {
        const DossierReversion d = droit_en_2026<TestType>({.deces = deces, .base_du_defunt = 80'000}, b);
        CHECK(d.base == Cents{84'032});
        CHECK(d.base_taux_plein == Cents{84'032});
    }
}

TEMPLATE_TEST_CASE("ressources de la réversion : révisions et date définitive",
                   "[fast][legislation][fonction_publique][reversion]", CatalaBackend, NativeBackend) {
    SECTION("pension publique plus tardive") {
        // Au 1/6 : 700 + 40 + 530 + 432 = 1 702 €, sous le plafond ; au 1/10, une mensualité de la
        // pension publique sur les trois mois, 1 902 €, encore dessous. Trois mois après son effet,
        // le 1/12, les trois comptent : 213,47 €, à titre définitif.
        const DossierReversion d = droit_en_2026<TestType>(
            {.publique = Propre{.montant = 60'000, .majoration = 6'000, .effet = ymd(2026, 9, 1)}});
        CHECK(d.pension_a_l_effet == Cents{43'200});
        CHECK(d.date_definitive == ymd(2026, 12, 1));
        CHECK(d.etat == DefinitiveReduite);
        CHECK(d.servi_annee == Cents{43'200 * 6 + 21'347});
        // 1 500 € : 500 € par mois au 1/10 (circulaire CNAV n° 2010-58, § 22 et 24), 2 202 €, donc
        // 118,5333 € de trop et 313,4667 € servis ; au 1/12, 3 202 € : plus rien, à titre définitif.
        const DossierReversion e =
            droit_en_2026<TestType>({.publique = Propre{.montant = 150'000, .effet = ymd(2026, 9, 1)}});
        CHECK(e.servi_annee == Cents{43'200 * 4 + 31'347 * 2});
        CHECK(e.etat == Eteinte);
    }
    SECTION("RAFP en dernier, même en capital") {
        // Le capital ne change pas les ressources, 1 830 €, mais il est la dernière pension demandée.
        const DossierReversion d = droit_en_2026<TestType>({.rafp = Propre{.montant = 0, .effet = ymd(2026, 9, 1)}});
        CHECK(d.pension_a_l_effet == Cents{25'347});
        CHECK(d.date_definitive == ymd(2026, 12, 1));
        CHECK(d.etat == DefinitiveReduite);
        CHECK(d.servi_annee == Cents{25'347} * std::int64_t{7});
    }
    SECTION("réversions publiques ouvertes après celle du régime général") {
        // Points RAFP sans prestation : un droit reste à demander, la réversion reste révisable.
        // Ressources : 700 + 640 = 1 340 €, soit 432 € du 1/6 au 1/9 compris : l'effet du 1/9 ne
        // compte que le mois suivant (circulaire CNAV n° 2010-58, § 22 ; EAD-024). Au 1/10,
        // 1 870 € : 1 870 + 432 - 2 083,4667 = 218,5333 € de trop, donc 213,4667 €.
        const DossierReversion d = droit_en_2026<TestType>({.publique = Propre{.montant = 64'000},
                                                            .rafp = std::nullopt,
                                                            .effet_publiques = ymd(2026, 9, 1),
                                                            .points_rafp = CentiPoints{10'000}});
        CHECK(d.pension_a_l_effet == Cents{43'200});
        CHECK(d.etat == Revisable);
        CHECK_FALSE(d.date_definitive.has_value());
        CHECK(d.servi_annee == Cents{43'200 * 4 + 21'347 * 3});
        CHECK(d.pension == Cents{21'347});
        // Effet du 1/12 : compté au 1er janvier. Effet du 1er janvier suivant : pas encore.
        const auto ouvertes_le = [](Date effet) {
            return droit_en_2026<TestType>({.publique = Propre{.montant = 64'000},
                                            .rafp = std::nullopt,
                                            .effet_publiques = effet,
                                            .points_rafp = CentiPoints{10'000}});
        };
        CHECK(ouvertes_le(ymd(2026, 12, 1)).servi_annee == Cents{43'200} * std::int64_t{7});
        CHECK(ouvertes_le(ymd(2026, 12, 1)).pension == Cents{21'347});
        CHECK(ouvertes_le(ymd(2027, 1, 1)).pension == Cents{43'200});
        // Le jour de la date définitive, trois mois après la pension publique du 1/5 : trop tard
        // pour compter, la réversion reste entière à vie.
        const DossierReversion e = droit_en_2026<TestType>(
            {.publique = Propre{.montant = 64'000, .effet = ymd(2026, 5, 1)}, .effet_publiques = ymd(2026, 8, 1)});
        CHECK(e.date_definitive == ymd(2026, 8, 1));
        CHECK(e.etat == DefinitiveEntiere);
        CHECK(e.pension == Cents{43'200});
    }
    SECTION("réversions publiques ouvertes le même jour") {
        // Elles comptent à plein dès l'ouverture, comme des réversions servies depuis longtemps
        // (interprétation provisoire, EAD-024). Définitive dès l'ouverture : 213,47 € (P10).
        for (const Date effet : {kEffet, kAncien}) {
            const DossierReversion d = droit_en_2026<TestType>({.effet_publiques = effet});
            CHECK(d.pension_a_l_effet == Cents{21'347});
            CHECK(d.etat == DefinitiveReduite);
            CHECK(d.servi_annee == Cents{21'347} * std::int64_t{7});
            CHECK(d.pension == Cents{21'347});
        }
        // Encore révisable : le même montant du 1/6 au 1er janvier.
        const DossierReversion r = droit_en_2026<TestType>({.publique = Propre{.montant = 64'000},
                                                            .rafp = std::nullopt,
                                                            .effet_publiques = kEffet,
                                                            .points_rafp = CentiPoints{10'000}});
        CHECK(r.pension_a_l_effet == Cents{21'347});
        CHECK(r.etat == Revisable);
        CHECK(r.servi_annee == Cents{21'347} * std::int64_t{7});
        CHECK(r.pension == Cents{21'347});
    }
    SECTION("ressources des douze mois : les mêmes réversions comptent pour douze mensualités") {
        // Seconde pension de 900 € depuis mai : une mensualité. Sur trois mois, 1 870 + 300 = 2 170 €,
        // au-dessus du quart du plafond (2 083,4667 € par mois) ; sur douze, 1 870 + 75 = 1 945 €,
        // au-dessous (R. 353-1). 1 945 + 432 - 2 083,4667 = 293,5333 € de trop : 138,4667 €.
        const DossierReversion d = droit_en_2026<TestType>(
            {.effet_publiques = kEffet, .nouvelle_rg = Propre{.montant = 90'000, .effet = ymd(2026, 5, 1)}});
        CHECK(d.pension_a_l_effet == Cents{13'847});
        CHECK(d.etat == DefinitiveReduite);
    }
    SECTION("seconde pension ouverte pendant l'année") {
        // RAFP à demander, donc révisable. P10 au 1/6 ; 150 € depuis le 1/9 : 50 € par mois au
        // 1/10 (circulaire CNAV n° 2010-58, § 22), 213,4667 - 50 = 163,4667 € ; 63,4667 € au 1er janvier.
        const DossierReversion d = droit_en_2026<TestType>(
            {.publique = Propre{.montant = 64'000},
             .rafp = std::nullopt,
             .points_rafp = CentiPoints{10'000},
             .nouvelle_rg = Propre{.montant = 15'000, .effet = ymd(2026, 9, 1)}});
        CHECK(d.pension_a_l_effet == Cents{21'347});
        CHECK(d.servi_annee == Cents{21'347 * 4 + 16'347 * 3});
        CHECK(d.pension == Cents{6'347});
    }
    SECTION("retraite progressive ouverte, puis finie pendant l'année") {
        // RAFP à demander, donc révisable ; réversions publiques de 530 €. Fraction de 3 600 € depuis
        // le 1/9 : 1 200 € par mois au 1/10, 530 + 1 200 + 432 - 2 083,4667 = 78,5333 € de trop,
        // donc 353,4667 € ; suspendue au 1er janvier.
        const Veuve seule{.rg = std::nullopt,
                          .publique = std::nullopt,
                          .rafp = std::nullopt,
                          .points_rafp = CentiPoints{10'000}};
        Veuve v = seule;
        v.fraction = Fraction{.montant = 360'000, .effet = ymd(2026, 9, 1)};
        const DossierReversion d = droit_en_2026<TestType>(v);
        CHECK(d.servi_annee == Cents{43'200 * 4 + 35'347 * 3});
        CHECK(d.pension == Cents{0});
        // 1 300 € depuis 2022, finie le 1/9 : 178,5333 € de trop, donc 253,4667 €, puis 432 €.
        v.fraction = Fraction{.montant = 130'000, .effet = kAncien, .fin = ymd(2026, 9, 1)};
        const DossierReversion f = droit_en_2026<TestType>(v);
        CHECK(f.pension_a_l_effet == Cents{25'347});
        CHECK(f.servi_annee == Cents{25'347 * 4 + 43'200 * 3});
    }
    SECTION("pension publique encore à demander") {
        const auto droit = [](int annees) {
            return droit_en_2026<TestType>(
                {.publique = std::nullopt, .rafp = std::nullopt, .annees_de_services = annees});
        };
        CHECK(droit(0).etat == DefinitiveEntiere);
        CHECK(droit(1).etat == DefinitiveEntiere);  // moins de deux ans : tout est au régime général
        CHECK(droit(10).etat == DefinitiveEntiere);  // de même, radiée avant 2011 : il en faut quinze
        CHECK(droit(11).etat == Revisable);
        CHECK_FALSE(droit(11).date_definitive.has_value());
    }
}

TEMPLATE_TEST_CASE("ressources de la réversion : majoration de 11,1 %",
                   "[fast][legislation][fonction_publique][reversion]", CatalaBackend, NativeBackend) {
    // L. 353-6 : 67 ans, toutes les pensions, majorations comprises, sous 3 020,07 € par
    // trimestre. Pension du défunt de 500 € : 270 €, portés au minimum de 334,9275 €.
    // Pensions : 200 + 200 + 50 + 10 + 170 + 30 = 660 €, soit 1 980 €, et 1 004,78 € de réversion.
    // La majoration entière, 37,18 € par mois, ferait 3 096,31 € : elle est limitée à
    // (3 020,07 - 1 980 - 1 004,78) / 3 = 11,76 €. Servie : 346,69 €.
    const Veuve v{.base_du_defunt = 50'000,
                  .naissance = ymd(1958, 3, 10),
                  .rg = Propre{.montant = 20'000},
                  .publique = Propre{.montant = 20'000, .majoration = 5'000},
                  .rafp = Propre{.montant = 1'000},
                  .reversion_publique = 17'000,
                  .reversion_rafp = 3'000};
    CHECK(droit_en_2026<TestType>(v).pension_a_l_effet == Cents{34'669});
    // Sans les réversions publiques, la majoration est entière : 334,93 + 37,18 = 372,11 €.
    Veuve seule = v;
    seule.suspendues = true;
    CHECK(droit_en_2026<TestType>(seule).pension_a_l_effet == Cents{37'211});
    // Réversion Agirc-Arrco de 200 € à leur place : 660 € encore, majoration de 11,76 €.
    seule.reversion_agirc_arrco = 20'000;
    CHECK(droit_en_2026<TestType>(seule).pension_a_l_effet == Cents{34'669});
    // Ouverte le même jour, elle compte autant, comme les réversions publiques plus haut (EAD-024).
    seule.effet_agirc_arrco = kEffet;
    CHECK(droit_en_2026<TestType>(seule).pension_a_l_effet == Cents{34'669});
}

TEMPLATE_TEST_CASE("ressources de l'ASPA : cas type P10", "[fast][legislation][fonction_publique][aspa]",
                   CatalaBackend, NativeBackend) {
    // Au 1/1/2026. RG 150 €, publique 200 + 20 €, RAFP 10 €, réversions publique de 180 € et RG
    // de 334,93 € : 894,93 €, soit 10 739,16 € par an. (12 523,14 - 10 739,16) / 12 = 148,665,
    // tronqués à 148,66 €. Ni la réversion suspendue, ni les capitaux de la RAFP ne comptent.
    const TestType backend{publies()};
    const ContexteRg ctx{LegislationBackendRef{backend}, &indices(), test_parts_fp()};
    Population pop{2025y};
    const PersonId veuve = add_person(pop, add_household(pop), ymd(1959, 3, 10));
    const auto mari = [&](Date deces) {
        return add_person(pop, add_household(pop), ymd(1955, 3, 10), deces, Sex::Male);
    };
    const PersonId premier = mari(ymd(2010, 5, 20));
    const PersonId second = mari(ymd(2024, 5, 20));
    const Date propre = ymd(2022, 9, 1);
    const Date reversion = ymd(2024, 6, 1);
    add_pension(pop, veuve, propre, Cents{15'000});
    add_pension_publique(pop, veuve, Regime::Sre, veuve, propre, Cents{22'000});
    add_pension_publique(pop, veuve, Regime::Rafp, veuve, propre, Cents{1'000});
    add_reversion(pop, veuve, second, reversion, Cents{33'493});
    add_pension_publique(pop, veuve, Regime::Sre, second, reversion, Cents{18'000});
    const PensionId suspendue = add_pension_publique(pop, veuve, Regime::Cnracl, premier, ymd(2010, 6, 1), Cents{0});
    pop.get_mut<pensions::AmountAtStart>()[suspendue] = Cents{30'000};
    pop.get_mut<pensions::End>()[suspendue] = reversion;
    const PensionId capital = add_pension_publique(pop, veuve, Regime::Rafp, second, reversion, Cents{0});
    pop.get_mut<pensions::Capital>()[capital] = Cents{500'000};
    AllocationsAspa{ctx}.run(View<AllocationsAspa::access>{pop}, YearContext{2025y, rng::Seed{0}});
    REQUIRE(pop.size<LegislationLog>() == 0);
    REQUIRE(pop.size<Allocations>() == 1);
    CHECK(pop.get<allocations::Person>()[AllocationId{0}] == veuve);
    CHECK(pop.get<allocations::Start>()[AllocationId{0}] == ymd(2026, 1, 1));
    CHECK(pop.get<allocations::MonthlyAmount>()[AllocationId{0}] == Cents{14'866});

    // La même, avec d'autres pensions et un cumul. `suspension` : dernier mois de 2025 où le service
    // de la pension publique est suspendu.
    const auto allocation = [&](std::optional<month> suspension) {
        Population q = pop;
        q.get_mut<allocations::MonthlyAmount>()[AllocationId{0}] = Cents{0};
        MoisCivils mois;
        if (suspension) {
            mois.ajouter(*suspension);
        }
        const ReductionCumulId r = add_reduction_cumul(q, veuve, 2025y, Cents{600'000}, Cents{120'000}, Cents{0});
        q.get_mut<reductions_cumul::MoisSuspendus>()[r] = mois;
        AllocationsAspa{ctx}.run(View<AllocationsAspa::access>{q}, YearContext{2025y, rng::Seed{0}});
        REQUIRE(q.size<LegislationLog>() == 0);
        REQUIRE(q.size<Allocations>() == 1);
        return q.get<allocations::MonthlyAmount>()[AllocationId{0}];
    };
    // Une réduction ne change rien. Suspendue en décembre, la pension publique n'est pas une
    // ressource : 148,665 + 220 = 368,665 €.
    CHECK(allocation(std::nullopt) == Cents{14'866});
    CHECK(allocation(November) == Cents{14'866});
    CHECK(allocation(December) == Cents{36'866});
    // Seconde pension de 20 €, seconde réversion de 10 € et fraction de 30 € : 60 € de moins.
    const auto ajouter = [&](PensionKind kind, PersonId origine, Cents montant) {
        const PensionId r = is_reversion(kind) ? add_reversion(pop, veuve, origine, reversion, montant)
                                               : add_pension(pop, veuve, propre, montant);
        pop.get_mut<pensions::Kind>()[r] = kind;
    };
    ajouter(PensionKind::NouvellePension, veuve, Cents{2'000});
    ajouter(PensionKind::ReversionNouvelle, second, Cents{1'000});
    ajouter(PensionKind::Progressive, veuve, Cents{3'000});
    CHECK(allocation(std::nullopt) == Cents{8'866});
}

namespace {

// --- Familles simulées --------------------------------------------------------------------

/// Tous les agents au SRE : 25 % de primes, donc 18 000 € de traitement pour 24 000 € de salaire.
const ContexteRg& etat() {
    static const ContexteRg ctx = [] {
        ContexteRg c = reference_legislation();
        c.parts_fp.sre.fill(Taux{100'000});
        return c;
    }();
    return ctx;
}

void controler(const Population& pop) {
    CHECK(describe(validate(pop)) == describe(std::vector<Violation>{}));
    CHECK(describe(validate_droits(pop)) == describe(std::vector<Violation>{}));
    CHECK(audit_legislation(pop, etat()).empty());
}

Population rejouer(Population pop) {
    const auto menage = pop.get_mut<persons::Household>();
    for (const UnionId u : pop.table<Unions>().row_ids()) {
        if (!pop.get<unions::End>()[u]) {
            menage[pop.get<unions::PartnerB>()[u]] = menage[pop.get<unions::PartnerA>()[u]];
        }
    }
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, etat(), DepartureParams{}, rng::Seed{0},
                            rng::Replication{0});
    REQUIRE(r.has_value());
    controler(*r);
    return std::move(*r);
}

void simuler(Population& pop, Year last_year) {
    EngineParams params = quiet_params();
    params.unions.separation_annual_rates.fill(0.0);  // les couples ne se séparent que si le test le dit
    const AnnualScheduler scheduler = make_annual_scheduler(params, etat());
    REQUIRE(simulate(pop, scheduler, SimulationOptions{.seed = rng::Seed{1}, .last_year = last_year}).has_value());
    controler(pop);
}

/// Né le 15/6/1945 : salarié du privé de 1965 à 2000, puis agent jusqu'au 1/7/2011 : deux ans de
/// services suffisent à cette date. Mort le 10/5/2019.
PersonId mari_polypensionne(Population& pop) {
    const Date deces = ymd(2019, 5, 10);
    const PersonId p = add_person(pop, add_household(pop), ymd(1945, 6, 15), deces, Sex::Male);
    add_episode(pop, p, ymd(1965, 7, 1), ymd(2000, 1, 1), EpisodeState::EmploymentPrivate, Cents{4'000'000});
    add_episode(pop, p, ymd(2000, 1, 1), ymd(2011, 7, 1), EpisodeState::EmploymentFpSedentaire, Cents{2'400'000});
    add_episode(pop, p, ymd(2011, 7, 1), deces, EpisodeState::Retirement, Cents{0});
    return p;
}

void veuvage(Population& pop, PersonId veuve, PersonId mari, Date mariage) {
    add_union(pop, veuve, mari, mariage, pop.get<persons::DeathDate>()[mari], UnionEndReason::Widowhood, mariage);
}

PensionId ligne(const Population& pop, PersonId p, PersonId origine, Regime regime) {
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Person>()[r] == p && pop.get<pensions::Origin>()[r] == origine &&
            pop.get<pensions::Regime>()[r] == regime) {
            return r;
        }
    }
    FAIL("pension absente : personne " << p.value() << ", régime " << static_cast<int>(regime));
    std::abort();
}
Cents mensuel(const Population& pop, PersonId p, PersonId origine, Regime regime) {
    return pop.get<pensions::MonthlyAmount>()[ligne(pop, p, origine, regime)];
}

EtatDroitReversion etat_rg(const Population& pop, PersonId p) {
    for (const DroitsReversionId r : pop.table<DroitsReversion>().row_ids()) {
        if (pop.get<droits_reversion::Person>()[r] == p && pop.get<droits_reversion::Regime>()[r] == Regime::Rg) {
            return pop.get<droits_reversion::Etat>()[r];
        }
    }
    FAIL("droit absent");
    std::abort();
}

/// Réversion entière du régime général : 54 % de la pension de base et de la surcote du défunt.
Cents entiere(const Population& pop, PersonId mari) {
    const PensionId r = ligne(pop, mari, mari, Regime::Rg);
    return Cents{((pop.get<pensions::BaseAmount>()[r] + pop.get<pensions::SurcoteAmount>()[r]).value() * 54 + 50) /
                 100};
}

bool proches(Cents a, Cents b, std::int64_t tolerance) { return std::abs(a.value() - b.value()) <= tolerance; }

/// Plafond de ressources mensuel d'une personne seule en 2020, que les tests reprennent pour
/// 2019 : 2 080 × 10,15 € = 21 112 € par an.
constexpr Cents kPlafond2020{175'933};

}  // namespace

TEST_CASE("ressources simulées : une veuve de la fonction publique",
          "[fast][legislation][fonction_publique][reversion]") {
    // Quatre veuves de 64 ans, retraitées de la fonction publique, perdent leur mari le 10/5/2019.
    // Leurs réversions, publique et du régime général, prennent effet le même jour, le 1/6/2019. Les
    // trois premières sont parties le 1/7/2017 : réversion définitive dès l'ouverture.
    // 1. 24 000 € de salaire, trois enfants : la majoration de sa pension ne compte pas, celle de
    //    sa réversion publique compte.
    // 2. Salaire de 9 000 € : pension portée au minimum garanti, qui compte.
    // 3. Agente à 72 000 € dès 1975 : sa RAFP est une rente ; ses ressources dépassent le plafond
    //    et la réversion du régime général n'est pas ouverte.
    // 4. Comme la première, mais partie le 1/6/2019 : sa réversion n'est définitive que le 1/9.
    Population pop{2020y};
    const auto couple = [&](Cents salaire, bool enfants, Date depart = ymd(2017, 7, 1)) {
        const PersonId mari = mari_polypensionne(pop);
        const PersonId veuve = add_person(pop, add_household(pop), ymd(1955, 3, 20));
        add_episode(pop, veuve, ymd(1975, 7, 1), depart, EpisodeState::EmploymentFpSedentaire, salaire);
        add_episode(pop, veuve, depart, std::nullopt, EpisodeState::Retirement, Cents{0});
        veuvage(pop, veuve, mari, ymd(1980, 6, 1));
        for (const int a : {1981, 1983, 1985}) {
            if (enfants) {
                const PersonId e = add_person(pop, add_household(pop), ymd(a, 1, 10));
                add_filiation(pop, mari, e);
                add_filiation(pop, veuve, e);
            }
        }
        return std::pair{veuve, mari};
    };
    const auto [mere, pere] = couple(Cents{2'400'000}, true);
    const auto [modeste, mari2] = couple(Cents{900'000}, false);
    const auto [aisee, mari3] = couple(Cents{7'200'000}, false);
    const auto [recente, mari4] = couple(Cents{2'400'000}, true, ymd(2019, 6, 1));
    pop = rejouer(std::move(pop));

    const auto reduite = [&](PersonId veuve, PersonId mari) {
        const PensionId propre = ligne(pop, veuve, veuve, Regime::Sre);
        const Cents hors_majoration = pop.get<pensions::BaseAmount>()[propre] +
                                      pop.get<pensions::SurcoteAmount>()[propre] +
                                      pop.get<pensions::MinimumAmount>()[propre];
        CHECK(pop.get<pensions::MonthlyAmount>()[propre] > hors_majoration);
        const Cents publique = mensuel(pop, veuve, mari, Regime::Sre);
        CHECK(pop.get<pensions::Capital>()[ligne(pop, veuve, veuve, Regime::Rafp)] > Cents{0});  // pas une ressource
        const Cents reste = kPlafond2020 - hors_majoration - publique;
        CHECK(reste > Cents{0});
        CHECK(reste < entiere(pop, mari));
        // Sa réversion, réduite, est majorée de 10 %.
        CHECK(proches(pop.get<pensions::BaseAmount>()[ligne(pop, veuve, mari, Regime::Rg)], reste, 2));
        CHECK(etat_rg(pop, veuve) == DefinitiveReduite);
    };
    reduite(mere, pere);
    reduite(recente, mari4);

    const PensionId minimum = ligne(pop, modeste, modeste, Regime::Sre);
    CHECK(pop.get<pensions::MinimumAmount>()[minimum] > Cents{0});
    const Cents sans_minimum = pop.get<pensions::BaseAmount>()[minimum] + mensuel(pop, modeste, mari2, Regime::Sre);
    CHECK(sans_minimum + entiere(pop, mari2) < kPlafond2020);  // le minimum garanti seul la réduit
    CHECK(proches(mensuel(pop, modeste, mari2, Regime::Rg),
                  kPlafond2020 - pop.get<pensions::MonthlyAmount>()[minimum] - mensuel(pop, modeste, mari2, Regime::Sre),
                  2));

    CHECK(etat_rg(pop, aisee) == EnAttente);
    CHECK(mensuel(pop, aisee, aisee, Regime::Rafp) > Cents{0});
    CHECK(mensuel(pop, aisee, aisee, Regime::Sre) > kPlafond2020);
}

TEST_CASE("ressources simulées : retraitée qui travaille, retraite progressive, pension suspendue",
          "[fast][legislation][cumul][progressive][reversion]") {
    // Une veuve d'un salarié du privé mort le 10/5/2029 ; réversion ouverte le 1/6. L'audit de
    // rejouer() recalcule de son côté les ressources de chaque année.
    constexpr auto kPrive = EpisodeState::EmploymentPrivate;
    constexpr auto kRetraite = EpisodeState::Retirement;
    PersonId mari;
    PersonId p;
    Date jour_du_deces = ymd(2029, 5, 10);
    /// Vue du 1er janvier `t0`, avant ou après la mort du mari. `carriere` ajoute les épisodes de `p`.
    const auto rejouee = [&](Year t0, Date naissance, const auto& carriere) {
        Population pop{t0};
        const std::optional<Date> deces = first_day_of(t0) > jour_du_deces ? std::optional{jour_du_deces} : std::nullopt;
        mari = add_person(pop, add_household(pop), ymd(1960, 6, 15), deces, Sex::Male);
        add_episode(pop, mari, ymd(1980, 7, 1), ymd(2024, 7, 1), kPrive, Cents{4'000'000});
        add_episode(pop, mari, ymd(2024, 7, 1), deces, kRetraite, Cents{0});
        p = add_person(pop, add_household(pop), naissance);
        carriere(pop);
        add_union(pop, p, mari, ymd(1985, 6, 1), deces,
                  deces ? UnionEndReason::Widowhood : UnionEndReason::Ongoing, ymd(1985, 6, 1));
        return rejouer(std::move(pop));
    };
    const auto propres = [&](const Population& pop, PensionKind kind) {
        Cents total{0};
        for (const PensionId r : pop.table<Pensions>().row_ids()) {
            if (pop.get<pensions::Person>()[r] == p && pop.get<pensions::Kind>()[r] == kind) {
                total += pop.get<pensions::MonthlyAmount>()[r];
            }
        }
        return total;
    };
    const auto a_l_effet = [&](const Population& pop) {
        return pop.get<pensions::AmountAtStart>()[ligne(pop, p, mari, Regime::Rg)];
    };
    // Avant 2030, montants du 1/1/2029, et réversion entière : 54 % de la pension de base du mari.
    const auto entiere_en_2029 = [&](const Population& avant) { return entiere(avant, mari); };
    // 70 % du salaire de mars à mai 2029, 92 jours sur 365, par mois.
    const auto salaire_retenu = [](Cents annuel) {
        return Cents{std::llround(0.7 * static_cast<double>(annuel.value()) * etat().indices->salaire(2029y) * 92.0 /
                                  365.0 / 3.0)};
    };
    const Cents plafond = [] {  // 2 080 SMIC horaires du 1/1/2029, par mois
        auto publies = charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
        REQUIRE(publies.has_value());
        const auto b = baremes_depuis_hypotheses(*publies, *etat().indices, Year{1901}, Year{2100});
        REQUIRE(b.has_value());
        const auto v = std::ranges::find(b->annuel, 2029y, &ValeursAnnuellesRg::annee);
        return Cents{v->smic_horaire_1er_janvier.value() * 2'080 / 12};
    }();

    SECTION("cumul réduit") {
        // Partie à 63 ans sans le taux plein, réembauchée à 14 000 € : une part de sa pension est
        // retenue. Ses ressources comptent la pension due.
        const Cents salaire{1'400'000};
        const auto carriere = [&](Population& pop) {
            add_episode(pop, p, ymd(1988, 1, 1), ymd(2027, 10, 1), kPrive, Cents{1'500'000});
            add_episode(pop, p, ymd(2027, 10, 1), ymd(2028, 1, 1), kRetraite, Cents{0});
            add_episode(pop, p, ymd(2028, 1, 1), std::nullopt, kPrive, salaire);
        };
        const Population avant = rejouee(2029y, ymd(1964, 3, 20), carriere);
        const Population pop = rejouee(2030y, ymd(1964, 3, 20), carriere);
        Cents reduction{0};
        for (const ReductionCumulId r : pop.table<ReductionsCumul>().row_ids()) {
            if (pop.get<reductions_cumul::Year>()[r] == 2029y) {
                reduction = pop.get<reductions_cumul::ReductionBase>()[r];
            }
        }
        const Cents due = propres(avant, PensionKind::DroitPropre);
        const Cents reste = plafond - due - salaire_retenu(salaire);
        INFO("retenu " << reduction.value() << ", due " << due.value() << ", reste " << reste.value() << ", servie "
                       << a_l_effet(pop).value());
        CHECK(reduction > Cents{100'000});
        CHECK(reste > Cents{0});
        CHECK(reste < entiere_en_2029(avant));
        CHECK(proches(a_l_effet(pop), reste, 2));
        CHECK(etat_rg(pop, p) == DefinitiveReduite);
    }
    SECTION("retraite progressive, puis pension complète") {
        // À mi-temps du 1/7/2026 au 1/9/2029, puis retraitée. Au 1/6 : la fraction et le salaire ; la
        // réversion reste révisable. Au 1/12, trois mois après la pension complète : elle seule, à titre
        // définitif.
        const Cents partiel = salaire_a_la_quotite(Cents{2'000'000}, Quotite{50});
        const auto carriere = [&](Population& pop) {
            const bool finie = pop.as_of() > ymd(2029, 9, 1);
            add_episode(pop, p, ymd(1985, 1, 1), ymd(2026, 7, 1), kPrive, Cents{2'000'000});
            add_episode(pop, p, ymd(2026, 7, 1), finie ? std::optional{ymd(2029, 9, 1)} : std::nullopt, kPrive, partiel,
                        Quotite{50});
            if (finie) {
                add_episode(pop, p, ymd(2029, 9, 1), std::nullopt, kRetraite, Cents{0});
            }
        };
        const Population avant = rejouee(2029y, ymd(1965, 3, 20), carriere);
        const Population pop = rejouee(2030y, ymd(1965, 3, 20), carriere);
        const Cents fraction = propres(avant, PensionKind::Progressive);
        const Cents reste = plafond - fraction - salaire_retenu(partiel);
        INFO("fraction " << fraction.value() << ", reste " << reste.value() << ", servie " << a_l_effet(pop).value());
        CHECK(fraction > Cents{40'000});
        CHECK(reste < entiere_en_2029(avant));
        CHECK(proches(a_l_effet(pop), reste, 2));
        // La pension complète, aux montants de 2029 ; la réversion est lue après la revalorisation du
        // 1/1/2030, selon les prix de 2029.
        Cents complete{0};
        for (const PensionId r : pop.table<Pensions>().row_ids()) {
            if (pop.get<pensions::Person>()[r] == p && pop.get<pensions::Kind>()[r] == PensionKind::DroitPropre) {
                complete += pop.get<pensions::AmountAtStart>()[r];
            }
        }
        const double prix = etat().indices->prix(2029y) / etat().indices->prix(2028y);
        const Cents finale{std::llround(static_cast<double>((plafond - complete).value()) * prix)};
        CHECK(proches(mensuel(pop, p, mari, Regime::Rg), finale, 40));  // coefficient à trois décimales
        CHECK(etat_rg(pop, p) == DefinitiveReduite);
    }
    SECTION("pension publique suspendue") {
        // Aide-soignante partie le 1/1/2028, à 62 ans, en emploi depuis mars : sa pension publique est
        // suspendue tant que le régime général attend ses 67 ans, le 1/7/2032.
        const Cents salaire{1'000'000};
        const auto carriere = [&](Population& pop) {
            add_episode(pop, p, ymd(1986, 10, 1), ymd(1998, 1, 1), kPrive, Cents{2'000'000});
            add_episode(pop, p, ymd(1998, 1, 1), ymd(2028, 1, 1), EpisodeState::EmploymentFpActive, Cents{2'000'000});
            add_episode(pop, p, ymd(2028, 1, 1), ymd(2028, 3, 1), kRetraite, Cents{0});
            add_episode(pop, p, ymd(2028, 3, 1), std::nullopt, kPrive, salaire);
        };
        const Population avant = rejouee(2029y, ymd(1965, 6, 15), carriere);
        const Population pop = rejouee(2030y, ymd(1965, 6, 15), carriere);
        MoisCivils suspendus;
        for (const ReductionCumulId r : pop.table<ReductionsCumul>().row_ids()) {
            if (pop.get<reductions_cumul::Year>()[r] == 2029y) {
                suspendus = pop.get<reductions_cumul::MoisSuspendus>()[r];
            }
        }
        CHECK(suspendus.contient(May));
        // Entière, alors que sa pension publique et 70 % de son salaire ne lui en laisseraient qu'une
        // partie.
        const Cents publique = mensuel(avant, p, p, Regime::Sre);
        const Cents pleine = entiere_en_2029(avant);
        CHECK(salaire_retenu(salaire) + pleine < plafond);
        CHECK(publique + salaire_retenu(salaire) + pleine > plafond);
        CHECK(proches(a_l_effet(pop), pleine, 1));
        // Mari mort en décembre 2028 : au 1/1/2029, la suspension se lit dans les lignes de 2028.
        jour_du_deces = ymd(2028, 12, 10);
        const Population en_decembre = rejouee(2030y, ymd(1965, 6, 15), carriere);
        CHECK(proches(a_l_effet(en_decembre), pleine, 1));
    }
}

TEST_CASE("ressources simulées : réversion publique suspendue, puis reprise",
          "[fast][legislation][fonction_publique][reversion]") {
    // Veuves de 57 ans, agentes en activité à 16 000 € : leur pension publique reste à demander, la
    // réversion du régime général est révisable. Remises en couple le 10/7/2019 avec une
    // personne sans ressources ; la réversion publique est suspendue. La première se sépare
    // le 15/6/2022, la deuxième le 15/12/2022, la troisième le 15/1/2023.
    Population pop{2020y};
    std::vector<std::pair<PersonId, PersonId>> couples;
    std::vector<UnionId> unions;
    for (int i = 0; i < 3; ++i) {
        const PersonId mari = mari_polypensionne(pop);
        const PersonId veuve = add_person(pop, add_household(pop), ymd(1962, 3, 20));
        add_episode(pop, veuve, ymd(1995, 1, 1), std::nullopt, EpisodeState::EmploymentFpSedentaire, Cents{1'600'000});
        veuvage(pop, veuve, mari, ymd(1985, 6, 1));
        const PersonId autre = add_person(pop, add_household(pop), ymd(1970, 3, 20), std::nullopt, Sex::Male);
        unions.push_back(add_union(pop, veuve, autre, ymd(2019, 7, 10), std::nullopt, UnionEndReason::Ongoing));
        couples.emplace_back(veuve, mari);
    }
    pop = rejouer(std::move(pop));
    const auto rg = [&](std::size_t i) { return mensuel(pop, couples[i].first, couples[i].second, Regime::Rg); };
    const auto publique = [&](std::size_t i) { return mensuel(pop, couples[i].first, couples[i].second, Regime::Sre); };
    simuler(pop, 2021y);
    // Au plafond d'un ménage, sans réversion publique : entière.
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK(etat_rg(pop, couples[i].first) == Revisable);
        CHECK(publique(i) == Cents{0});
    }
    const auto separer = [&](std::size_t i, Date d) {
        pop.get_mut<unions::End>()[unions[i]] = d;
        pop.get_mut<unions::EndReason>()[unions[i]] = UnionEndReason::Separation;
        const PersonId b = pop.get<unions::PartnerB>()[unions[i]];
        pop.get_mut<persons::Household>()[b] = add_household(pop);
    };
    separer(0, ymd(2022, 6, 15));
    separer(1, ymd(2022, 12, 15));
    const Cents avant = rg(0);
    simuler(pop, 2022y);
    // Au 1/1/2023, plafond d'une personne seule. La réversion publique, reprise en juillet ou ce
    // jour même (les tables ne l'écrivent qu'au cycle suivant), compte pour les trois mois,
    // au niveau de 2022.
    CHECK(rg(0) < avant);
    CHECK(publique(0) > Cents{0});
    CHECK(publique(1) == Cents{0});
    CHECK(rg(1) == rg(0));
    CHECK(rg(2) > rg(0));
    const Cents reste = [&] {
        // SMIC de test de 2023 : 10,15 € × (1,015 × 1,007)³ = 10,84 € (test_hypotheses). Salaire
        // d'octobre à décembre 2022 : 92 jours sur 365, réduit de 30 %.
        const double salaire = 1'600'000.0 * etat().indices->salaire(2022y);
        const double trimestre = 1'084.0 * 520.0 - salaire * 92.0 / 365.0 * 0.7;
        return Cents{std::llround(trimestre / 3.0) - std::llround(static_cast<double>(publique(0).value()) / 1.015)};
    }();
    INFO("reste " << reste.value() << ", servie " << rg(0).value() << ", publique " << publique(0).value());
    CHECK(reste > Cents{0});
    CHECK(proches(rg(0), reste, 3));
    // Un an plus tard, les deux comptent encore de même.
    simuler(pop, 2023y);
    CHECK(publique(1) > Cents{0});
    CHECK(rg(1) == rg(0));
}
