// Droits en cumul intégral, nouvelle pension et sa réversion, dans la simulation (J4 bis, tâche 7) :
// dates de l'emploi et des effets, tables DroitsCumul et Pensions, réversion, audit, invariants. La
// règle de calcul est testée dans test_nouvelle_pension.cpp ; ses cas types S1 et S3
// (docs/sources-J4bis.md, § 9) repassent ici, des épisodes jusqu'aux pensions.

#include "support/engine_support.hpp"
#include "support/essai_naif.hpp"
#include "support/person_trajectory.hpp"
#include "support/population_gen.hpp"

#include "microsim/calendar.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/baremes_transitions.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/nouvelle_pension.hpp"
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
#include <filesystem>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <ostream>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;
using legislation::AuditFinding;
using legislation::AuditKind;
using legislation::EffetsNouvellePension;
using legislation::EmploiDeCumul;

constexpr rng::Seed kSeed{20'207};
constexpr PersonId kP{0};
constexpr PersonId kVeuve{1};
constexpr auto kPrive = EpisodeState::EmploymentPrivate;
constexpr auto kRetraite = EpisodeState::Retirement;

constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }
constexpr Cents euros(std::int64_t e, std::int64_t centimes = 0) { return Cents{e * 100 + centimes}; }

// --- Dates : un épisode par ligne, sans population valide -------------------------------------

struct Episode {
    Date debut;
    std::optional<Date> fin;
    EpisodeState etat = kPrive;
};

std::optional<EmploiDeCumul> emploi(std::initializer_list<Episode> episodes, Date depart, Date ouverture) {
    Population pop{2030y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1957, 1, 1));
    std::vector<EpisodeId> eps;
    for (const Episode& e : episodes) {
        eps.push_back(add_episode(pop, p, e.debut, e.fin, e.etat, Cents{0}));
    }
    const EpisodeColumns ep{pop.get<episodes::Start>(), pop.get<episodes::End>(), pop.get<episodes::State>(),
                            pop.get<episodes::Wage>(), pop.get<episodes::Quotite>()};
    return legislation::emploi_de_cumul(ep, eps, depart, ouverture);
}

// --- Barèmes ----------------------------------------------------------------------------------

/// Remplace les lignes de `serie` dont la date est dans [de, a] par celles de `publiee`.
template <class T, class Cle>
void remplacer(std::vector<T>& serie, const std::vector<T>& publiee, Cle cle, Year de, Year a) {
    const auto dedans = [&](const T& x) { return cle(x) >= de && cle(x) <= a; };
    std::erase_if(serie, dedans);
    std::ranges::copy_if(publiee, std::back_inserter(serie), dedans);
    std::ranges::sort(serie, {}, cle);
}

/// Législation de référence des tests, avec les barèmes publiés des années 2023 à 2026 : ceux des
/// cas types. Les autres années restent projetées ; les salaires de référence aussi. La valeur de
/// service publiée change au 1er novembre : l'année t lit celle du 1er janvier.
const legislation::ContexteRg& legislation_publiee() {
    static const legislation::CatalaBackend backend = [] {
        const std::filesystem::path params{MICROSIM_PARAMS_DIR};
        auto publies = legislation::charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
        REQUIRE(publies.has_value());
        const auto carrieres_longues = legislation::charger_carrieres_longues(
            params / "carriere_longue.csv", params / "duree_requise_avant_2023.csv");
        REQUIRE(carrieres_longues.has_value());
        legislation::brancher_carrieres_longues(*publies, *carrieres_longues);
        const auto cumul = legislation::charger_cumul(params / "cumul_emploi_retraite.csv");
        REQUIRE(cumul.has_value());
        publies->cumul = *cumul;
        const auto progressive = legislation::charger_progressive(params / "retraite_progressive.csv");
        REQUIRE(progressive.has_value());
        publies->progressive = *progressive;
        auto b = legislation::baremes_depuis_hypotheses(*publies, *reference_legislation().indices, 1901y, 2100y);
        REQUIRE(b.has_value());
        const auto annee = [](const auto& x) { return x.annee; };
        const auto effet = [](const auto& x) { return year_of(x.effet); };
        remplacer(b->annuel, publies->annuel, annee, 2023y, 2026y);
        remplacer(b->coefficients, publies->coefficients, [](const auto& x) { return year_of(x.effet_debut); }, 2026y, 2026y);
        remplacer(b->agirc_arrco_valeur_achat, publies->agirc_arrco_valeur_achat, effet, 2023y, 2026y);
        remplacer(b->agirc_arrco_valeur_service, publies->agirc_arrco_valeur_service, effet, 2021y, 2026y);
        return legislation::CatalaBackend{*std::move(b)};
    }();
    static const legislation::ContexteRg ctx{legislation::LegislationBackendRef{backend}, reference_legislation().indices,
                                             test_parts_fp()};
    return ctx;
}

// --- Populations ------------------------------------------------------------------------------

/// Emploi d'un retraité, payé `annuel` par an en euros courants de l'année où il commence.
struct Emploi {
    Date de;
    std::optional<Date> a;
    Cents annuel;
};

struct Retraite {
    Date naissance = ymd(1959, 2, 10);
    Date debut = ymd(1978, 1, 1);
    Date depart = ymd(2022, 11, 1);
    std::vector<Emploi> emplois{};
    std::optional<Date> deces = std::nullopt;
    EpisodeState carriere = kPrive;
    Cents salaire{2'400'000};  ///< annuel, de la carrière, en euros de référence
};

/// Salaire en euros de référence qui en donne `annuel` l'année `y`.
Cents salaire_de_reference(Cents annuel, Year y) {
    return Cents{std::llround(static_cast<double>(annuel.value()) / reference_legislation().indices->salaire(y))};
}

/// Carrière à salaire constant, départ, puis les emplois, et la retraite entre eux.
PersonId ajouter(Population& pop, const Retraite& r) {
    const PersonId p = add_person(pop, add_household(pop), r.naissance, r.deces, Sex::Male);
    add_episode(pop, p, r.debut, r.depart, r.carriere, r.salaire);
    std::optional<Date> libre = r.depart;  // début de la retraite en cours
    for (const Emploi& e : r.emplois) {
        if (*libre < e.de) {
            add_episode(pop, p, *libre, e.de, kRetraite, Cents{0});
        }
        add_episode(pop, p, e.de, e.a, kPrive, salaire_de_reference(e.annuel, year_of(e.de)));
        libre = e.a;
        if (!libre) {
            return p;
        }
    }
    if (!r.deces || *libre < *r.deces) {
        add_episode(pop, p, *libre, r.deces, kRetraite, Cents{0});
    }
    return p;
}

Population rejouer(Population pop, const legislation::ContexteRg& ctx = reference_legislation()) {
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, ctx, DepartureParams{}, kSeed, rng::Replication{0});
    REQUIRE(r.has_value());
    return std::move(*r);
}

Population rejouer(const Retraite& r, Year t0, const legislation::ContexteRg& ctx = reference_legislation()) {
    Population pop{t0};
    ajouter(pop, r);
    return rejouer(std::move(pop), ctx);
}

/// Le même, marié en 1990 à une femme née le 1/1/1966, sans ressources.
Population rejouer_couple(const Retraite& r, Year t0, const legislation::ContexteRg& ctx = reference_legislation()) {
    Population pop{t0};
    const PersonId p = ajouter(pop, r);
    const PersonId veuve = add_person(pop, add_household(pop), ymd(1966, 1, 1));
    add_union(pop, p, veuve, ymd(1990, 6, 1), r.deces, r.deces ? UnionEndReason::Widowhood : UnionEndReason::Ongoing,
              ymd(1990, 6, 1));
    return rejouer(std::move(pop), ctx);
}

void controler(const Population& pop, const legislation::ContexteRg& ctx = reference_legislation()) {
    CHECK(describe(validate(pop)) == describe({}));
    CHECK(describe(validate_droits(pop)) == describe({}));
    CHECK(legislation::audit_legislation(pop, ctx).empty());
}

struct Droits {
    Date debut;
    Cents salaire;
    Trimestres trimestres;
    Jours jours;
    CentiPoints points;
};

std::vector<Droits> droits(const Population& pop, PersonId p = kP) {
    namespace dc = droits_cumul;
    std::vector<Droits> out;
    for (const DroitsCumulId r : pop.table<DroitsCumul>().row_ids()) {
        if (pop.get<dc::Person>()[r] == p) {
            CHECK(pop.get<dc::Year>()[r] == year_of(pop.get<dc::Debut>()[r]));
            out.push_back({pop.get<dc::Debut>()[r], pop.get<dc::SalairePorteAuCompte>()[r],
                           pop.get<dc::TrimestresCotises>()[r], pop.get<dc::Jours>()[r], pop.get<dc::Points>()[r]});
        }
    }
    return out;
}

std::vector<Date> debuts(const Population& pop) {
    std::vector<Date> out;
    for (const Droits& d : droits(pop)) {
        out.push_back(d.debut);
    }
    return out;
}

std::optional<PensionId> pension(const Population& pop, PersonId p, Regime regime, PensionKind kind) {
    std::optional<PensionId> out;
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Person>()[r] == p && pop.get<pensions::Regime>()[r] == regime &&
            pop.get<pensions::Kind>()[r] == kind) {
            CHECK_FALSE(out.has_value());
            out = r;
        }
    }
    return out;
}

struct Effet {
    Date date;
    Cents montant;  ///< à la date d'effet

    friend bool operator==(const Effet&, const Effet&) = default;
    friend std::ostream& operator<<(std::ostream& os, const Effet& x) {
        return os << x.montant.value() << " centimes au " << year_month_day{x.date};
    }
};

std::optional<Effet> effet(const Population& pop, PersonId p, Regime regime, PensionKind kind) {
    const std::optional<PensionId> r = pension(pop, p, regime, kind);
    return r ? std::optional{Effet{pop.get<pensions::Start>()[*r], pop.get<pensions::AmountAtStart>()[*r]}}
             : std::nullopt;
}

std::optional<Date> date_effet(const Population& pop, Regime regime) {
    const auto e = effet(pop, kP, regime, PensionKind::NouvellePension);
    return e ? std::optional{e->date} : std::nullopt;
}

/// Tout ce qui ne doit pas dépendre d'un emploi de retraité : droits et premières pensions.
PersonRecord premiere_retraite(const Population& pop) {
    PersonRecord r = person_records(pop).at(kP.value());
    r.episodes.clear();
    r.reductions_cumul.clear();
    r.droits_cumul.clear();
    std::erase_if(r.pensions, [](const auto& x) { return is_nouvelle(std::get<1>(x)); });
    return r;
}

/// Cas type S1. Départ deux mois plus tôt, pour qu'un épisode de retraite précède l'emploi : sans
/// effet sur la nouvelle pension. 2026 : 15 000 € en 181 jours.
Retraite s1() {
    return {.emplois = {{ymd(2023, 1, 1), ymd(2024, 1, 1), euros(30'000)},
                        {ymd(2024, 1, 1), ymd(2025, 1, 1), euros(30'000)},
                        {ymd(2025, 1, 1), ymd(2026, 1, 1), euros(30'000)},
                        {ymd(2026, 1, 1), ymd(2026, 7, 1), Cents{1'500'000 * 365 / 181}}}};
}

/// Cas type S3 : 12 500 € en 2026 jusqu'au décès, dont 8 333,33 € jusqu'au 31 mars.
Retraite s3(Date deces = ymd(2026, 5, 15), std::optional<Date> fin_emploi = std::nullopt) {
    Retraite r = s1();
    const Date fin = fin_emploi.value_or(deces);
    r.emplois.back() = {ymd(2026, 1, 1), ymd(2026, 4, 1), Cents{833'333 * 365 / 90}};
    r.emplois.push_back({ymd(2026, 4, 1), fin, Cents{416'667 * 365 / (fin - ymd(2026, 4, 1)).count()}});
    r.deces = deces;
    return r;
}

}  // namespace

// --- Dates ------------------------------------------------------------------------------------

TEST_CASE("nouvelle pension : dates d'application, celles du fichier de paramètres",
          "[fast][legislation][seconde_pension]") {
    const auto cumul =
        legislation::charger_cumul(std::filesystem::path{MICROSIM_PARAMS_DIR} / "cumul_emploi_retraite.csv");
    REQUIRE(cumul.has_value());
    CHECK(cumul->droits_nouveaux_debut == legislation::kOuvertureDroitsCumul);
    CHECK(cumul->seconde_pension_debut == legislation::kPremiereNouvellePensionRg);
}

TEST_CASE("nouvelle pension : l'emploi qui donne des droits", "[fast][legislation][seconde_pension]") {
    const Date depart = ymd(2022, 3, 1);
    const Date ouverture = ymd(2024, 9, 1);
    using E = EmploiDeCumul;
    const Episode avant{ymd(1980, 1, 1), depart};
    // En cours à l'ouverture : droits à partir d'elle, jusqu'à sa fin.
    CHECK(emploi({avant, {ymd(2023, 2, 1), ymd(2025, 5, 4)}}, depart, ouverture) == E{ouverture, ymd(2025, 5, 4)});
    CHECK(emploi({avant, {ymd(2023, 2, 1), std::nullopt}}, depart, ouverture) == E{ouverture, std::nullopt});
    // Commencé après elle : dès son premier jour.
    CHECK(emploi({avant, {ymd(2025, 2, 10), std::nullopt}}, depart, ouverture) == E{ymd(2025, 2, 10), std::nullopt});
    // Fini avant l'ouverture, ou la veille : c'est le suivant.
    CHECK(emploi({avant, {ymd(2023, 2, 1), ouverture}, {ymd(2025, 2, 1), ymd(2025, 3, 1)}}, depart, ouverture) ==
          E{ymd(2025, 2, 1), ymd(2025, 3, 1)});
    CHECK_FALSE(emploi({avant, {ymd(2023, 2, 1), ouverture}}, depart, ouverture).has_value());
    // Fini le lendemain : un jour de droits, et rien pour le suivant.
    CHECK(emploi({avant, {ymd(2023, 2, 1), ymd(2024, 9, 2)}, {ymd(2025, 2, 1), std::nullopt}}, depart, ouverture) ==
          E{ouverture, ymd(2024, 9, 2)});
    // Deux emplois qui se suivent n'en font qu'un, même si le premier finit le jour de l'ouverture.
    CHECK(emploi({avant, {ymd(2023, 2, 1), ouverture}, {ouverture, ymd(2025, 1, 1)}}, depart, ouverture) ==
          E{ouverture, ymd(2025, 1, 1)});
    CHECK(emploi({avant, {ymd(2025, 2, 1), ymd(2025, 6, 1)}, {ymd(2025, 6, 1), std::nullopt}}, depart, ouverture) ==
          E{ymd(2025, 2, 1), std::nullopt});
    // Un jour de retraite les sépare.
    CHECK(emploi({avant, {ymd(2025, 2, 1), ymd(2025, 6, 1)}, {ymd(2025, 6, 1), ymd(2025, 6, 2), kRetraite},
                  {ymd(2025, 6, 2), std::nullopt}}, depart, ouverture) == E{ymd(2025, 2, 1), ymd(2025, 6, 1)});
    // L'emploi d'avant le départ ne compte jamais, même encore en cours à l'ouverture.
    CHECK_FALSE(emploi({avant}, depart, ymd(2021, 1, 1)).has_value());
    // Une fois des droits acquis, leur premier jour redonne le même emploi.
    CHECK(emploi({avant, {ymd(2023, 2, 1), ymd(2024, 8, 1)}, {ymd(2024, 8, 20), ymd(2025, 6, 1)},
                  {ymd(2026, 1, 1), std::nullopt}}, depart, ouverture) == E{ouverture, ymd(2025, 6, 1)});
}

TEST_CASE("nouvelle pension : dates d'effet", "[fast][legislation][seconde_pension]") {
    const auto effets = [](std::optional<Date> fin, std::optional<Date> deces = std::nullopt) {
        return legislation::effets_nouvelle_pension({ymd(2023, 1, 1), fin}, deces);
    };
    const auto deux = [](Date x) { return EffetsNouvellePension{x, x}; };
    CHECK(effets(std::nullopt) == EffetsNouvellePension{});
    // `fin` : le lendemain du dernier jour de l'emploi.
    CHECK(effets(ymd(2026, 7, 1)) == deux(ymd(2026, 7, 1)));
    CHECK(effets(ymd(2026, 7, 2)) == deux(ymd(2026, 8, 1)));
    CHECK(effets(ymd(2026, 12, 15)) == deux(ymd(2027, 1, 1)));
    // Pas avant septembre 2023 au régime général, ni avant 2024 à l'Agirc-Arrco.
    CHECK(effets(ymd(2023, 2, 1)) == EffetsNouvellePension{ymd(2023, 9, 1), ymd(2024, 1, 1)});
    CHECK(effets(ymd(2023, 9, 2)) == EffetsNouvellePension{ymd(2023, 10, 1), ymd(2024, 1, 1)});
    // Il faut vivre au-delà du jour de l'effet.
    CHECK(effets(ymd(2026, 6, 10), ymd(2026, 7, 2)) == deux(ymd(2026, 7, 1)));
    CHECK(effets(ymd(2026, 6, 10), ymd(2026, 7, 1)) == EffetsNouvellePension{});
    CHECK(effets(ymd(2023, 2, 1), ymd(2023, 11, 3)) == EffetsNouvellePension{ymd(2023, 9, 1), std::nullopt});

    const auto fictif = [](Date deces) {
        return legislation::effet_apres_deces(deces, legislation::kPremiereNouvellePensionRg);
    };
    CHECK(fictif(ymd(2026, 5, 15)) == ymd(2026, 6, 1));
    CHECK(fictif(ymd(2026, 5, 1)) == ymd(2026, 6, 1));
    CHECK(fictif(ymd(2026, 12, 31)) == ymd(2027, 1, 1));
    CHECK(fictif(ymd(2023, 8, 1)) == ymd(2023, 9, 1));
    CHECK_FALSE(fictif(ymd(2023, 7, 31)).has_value());
}

TEST_CASE("nouvelle pension : jours en trentièmes de mois", "[fast][legislation][seconde_pension]") {
    const auto jours = [](Date a, Date b) { return legislation::trentiemes({a, b}); };
    CHECK(jours(ymd(2024, 1, 1), ymd(2025, 1, 1)) == Jours{360});
    CHECK(jours(ymd(2026, 1, 1), ymd(2026, 4, 1)) == Jours{90});
    CHECK(jours(ymd(2026, 2, 1), ymd(2026, 3, 1)) == Jours{30});
    CHECK(jours(ymd(2026, 2, 1), ymd(2026, 2, 28)) == Jours{27});
    CHECK(jours(ymd(2026, 1, 1), ymd(2026, 1, 31)) == Jours{30});
    CHECK(jours(ymd(2026, 5, 10), ymd(2026, 6, 4)) == Jours{24});
    CHECK(jours(ymd(2026, 9, 1), ymd(2027, 1, 1)) == Jours{120});
    CHECK(jours(ymd(2026, 9, 1), ymd(2026, 9, 1)) == Jours{0});
}

// --- Cas types ----------------------------------------------------------------------------------

TEST_CASE("nouvelle pension simulée, S1 : des épisodes aux deux pensions", "[fast][legislation][seconde_pension]") {
    const legislation::ContexteRg& ctx = legislation_publiee();
    const Population pop = rejouer(s1(), 2030y, ctx);
    controler(pop, ctx);
    const std::vector<Droits> d = droits(pop);
    REQUIRE(d.size() == 4);
    const std::array<Cents, 4> salaires{euros(30'000), euros(30'000), euros(30'000), euros(15'000)};
    const std::array<int, 4> points{9'911, 9'474, 9'214, 4'607};
    for (std::size_t k = 0; k < 4; ++k) {
        INFO("année " << 2023 + k);
        CHECK(d[k].debut == ymd(2023 + static_cast<int>(k), 1, 1));
        CHECK(std::abs((d[k].salaire - salaires[k]).value()) <= 2);  // salaire de référence arrondi au centime
        // 2026 : compte arrêté au 30 juin, deux trimestres au plus.
        CHECK(d[k].trimestres == Trimestres{k < 3 ? 4 : 2});
        CHECK(d[k].jours == Jours{k < 3 ? 360 : 180});
        CHECK(d[k].points.value() == points[k]);
    }
    // 14 trimestres : 31 071,43 × 50 % × 14/167 / 12 ; 332,06 points × 1,4386 / 12.
    CHECK(effet(pop, kP, Regime::Rg, PensionKind::NouvellePension) == Effet{ymd(2026, 7, 1), euros(108, 53)});
    CHECK(effet(pop, kP, Regime::AgircArrco, PensionKind::NouvellePension) == Effet{ymd(2026, 7, 1), euros(39, 81)});
    const PensionId rg = *pension(pop, kP, Regime::Rg, PensionKind::NouvellePension);
    CHECK(pop.get<pensions::MonthlyAmount>()[rg] > euros(108, 53));  // revalorisée trois fois
    CHECK(pop.get<pensions::Origin>()[rg] == kP);
    CHECK(pop.get<pensions::Points>()[*pension(pop, kP, Regime::AgircArrco, PensionKind::NouvellePension)].value() ==
          33'206);
    // Aucune retenue pendant l'emploi, et rien de la première retraite ne change.
    for (const ReductionCumulId r : pop.table<ReductionsCumul>().row_ids()) {
        CHECK(pop.get<reductions_cumul::ReductionBase>()[r] == Cents{0});
    }
    Retraite sans = s1();
    sans.emplois.clear();
    CHECK(premiere_retraite(pop) == premiere_retraite(rejouer(sans, 2030y, ctx)));

    // Trois enfants : première pension majorée au besoin, la nouvelle jamais.
    Population famille{2030y};
    const PersonId p = ajouter(famille, s1());
    for (int k = 0; k < 3; ++k) {
        add_filiation(famille, p, add_person(famille, add_household(famille), ymd(1988 + k, 1, 1)));
    }
    famille = rejouer(std::move(famille), ctx);
    controler(famille, ctx);
    CHECK(effet(famille, kP, Regime::Rg, PensionKind::NouvellePension)->montant == euros(108, 53));
    CHECK(effet(famille, kP, Regime::AgircArrco, PensionKind::NouvellePension)->montant == euros(39, 81));

    // 60 000 € en 2024 : tranche 1 seule, limitée au plafond de 46 368 €.
    Retraite aise = s1();
    aise.emplois[1].annuel = euros(60'000);
    CHECK(droits(rejouer(aise, 2030y, ctx)).at(1).points.value() == 14'643);
}

TEST_CASE("nouvelle pension simulée : une seule, et plus aucun droit ensuite", "[fast][legislation][seconde_pension]") {
    const legislation::ContexteRg& ctx = legislation_publiee();
    Retraite r = s1();
    r.emplois.push_back({ymd(2026, 7, 2), ymd(2027, 3, 1), euros(30'000)});
    r.emplois.push_back({ymd(2028, 1, 1), std::nullopt, euros(30'000)});
    const Population pop = rejouer(r, 2030y, ctx);
    controler(pop, ctx);
    CHECK(debuts(pop) == std::vector{ymd(2023, 1, 1), ymd(2024, 1, 1), ymd(2025, 1, 1), ymd(2026, 1, 1)});
    CHECK(effet(pop, kP, Regime::Rg, PensionKind::NouvellePension) == Effet{ymd(2026, 7, 1), euros(108, 53)});
    CHECK(effet(pop, kP, Regime::AgircArrco, PensionKind::NouvellePension) == Effet{ymd(2026, 7, 1), euros(39, 81)});
    CHECK(pop.size<ReductionsCumul>() == 7);  // 2023 à 2029 : il travaille chaque année

    // Sans un jour d'arrêt, le même emploi continue : pas de pension au 1/7/2026.
    r = s1();
    r.emplois.push_back({ymd(2026, 7, 1), ymd(2027, 3, 1), euros(30'000)});
    const Population suite = rejouer(r, 2030y, ctx);
    controler(suite, ctx);
    CHECK(debuts(suite).back() == ymd(2027, 1, 1));
    CHECK(date_effet(suite, Regime::Rg) == ymd(2027, 3, 1));
    CHECK(date_effet(suite, Regime::AgircArrco) == ymd(2027, 3, 1));
}

TEST_CASE("nouvelle pension simulée : cumul intégral atteint en cours d'emploi et d'année",
          "[fast][legislation][seconde_pension]") {
    // Né le 12/8/1957, départ à 62 ans sans la durée : le cumul intégral vient à 67 ans, le 1/9/2024.
    // Un premier emploi, fini avant, ne donne rien ; le deuxième compte à partir du 1/9/2024.
    const Retraite r{.naissance = ymd(1957, 8, 12),
                     .debut = ymd(1990, 1, 1),
                     .depart = ymd(2019, 9, 1),
                     .emplois = {{ymd(2023, 2, 1), ymd(2023, 12, 1), euros(24'000)},
                                 {ymd(2024, 3, 1), ymd(2025, 12, 11), euros(24'000)},
                                 {ymd(2026, 3, 1), ymd(2026, 12, 1), euros(24'000)}}};
    const Population pop = rejouer(r, 2028y);
    controler(pop);
    const std::vector<Droits> d = droits(pop);
    REQUIRE(d.size() == 2);
    CHECK(d[0].debut == ymd(2024, 9, 1));
    CHECK(d[0].jours == Jours{120});
    // Du 1er septembre au 31 décembre 2024 : 122 jours sur 366.
    CHECK(std::abs((d[0].salaire - euros(8'000)).value()) <= 2);
    // 2025 : compte arrêté au 1/10 (effet le 1/1/2026 : au 31/12) ; tout l'emploi, donc.
    CHECK(d[1].debut == ymd(2025, 1, 1));
    CHECK(d[1].jours == Jours{340});
    CHECK(date_effet(pop, Regime::Rg) == ymd(2026, 1, 1));
    // Encore plafonné de mars à août 2024 : sa ligne de cumul porte le revenu de tout l'emploi.
    CHECK(pop.size<ReductionsCumul>() == 4);
}

TEST_CASE("nouvelle pension simulée : l'effet arrête le compte, pas les points",
          "[fast][legislation][seconde_pension]") {
    const legislation::ContexteRg& ctx = legislation_publiee();
    // Emploi du 1/1/2025 au 10/8/2026 : effet le 1/9/2026, compte arrêté au 30/6.
    Retraite r;
    r.emplois = {{ymd(2025, 1, 1), ymd(2026, 1, 1), euros(36'500)}, {ymd(2026, 1, 1), ymd(2026, 8, 11), euros(36'500)}};
    const Population pop = rejouer(r, 2028y, ctx);
    controler(pop, ctx);
    const std::vector<Droits> d = droits(pop);
    REQUIRE(d.size() == 2);
    CHECK(d[1].jours == Jours{180});
    CHECK(std::abs((d[1].salaire - euros(18'100)).value()) <= 2);  // 181 jours à 100 €
    // 222 jours : 22 200 × 6,20 % / 20,1877 = 68,18 points.
    CHECK(d[1].points.value() == 6'818);
    CHECK(date_effet(pop, Regime::Rg) == ymd(2026, 9, 1));
}

TEST_CASE("nouvelle pension simulée : emplois commencés ou finis avant l'ouverture des droits",
          "[fast][legislation][seconde_pension]") {
    // Cumul intégral dès le départ, le 1/3/2021. Rien avant le 1er janvier 2023.
    Retraite r{.depart = ymd(2021, 3, 1)};
    SECTION("commencé avant 2023") {
        r.emplois = {{ymd(2021, 6, 1), ymd(2024, 3, 16), euros(24'000)}};
        const Population pop = rejouer(r, 2026y);
        controler(pop);
        CHECK(debuts(pop) == std::vector{ymd(2023, 1, 1), ymd(2024, 1, 1)});
        CHECK(date_effet(pop, Regime::Rg) == ymd(2024, 4, 1));
        CHECK(date_effet(pop, Regime::AgircArrco) == ymd(2024, 4, 1));
    }
    SECTION("fini avant 2023 : le suivant compte") {
        r.emplois = {{ymd(2021, 6, 1), ymd(2023, 1, 1), euros(24'000)}, {ymd(2024, 2, 1), ymd(2024, 8, 1), euros(24'000)}};
        const Population pop = rejouer(r, 2026y);
        controler(pop);
        CHECK(debuts(pop) == std::vector{ymd(2024, 2, 1)});
        CHECK(date_effet(pop, Regime::Rg) == ymd(2024, 8, 1));
    }
    SECTION("fini en 2023, avant les premières nouvelles pensions") {
        r.emplois = {{ymd(2022, 6, 1), ymd(2023, 5, 1), euros(24'000)}};
        const Population pop = rejouer(r, 2026y);
        controler(pop);
        const std::vector<Droits> d = droits(pop);
        REQUIRE(d.size() == 1);
        CHECK(d[0].jours == Jours{120});
        CHECK(date_effet(pop, Regime::Rg) == ymd(2023, 9, 1));
        CHECK(date_effet(pop, Regime::AgircArrco) == ymd(2024, 1, 1));
    }
}

TEST_CASE("nouvelle pension simulée : emploi trop court pour un trimestre", "[fast][legislation][seconde_pension]") {
    // 500 € : aucun trimestre, donc aucune pension du régime général ; des points, donc l'autre. C'est
    // quand même le premier emploi : le suivant ne donne rien.
    Retraite r;
    r.emplois = {{ymd(2025, 2, 1), ymd(2025, 3, 1), Cents{50'000 * 365 / 28}}, {ymd(2025, 6, 1), std::nullopt, euros(24'000)}};
    const Population pop = rejouer(r, 2028y);
    controler(pop);
    const std::vector<Droits> d = droits(pop);
    REQUIRE(d.size() == 1);
    CHECK(d[0].trimestres == Trimestres{0});
    CHECK_FALSE(pension(pop, kP, Regime::Rg, PensionKind::NouvellePension).has_value());
    CHECK(date_effet(pop, Regime::AgircArrco) == ymd(2025, 3, 1));
}

TEST_CASE("nouvelle pension simulée : première retraite après 2027, et fonctionnaire",
          "[fast][legislation][seconde_pension]") {
    // S2 bis : 67 ans le 10/2/2027, départ le 1/3/2027 sans la durée, donc en cumul intégral. Emploi du
    // 1/4/2027 au 30/6/2028 : 6 trimestres, même si le premier départ a validé un trimestre en 2027.
    // Fonctionnaire : aucune pension du régime général avant celle-ci, la même que pour un salarié.
    const EpisodeState carriere = GENERATE(kPrive, EpisodeState::EmploymentFpSedentaire);
    Retraite r{.naissance = ymd(1960, 2, 10), .debut = ymd(1995, 1, 1), .depart = ymd(2027, 3, 1), .carriere = carriere};
    r.emplois = {{ymd(2027, 4, 1), ymd(2028, 1, 1), euros(30'000)}, {ymd(2028, 1, 1), ymd(2028, 7, 1), euros(30'000)}};
    const Population pop = rejouer(r, 2030y);
    controler(pop);
    const std::vector<Droits> d = droits(pop);
    REQUIRE(d.size() == 2);
    CHECK(d[0].debut == ymd(2027, 4, 1));
    CHECK(d[0].jours == Jours{270});
    const std::optional<Effet> e = effet(pop, kP, Regime::Rg, PensionKind::NouvellePension);
    REQUIRE(e.has_value());
    CHECK(e->date == ymd(2028, 7, 1));
    // Salaires revalorisés au 1/7/2028 sur 15 mois, 50 %, 6 trimestres sur 167 ; aucun plafond.
    const legislation::ContexteRg& ctx = reference_legislation();
    const double c2027 = std::round(1000.0 * ctx.indices->prix(2027y) / ctx.indices->prix(2026y)) / 1000.0;
    const double base = (static_cast<double>(d[0].salaire.value()) * c2027 + static_cast<double>(d[1].salaire.value())) / 15.0;
    CHECK(std::abs(static_cast<double>(e->montant.value()) - base * 0.5 * 6.0 / 167.0) < 1.0);
    CHECK(pension(pop, kP, Regime::Rg, PensionKind::DroitPropre).has_value() == (carriere == kPrive));
}

TEST_CASE("nouvelle pension simulée : quatre trimestres au plus l'année de la première",
          "[fast][legislation][seconde_pension]") {
    // Départ le 1/7/2025, avec deux trimestres de 2025. L'emploi en vaut quatre, puis deux en 2026 : la
    // nouvelle pension en retient deux en 2025, qu'elle prenne effet cette année-là ou la suivante.
    // Au 1/1/2026, il ne travaille plus l'année de l'effet : son compte est lu quand même.
    const auto [fin, trimestres] =
        GENERATE(std::pair{ymd(2025, 12, 1), 2}, std::pair{ymd(2026, 1, 1), 2}, std::pair{ymd(2026, 7, 1), 4});
    Retraite r{.depart = ymd(2025, 7, 1)};
    r.emplois = {{ymd(2025, 8, 1), fin, euros(36'000)}};
    const legislation::ContexteRg& ctx = legislation_publiee();
    const Population pop = rejouer(r, 2028y, ctx);
    controler(pop, ctx);
    const std::vector<Droits> d = droits(pop);
    REQUIRE(d.front().trimestres >= Trimestres{3});
    double salaires = 0.0;
    int jours = 0;
    for (const Droits& x : d) {
        salaires += static_cast<double>(x.salaire.value());
        jours += static_cast<int>(x.jours.value());
    }
    const std::optional<Effet> e = effet(pop, kP, Regime::Rg, PensionKind::NouvellePension);
    REQUIRE(e.has_value());
    CHECK(e->date == fin);
    // Moyenne mensuelle × 50 % × trimestres / 167 ; l'année de 2025 revalorisée de moins de 2 % en 2026.
    const double attendu = salaires * 30.0 / jours * 0.5 * trimestres / 167.0;
    CHECK(static_cast<double>(e->montant.value()) >= attendu - 1.0);
    CHECK(static_cast<double>(e->montant.value()) <= attendu * 1.02 + 1.0);
}

// --- Décès et réversion ---------------------------------------------------------------------------

TEST_CASE("réversion de la nouvelle pension simulée, S3 : décès pendant l'emploi", "[fast][legislation][seconde_pension][reversion]") {
    const legislation::ContexteRg& ctx = legislation_publiee();
    // Le même s'il meurt après la fin de l'emploi, mais avant l'effet.
    const auto [deces, fin] = GENERATE(std::pair{ymd(2026, 5, 15), ymd(2026, 5, 15)},
                                       std::pair{ymd(2026, 6, 20), ymd(2026, 6, 10)});
    const Population pop = rejouer_couple(s3(deces, fin), 2030y, ctx);
    controler(pop, ctx);
    const Date effet_attendu = first_of_month_plus(deces, months{1});
    const std::vector<Droits> d = droits(pop);
    REQUIRE(d.size() == 4);
    CHECK(d[3].jours == Jours{90});
    CHECK(std::abs((d[3].salaire - euros(8'333, 33)).value()) <= 2);
    CHECK(d[3].points.value() == 3'839);
    // Jamais servie au défunt.
    CHECK_FALSE(pension(pop, kP, Regime::Rg, PensionKind::NouvellePension).has_value());
    CHECK_FALSE(pension(pop, kP, Regime::AgircArrco, PensionKind::NouvellePension).has_value());
    // 54 % de 101,88 € ; ni minimum (72,57 €), ni majoration. 324,38 points, 60 % : 194,63.
    CHECK(effet(pop, kVeuve, Regime::Rg, PensionKind::ReversionNouvelle) == Effet{effet_attendu, euros(55, 2)});
    const std::optional<Effet> aa = effet(pop, kVeuve, Regime::AgircArrco, PensionKind::ReversionNouvelle);
    CHECK(aa == Effet{effet_attendu, euros(23, 33)});
    CHECK(pop.get<pensions::Points>()[*pension(pop, kVeuve, Regime::AgircArrco, PensionKind::ReversionNouvelle)].value() ==
          19'463);
    // La réversion de la première pension est celle qu'elle serait sans l'emploi.
    Retraite sans = s3(deces, fin);
    sans.emplois.clear();
    const Population temoin = rejouer_couple(sans, 2030y, ctx);
    for (const Regime regime : {Regime::Rg, Regime::AgircArrco}) {
        const std::optional<Effet> x = effet(pop, kVeuve, regime, PensionKind::Reversion);
        REQUIRE(x.has_value());
        CHECK(x == effet(temoin, kVeuve, regime, PensionKind::Reversion));
    }
}

TEST_CASE("réversion d'une nouvelle pension servie : aux montants du décès", "[fast][legislation][seconde_pension][reversion]") {
    const legislation::ContexteRg& ctx = legislation_publiee();
    // S1, puis décès le 5/3/2029, ou en décembre : effet le 1er janvier suivant.
    const Date deces = GENERATE(ymd(2029, 3, 5), ymd(2028, 12, 9));
    Retraite r = s1();
    r.deces = deces;
    const Population pop = rejouer_couple(r, 2032y, ctx);
    controler(pop, ctx);
    const PensionId servie = *pension(pop, kP, Regime::Rg, PensionKind::NouvellePension);
    const std::optional<Effet> x = effet(pop, kVeuve, Regime::Rg, PensionKind::ReversionNouvelle);
    REQUIRE(x.has_value());
    CHECK(x->date == first_of_month_plus(deces, months{1}));
    // 54 % de celle du défunt, figée à l'année du décès ; au 1er janvier 2029, revalorisée de 1,5 %.
    const double hausse = year_of(x->date) == year_of(deces) ? 1.0 : 1.015;
    const double part = 0.54 * hausse * static_cast<double>(pop.get<pensions::MonthlyAmount>()[servie].value());
    CHECK(std::abs(static_cast<double>(x->montant.value()) - part) <= 1.0);
    CHECK(pop.get<pensions::Points>()[*pension(pop, kVeuve, Regime::AgircArrco, PensionKind::ReversionNouvelle)].value() ==
          19'924);  // 60 % de 332,06
}

TEST_CASE("réversion de la nouvelle pension : décès en décembre, pas de revalorisation le mois suivant",
          "[fast][legislation][seconde_pension][reversion]") {
    // Décès en emploi le 10/12/2026 : pension liquidée fictivement au 1/1/2027, donc au niveau de 2027.
    // Compte arrêté au 30/9 : trois trimestres, neuf mois.
    Retraite r;
    r.deces = ymd(2026, 12, 10);
    r.emplois = {{ymd(2026, 1, 1), *r.deces, euros(30'000)}};
    const Population pop = rejouer_couple(r, 2030y);
    controler(pop);
    const std::vector<Droits> d = droits(pop);
    REQUIRE(d.size() == 1);
    CHECK(d[0].jours == Jours{270});
    const auto& indices = *reference_legislation().indices;
    const double c2026 = std::round(1000.0 * indices.prix(2026y) / indices.prix(2025y)) / 1000.0;
    REQUIRE(c2026 > 1.01);
    const std::optional<Effet> x = effet(pop, kVeuve, Regime::Rg, PensionKind::ReversionNouvelle);
    REQUIRE(x.has_value());
    CHECK(x->date == ymd(2027, 1, 1));
    const double attendu = static_cast<double>(d[0].salaire.value()) * c2026 / 9.0 * 0.5 * 3.0 / 167.0 * 0.54;
    CHECK(std::abs(static_cast<double>(x->montant.value()) - attendu) <= 1.0);
}

TEST_CASE("réversion de la nouvelle pension : hors de la majoration de 11,1 %",
          "[fast][legislation][seconde_pension][reversion]") {
    // Veuve de 76 ans, sans droit propre. Le plafond des pensions coupe la majoration de sa première
    // réversion : les autres comptent dans le total, celles de l'Agirc-Arrco aux montants de 2026
    // (R. 353-12), mais n'en prennent aucune part. Le total est donc le même que pour la veuve d'un
    // retraité sans emploi, au plafond aussi.
    const auto reversions = [](bool emploi) {
        Retraite r = s3();
        r.salaire = Cents{2'500'000};
        if (!emploi) {
            r.emplois.clear();
        } else {  // sans 2023 et 2024 : les autres réversions tiennent sous le plafond
            r.emplois.erase(r.emplois.begin(), r.emplois.begin() + 2);
        }
        Population pop{2027y};
        const PersonId p = ajouter(pop, r);
        const PersonId veuve = add_person(pop, add_household(pop), ymd(1950, 1, 1));
        add_union(pop, p, veuve, ymd(1990, 6, 1), r.deces, UnionEndReason::Widowhood, ymd(1990, 6, 1));
        pop = rejouer(std::move(pop));
        controler(pop);
        return pop;
    };
    const Population sans = reversions(false);
    const Population avec = reversions(true);
    const auto montants = [](const Population& pop, PensionKind kind) {
        const PensionId r = *pension(pop, kVeuve, Regime::Rg, kind);
        return std::pair{pop.get<pensions::BaseAmount>()[r], pop.get<pensions::MonthlyAmount>()[r]};
    };
    const auto [base_seule, seule] = montants(sans, PensionKind::Reversion);
    const auto [base, premiere] = montants(avec, PensionKind::Reversion);
    const auto [base_nouvelle, nouvelle] = montants(avec, PensionKind::ReversionNouvelle);
    const auto complementaire = [](const Population& pop, PensionKind kind) {
        return pop.get<pensions::AmountAtStart>()[*pension(pop, kVeuve, Regime::AgircArrco, kind)];
    };
    const Cents aa_seule = complementaire(sans, PensionKind::Reversion);
    const Cents aa = complementaire(avec, PensionKind::Reversion);
    const Cents aa_nouvelle = complementaire(avec, PensionKind::ReversionNouvelle);
    CHECK(aa == aa_seule);
    CHECK(aa_nouvelle > Cents{0});
    INFO("complémentaires " << aa_seule.value() << " et " << aa_nouvelle.value());
    INFO("seule " << base_seule.value() << " -> " << seule.value() << ", avec " << base.value() << " -> "
                  << premiere.value() << " et " << base_nouvelle.value() << " -> " << nouvelle.value());
    CHECK(base == base_seule);
    CHECK(nouvelle == base_nouvelle);
    // Majorée, mais de moins de 11,1 %, dans les deux cas.
    CHECK(seule > base);
    CHECK(seule * std::int64_t{1000} < base * std::int64_t{1111});
    CHECK(premiere > base);
    CHECK(std::abs((premiere + nouvelle + aa_nouvelle - seule).value()) <= 1);
}

TEST_CASE("réversion de la nouvelle pension : le dépassement se partage avec la première",
          "[fast][legislation][seconde_pension][reversion]") {
    // Deux réversions du même défunt : le dépassement se répartit selon leurs montants (circulaire CNAV
    // n° 2006-37, § 34). La veuve, 60 ans, gagne assez pour les réduire, pas pour les perdre. Chacune
    // réduite de tout le dépassement, ou comparée seule au plafond, les parts seraient différentes.
    const auto montants = [](Cents salaire) {
        Population pop{2027y};
        const Retraite r = s3();
        const PersonId p = ajouter(pop, r);
        const PersonId veuve = add_person(pop, add_household(pop), ymd(1966, 1, 1));
        add_union(pop, p, veuve, ymd(1990, 6, 1), r.deces, UnionEndReason::Widowhood, ymd(1990, 6, 1));
        if (salaire > Cents{0}) {
            add_episode(pop, veuve, ymd(1990, 1, 1), std::nullopt, kPrive, salaire);
        }
        pop = rejouer(std::move(pop));
        controler(pop);
        const auto base = [&](PensionKind kind) {
            const std::optional<PensionId> x = pension(pop, kVeuve, Regime::Rg, kind);
            REQUIRE(x.has_value());
            return static_cast<double>(pop.get<pensions::BaseAmount>()[*x].value());
        };
        return std::pair{base(PensionKind::Reversion), base(PensionKind::ReversionNouvelle)};
    };
    const auto [entiere, entiere_nouvelle] = montants(Cents{0});
    const auto [premiere, nouvelle] = montants(euros(28'000));
    INFO("entières " << entiere << " et " << entiere_nouvelle << ", réduites " << premiere << " et " << nouvelle);
    CHECK(premiere > 0.0);
    CHECK(premiere < 0.9 * entiere);
    CHECK(std::abs(nouvelle - entiere_nouvelle * premiere / entiere) <= 1.0);
}

TEST_CASE("réversion de la nouvelle pension : décès avant les premières, remariage",
          "[fast][legislation][seconde_pension][reversion]") {
    SECTION("aucun droit avant août 2023, ni avant décembre à l'Agirc-Arrco") {
        Retraite r;
        r.deces = GENERATE(ymd(2023, 7, 20), ymd(2023, 8, 20), ymd(2023, 11, 20), ymd(2023, 12, 20));
        r.emplois = {{ymd(2023, 1, 1), *r.deces, euros(30'000)}};
        const Population pop = rejouer_couple(r, 2026y);
        controler(pop);
        CHECK(droits(pop).size() == 1);
        CHECK(pension(pop, kVeuve, Regime::Rg, PensionKind::ReversionNouvelle).has_value() == (*r.deces >= ymd(2023, 8, 1)));
        CHECK(pension(pop, kVeuve, Regime::AgircArrco, PensionKind::ReversionNouvelle).has_value() ==
              (*r.deces >= ymd(2023, 12, 1)));
        CHECK(pension(pop, kVeuve, Regime::Rg, PensionKind::Reversion).has_value());
    }
    SECTION("un remariage éteint les deux réversions Agirc-Arrco") {
        Population pop{2030y};
        const PersonId p = ajouter(pop, s3());
        const HouseholdId remarie = add_household(pop);
        const PersonId veuve = add_person(pop, remarie, ymd(1966, 1, 1));
        const PersonId second = add_person(pop, remarie, ymd(1964, 1, 1), std::nullopt, Sex::Male);
        add_union(pop, p, veuve, ymd(1990, 6, 1), ymd(2026, 5, 15), UnionEndReason::Widowhood, ymd(1990, 6, 1));
        add_union(pop, second, veuve, ymd(2028, 3, 10), std::nullopt, UnionEndReason::Ongoing, ymd(2028, 3, 10));
        pop = rejouer(std::move(pop));
        controler(pop);
        for (const PensionKind kind : {PensionKind::Reversion, PensionKind::ReversionNouvelle}) {
            const PensionId r = *pension(pop, veuve, Regime::AgircArrco, kind);
            CHECK(pop.get<pensions::End>()[r].has_value());
            CHECK(pop.get<pensions::MonthlyAmount>()[r] == Cents{0});
        }
    }
}

// --- Contrôles --------------------------------------------------------------------------------------

TEST_CASE("nouvelle pension : l'audit relève chaque écart", "[fast][legislation][seconde_pension][audit]") {
    const Population pop = rejouer_couple(s3(), 2030y);
    Retraite vivant = s1();
    vivant.emplois.push_back({ymd(2027, 3, 1), std::nullopt, euros(30'000)});
    const Population servie = rejouer(vivant, 2030y);
    const auto ecarts = [](const Population& base, const auto& modifier, legislation::AuditScope scope = {}) {
        Population m = base;
        modifier(m);
        std::vector<AuditFinding> out = legislation::audit_legislation(m, reference_legislation(), scope);
        std::erase_if(out, [](const AuditFinding& x) { return x.kind == AuditKind::AllocationMismatch; });
        return out;
    };
    namespace dc = droits_cumul;
    const DroitsCumulId d{1};  // 2024
    REQUIRE(servie.get<dc::Year>()[d] == 2024y);
    const auto contient = [](const std::vector<AuditFinding>& v, const AuditFinding& x) {
        return std::ranges::find(v, x) != v.end();
    };
    const AuditFinding acquis{AuditKind::DroitsCumulMismatch, kP, 2024y};
    const AuditFinding nouvelle{AuditKind::NouvellePensionMismatch, kP, 2026y};
    // Droits : chaque colonne ; la liquidation, qui les relit, change avec elles.
    CHECK(contient(ecarts(servie, [&](Population& m) { m.get_mut<dc::SalairePorteAuCompte>()[d] += euros(100); }), acquis));
    CHECK(contient(ecarts(servie, [&](Population& m) { m.get_mut<dc::SalairePorteAuCompte>()[d] += euros(100); }), nouvelle));
    CHECK(contient(ecarts(servie, [&](Population& m) { m.get_mut<dc::TrimestresCotises>()[d] -= Trimestres{1}; }), acquis));
    CHECK(contient(ecarts(servie, [&](Population& m) { m.get_mut<dc::Jours>()[d] -= Jours{1}; }), acquis));
    CHECK(contient(ecarts(servie, [&](Population& m) { m.get_mut<dc::Points>()[d] += CentiPoints{1}; }), acquis));
    CHECK(contient(ecarts(servie, [&](Population& m) { m.get_mut<dc::Points>()[d] += CentiPoints{1}; }), nouvelle));
    CHECK(contient(ecarts(servie, [&](Population& m) { m.get_mut<dc::Debut>()[d] += days{1}; }), acquis));
    const DroitsCumulId premier{0};
    CHECK(contient(ecarts(servie, [&](Population& m) { m.get_mut<dc::Debut>()[premier] += days{1}; }),
                   {AuditKind::DroitsCumulMismatch, kP, 2023y}));
    // Une ligne de trop, après la nouvelle pension.
    const std::vector<AuditFinding> de_trop = ecarts(servie, [](Population& m) {
        add_droits_cumul(m, kP, ymd(2028, 1, 1), euros(30'000), Trimestres{4}, Jours{360}, CentiPoints{0});
    });
    CHECK(contient(de_trop, {AuditKind::DroitsCumulMismatch, kP, 2028y}));
    // Nouvelles pensions : chaque montant.
    const std::vector<AuditFinding> seule{nouvelle};
    for (const Regime regime : {Regime::Rg, Regime::AgircArrco}) {
        const PensionId r = *pension(servie, kP, regime, PensionKind::NouvellePension);
        CHECK(ecarts(servie, [&](Population& m) { m.get_mut<pensions::MonthlyAmount>()[r] += Cents{1}; }) == seule);
        CHECK(ecarts(servie, [&](Population& m) { m.get_mut<pensions::AmountAtStart>()[r] += Cents{1}; }) == seule);
        CHECK(ecarts(servie, [&](Population& m) { m.get_mut<pensions::BaseAmount>()[r] += Cents{1}; }) == seule);
        CHECK(ecarts(servie, [&](Population& m) { m.get_mut<pensions::Coefficient>()[r] += Taux{1}; }) == seule);
        CHECK(ecarts(servie, [&](Population& m) { m.get_mut<pensions::Start>()[r] = ymd(2026, 8, 1); }) == seule);
        CHECK(ecarts(servie, [&](Population& m) { m.get_mut<pensions::MonthlyAmount>()[r] += Cents{1}; },
                     legislation::AuditScope::only(2026y)) == seule);
        CHECK(ecarts(servie, [&](Population& m) { m.get_mut<pensions::MonthlyAmount>()[r] += Cents{1}; },
                     legislation::AuditScope::only(2027y)).empty());
    }
    const auto doublon = ecarts(servie, [](Population& m) { add_nouvelle_pension(m, kP, ymd(2028, 1, 1), euros(100)); });
    CHECK(contient(doublon, {AuditKind::NouvellePensionMismatch, kP, 2028y}));
    // La pension d'un autre manque au premier.
    Population deux{2030y};
    ajouter(deux, s1());
    const PersonId autre = ajouter(deux, Retraite{});
    deux = rejouer(std::move(deux));
    REQUIRE(ecarts(deux, [](Population&) {}).empty());
    const PensionId prise = *pension(deux, kP, Regime::Rg, PensionKind::NouvellePension);
    CHECK(contient(ecarts(deux, [&](Population& m) { m.get_mut<pensions::Person>()[prise] = autre; }), nouvelle));
    // Un défunt n'en a aucune.
    CHECK(contient(ecarts(pop, [](Population& m) { add_nouvelle_pension(m, kP, ymd(2026, 5, 1), euros(100)); }), nouvelle));
    // Réversions : la ligne de chaque nature.
    const PensionId rg = *pension(pop, kVeuve, Regime::Rg, PensionKind::ReversionNouvelle);
    const PensionId aa = *pension(pop, kVeuve, Regime::AgircArrco, PensionKind::ReversionNouvelle);
    CHECK(ecarts(pop, [&](Population& m) { m.get_mut<pensions::AmountAtStart>()[rg] += Cents{1}; }) ==
          std::vector<AuditFinding>{{AuditKind::ReversionMismatch, kVeuve, 2026y}});
    CHECK(ecarts(pop, [&](Population& m) { m.get_mut<pensions::Points>()[aa] += CentiPoints{1}; }) ==
          std::vector<AuditFinding>{{AuditKind::ReversionAgircArrcoMismatch, kVeuve, 2026y}});
    const auto nature = [&](Population& m) {
        const auto lignes = m.get_mut<droits_reversion::Kind>();
        REQUIRE(m.size<DroitsReversion>() == 2);
        std::swap(lignes[DroitsReversionId{0}], lignes[DroitsReversionId{1}]);
    };
    CHECK(ecarts(pop, nature) == std::vector<AuditFinding>{{AuditKind::ReversionMismatch, kVeuve, 2026y}});
}

TEST_CASE("nouvelle pension : invariants de cohérence", "[fast][legislation][seconde_pension][population]") {
    Retraite r = s1();
    r.emplois.push_back({ymd(2028, 1, 1), std::nullopt, euros(30'000)});
    const Population pop = rejouer(r, 2030y);
    REQUIRE(validate_droits(pop).empty());
    const auto violations = [&](const auto& modifier) {
        Population m = pop;
        modifier(m);
        std::vector<Violation> out = validate_droits(m);
        for (const Violation& x : out) {
            CHECK(static_cast<std::size_t>(entity_of(x.invariant)) == x.entity.index());
        }
        return out;
    };
    using V = std::vector<Violation>;
    const auto ajouter_droits = [](Population& m, Date debut) {
        add_droits_cumul(m, kP, debut, euros(100), Trimestres{0}, Jours{30}, CentiPoints{0});
    };
    const PensionId rg = *pension(pop, kP, Regime::Rg, PensionKind::NouvellePension);
    const PensionId aa = *pension(pop, kP, Regime::AgircArrco, PensionKind::NouvellePension);
    // En retraite ce jour-là ; puis en emploi, mais dans un autre, après la nouvelle pension.
    const DroitsCumulId de_trop{4};
    const Violation hors{InvariantId::DroitsCumulOutsideHistory, de_trop};
    const V sans_droits{{InvariantId::NouvellePensionWithoutDroits, rg}, {InvariantId::NouvellePensionWithoutDroits, aa}};
    CHECK(violations([&](Population& m) { ajouter_droits(m, ymd(2027, 1, 1)); }) == V{hors, sans_droits[0], sans_droits[1]});
    CHECK(violations([&](Population& m) { ajouter_droits(m, ymd(2028, 1, 1)); }) == V{hors, sans_droits[0], sans_droits[1]});
    // Une année sautée, ou reprise en cours d'année.
    const DroitsCumulId d{1};
    CHECK(violations([&](Population& m) { m.get_mut<droits_cumul::Debut>()[d] = ymd(2024, 2, 1); }) ==
          V{{InvariantId::DroitsCumulOutsideHistory, d}});
    // Points qui ne font pas le total ; pension antérieure aux derniers droits.
    CHECK(violations([&](Population& m) { m.get_mut<pensions::Points>()[aa] += CentiPoints{1}; }) == V{sans_droits[1]});
    CHECK(violations([&](Population& m) { m.get_mut<pensions::Start>()[rg] = ymd(2025, 7, 1); }) == V{sans_droits[0]});
    // Droits d'une année d'avant le départ (2022).
    const auto population = [](Population m, const auto& modifier) {
        modifier(m);
        std::vector<InvariantId> out;
        for (const Violation& x : validate(m)) {
            out.push_back(x.invariant);
        }
        return out;
    };
    const auto avant = population(pop, [&](Population& m) { ajouter_droits(m, ymd(2021, 1, 1)); });
    CHECK(std::ranges::find(avant, InvariantId::DroitsCumulYearOutOfRange) != avant.end());
    // Réversion de la nouvelle pension : ni surcote, ni décote, ni durée d'assurance.
    const Population veuvage = rejouer_couple(s3(), 2030y);
    const auto nature = veuvage.get<droits_reversion::Kind>();
    const auto lignes = veuvage.table<DroitsReversion>().row_ids();
    const DroitsReversionId rv = *std::ranges::find_if(
        lignes, [&](DroitsReversionId x) { return nature[x] == PensionKind::ReversionNouvelle; });
    const std::vector<InvariantId> incoherente{InvariantId::DroitsReversionInconsistent};
    CHECK(population(veuvage, [](Population&) {}).empty());
    CHECK(population(veuvage, [&](Population& m) { m.get_mut<droits_reversion::DureeAssurance>()[rv] = Trimestres{1}; }) ==
          incoherente);
    CHECK(population(veuvage, [&](Population& m) { m.get_mut<droits_reversion::SurcoteAmount>()[rv] = Cents{1}; }) ==
          incoherente);
    CHECK(population(veuvage, [&](Population& m) { m.get_mut<droits_reversion::BaseAmountTauxPlein>()[rv] += Cents{1}; }) ==
          incoherente);
    // Un retraité sans droits.
    CHECK(violations([&](Population& m) {
              const PersonId x = ajouter(m, Retraite{});
              add_nouvelle_pension(m, x, ymd(2025, 1, 1), euros(100));
          }).size() >= 1);
}

// --- Populations simulées --------------------------------------------------------------------------

TEST_CASE("nouvelle pension simulée : invariants et audit de chaque année, départs des deux modules",
          "[slow][legislation][seconde_pension][omp]") {
    EngineParams params;
    params.cumul_emploi.reprise_annual_rates.fill(0.8);
    params.cumul_emploi.arret_annual_rates.fill(0.4);
    params.departure.module = GENERATE(DepartureModule::TauxPlein, DepartureModule::HasardCale);
    Population pop = population_avec_agents(kSeed, 250);
    const auto r = simulate(pop, make_annual_scheduler(params, reference_legislation()),
                            SimulationOptions{.seed = kSeed,
                                              .last_year = 2040y,
                                              .validate = ValidateEachYear::Yes,
                                              .audit = &reference_legislation()});
    INFO((r ? std::string{"ok"} : describe(r.error().violations) + ", " + std::to_string(r.error().audit.size()) +
                                      " écarts d'audit en " + std::to_string(static_cast<int>(r.error().year))));
    REQUIRE(r.has_value());
    controler(pop);
    std::size_t rg = 0;
    std::size_t aa = 0;
    std::size_t sans_premiere_rg = 0;
    std::size_t reversions = 0;
    for (const PensionId x : pop.table<Pensions>().row_ids()) {
        const PensionKind kind = pop.get<pensions::Kind>()[x];
        const bool general = pop.get<pensions::Regime>()[x] == Regime::Rg;
        rg += kind == PensionKind::NouvellePension && general ? 1U : 0U;
        aa += kind == PensionKind::NouvellePension && !general ? 1U : 0U;
        reversions += kind == PensionKind::ReversionNouvelle ? 1U : 0U;
        if (kind == PensionKind::NouvellePension && general) {
            sans_premiere_rg +=
                pension(pop, pop.get<pensions::Person>()[x], Regime::Rg, PensionKind::DroitPropre) ? 0U : 1U;
        }
    }
    UNSCOPED_INFO("nouvelles pensions " << rg << " et " << aa << ", dont " << sans_premiere_rg
                                        << " sans première au régime général ; réversions " << reversions);
    CHECK(rg > 50);
    CHECK(aa >= rg);
    CHECK(reversions > 5);
}
