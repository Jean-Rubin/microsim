// Loi de carrière commune au générateur et à la simulation (population/carriere.hpp) et accès à
// l'emploi réglé sur les taux d'emploi observés (population/acces_emploi.hpp). J5, tâche 7.

#include "support/engine_support.hpp"
#include "support/population_gen.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/engine/births.hpp"
#include "microsim/engine/transitions.hpp"
#include "microsim/population/acces_emploi.hpp"
#include "microsim/population/demographie.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/synthetic.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;
using Catch::Approx;

constexpr rng::Seed kSeed{20201};

const TauxEmploi& taux() {
    static const TauxEmploi t = [] {
        auto r = charger_taux_emploi(std::filesystem::path{MICROSIM_PARAMS_DIR} / "taux_emploi.csv");
        REQUIRE(r.has_value());
        return *r;
    }();
    return t;
}

/// Paramètres du scénario de référence, sans mortalité : accès réglé, naissances de l'Insee avant T0.
const EngineParams& regles() {
    static const EngineParams p = [] {
        EngineParams e;
        e.mortality.gompertz_a = {0.0, 0.0};
        const auto demographie = charger_demographie(std::filesystem::path{MICROSIM_PARAMS_DIR} / "demographie");
        REQUIRE(demographie.has_value());
        brancher_demographie(e, *demographie);
        e.mortality.table = {};
        e.labour.acces = regler_acces(taux(), e.labour, e.diplomes, maternites(*demographie, e));
        return e;
    }();
    return p;
}

SyntheticParams sans_arrivees(Year t0, std::uint32_t foyers) {
    SyntheticParams p;
    p.t0 = t0;
    p.households = foyers;
    p.arrivees.part = {0.0, 0.0};
    return p;
}

Population generer(const SyntheticParams& sp, const EngineParams& e = regles()) {
    auto g = generate_synthetic_population(kSeed, sp, e);
    REQUIRE(g.has_value());
    return std::move(*g).into_population_for_replay();
}

/// Population de 2010, menée jusqu'en 2020 par les carrières et les naissances.
Population simuler_jusqu_en_2020(std::uint32_t foyers) {
    Population pop = generer(sans_arrivees(2010y, foyers));
    const Transitions transitions{regles()};
    const Births naissances{regles()};
    while (pop.first_unsimulated_year() < 2020y) {
        const YearContext annee{.year = pop.first_unsimulated_year(), .seed = kSeed};
        transitions.run(View<Transitions::access>{pop}, annee);
        naissances.run(View<Births::access>{pop}, annee);
        pop.advance_year();
    }
    return pop;
}

/// Part des jours en emploi de la période [debut, fin), par sexe et groupe d'âge de cinq ans, à l'âge
/// atteint dans l'année, de 15 à 54 ans.
using ParGroupe = std::array<std::array<double, TauxEmploi::kGroupes>, 2>;
ParGroupe taux_du_modele(const Population& pop, int debut, int fin) {
    ParGroupe emploi{};
    ParGroupe total{};
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        const PersonId p = pop.get<episodes::Person>()[e];
        const std::size_t s = sex_index(pop.get<persons::Sex>()[p]);
        const int naissance = static_cast<int>(year_of(pop.get<persons::BirthDate>()[p]));
        const Date depuis = pop.get<episodes::Start>()[e];
        for (int y = std::max(debut, static_cast<int>(year_of(depuis))); y < fin; ++y) {
            const int age = y - naissance;
            const Date a = std::max(depuis, first_day_of(Year{y}));
            const Date b = std::min(pop.get<episodes::End>()[e].value_or(first_day_of(Year{y + 1})),
                                    first_day_of(Year{y + 1}));
            if (age < 15 || age > 54 || b <= a) {
                continue;
            }
            const auto g = static_cast<std::size_t>((age - 15) / 5);
            const auto n = static_cast<double>((b - a).count());
            total[s][g] += n;
            emploi[s][g] += is_employment(pop.get<episodes::State>()[e]) ? n : 0.0;
        }
    }
    for (std::size_t s = 0; s < 2; ++s) {
        for (std::size_t g = 0; g < TauxEmploi::kGroupes; ++g) {
            emploi[s][g] /= total[s][g];
        }
    }
    return emploi;
}

bool est_active(EpisodeState e) {
    return is_employment(e) || e == EpisodeState::UnemploymentCompensated ||
           e == EpisodeState::UnemploymentUncompensated;
}

/// Enfants nés avant une date, et naissance du dernier d'entre eux, par personne.
struct Enfants {
    int enfants = 0;
    Date naissance{};
};
std::vector<Enfants> derniere_naissance(const Population& pop, Date avant) {
    std::vector<Enfants> r(pop.size<Persons>());
    for (const FiliationId f : pop.table<Filiations>().row_ids()) {
        const Date n = pop.get<persons::BirthDate>()[pop.get<filiations::Child>()[f]];
        Enfants& e = r[pop.get<filiations::Parent>()[f].value()];
        if (n < avant) {
            e.naissance = e.enfants == 0 ? n : std::max(e.naissance, n);
            ++e.enfants;
        }
    }
    return r;
}

/// Part des jours en activité (emploi ou chômage) des femmes d'âge [age_min, age_max], de `debut` à `fin`
/// exclue, selon leurs enfants au 1er janvier ; et nombre d'années observées.
struct Activite {
    double part = 0.0;
    double annees = 0.0;
};
using ParSituation = std::array<Activite, SituationEnfants::kNombre>;
ParSituation activite_des_femmes(const Population& pop, int debut, int fin, int age_min, int age_max) {
    ParSituation r{};
    for (int y = debut; y < fin; ++y) {
        const Date jan1 = first_day_of(Year{y});
        const Date suivant = first_day_of(Year{y + 1});
        const auto dernier = derniere_naissance(pop, jan1);
        for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
            const PersonId p = pop.get<episodes::Person>()[e];
            const int age = y - static_cast<int>(year_of(pop.get<persons::BirthDate>()[p]));
            const Date a = std::max(pop.get<episodes::Start>()[e], jan1);
            const Date b = std::min(pop.get<episodes::End>()[e].value_or(suivant), suivant);
            if (pop.get<persons::Sex>()[p] != Sex::Female || age < age_min || age > age_max || b <= a) {
                continue;
            }
            const Enfants& k = dernier[p.value()];
            Activite& x = r[SituationEnfants{k.enfants, k.enfants > 0 ? age_on(k.naissance, jan1) : 0}.index()];
            const double part = static_cast<double>((b - a).count()) / static_cast<double>((suivant - jan1).count());
            x.annees += part;
            x.part += est_active(pop.get<episodes::State>()[e]) ? part : 0.0;
        }
    }
    for (Activite& x : r) {
        x.part /= x.annees;
    }
    return r;
}

}  // namespace

TEST_CASE("carrière : le générateur retrouve les taux d'emploi observés, par sexe et âge", "[fast][long][population][omp]") {
    const Population pop = generer(sans_arrivees(2020y, 6000));
    for (const auto& [debut, fin] : {std::pair{1985, 1995}, {1995, 2005}, {2005, 2015}, {2015, 2020}}) {
        const ParGroupe modele = taux_du_modele(pop, debut, fin);
        for (std::size_t s = 0; s < 2; ++s) {
            for (std::size_t g = 0; g < TauxEmploi::kGroupes; ++g) {
                double observe = 0.0;
                for (int y = debut; y < fin; ++y) {
                    observe += taux().par_sexe[s][static_cast<std::size_t>(y - taux().premiere_annee)][g] / (fin - debut);
                }
                INFO("années " << debut << "-" << fin << ", sexe " << s << ", groupe " << g << " : " << modele[s][g]
                               << " contre " << observe);
                CHECK(std::abs(modele[s][g] - observe) < 0.035);
            }
        }
    }
}

TEST_CASE("carrière : simuler dix ans ou les générer donne les mêmes taux d'emploi, mères comprises",
          "[fast][long][population][engine][omp]") {
    // Même loi des deux côtés de T0 : une population de 2010 simulée jusqu'en 2020, une autre générée en
    // 2020. Sans décès, départ ni arrivée : seuls jouent le marché du travail, et les naissances dont dépend
    // l'activité des mères.
    const Population simulee = simuler_jusqu_en_2020(16'000);
    const Population generee = generer(sans_arrivees(2020y, 16'000));
    const ParGroupe a = taux_du_modele(simulee, 2015, 2020);
    const ParGroupe b = taux_du_modele(generee, 2015, 2020);
    for (std::size_t s = 0; s < 2; ++s) {
        // Le référent d'un foyer a 18 ans au moins à T0 : peu de jeunes de 15 à 19 ans en commun.
        for (std::size_t g = 1; g < TauxEmploi::kGroupes; ++g) {
            INFO("sexe " << s << ", groupe " << g << " : simulée " << a[s][g] << ", générée " << b[s][g]);
            CHECK(std::abs(a[s][g] - b[s][g]) < 0.05);
        }
    }
    // Selon les enfants aussi, pour les femmes de 25 à 49 ans.
    const ParSituation c = activite_des_femmes(simulee, 2016, 2020, 25, 49);
    const ParSituation d = activite_des_femmes(generee, 2016, 2020, 25, 49);
    for (std::size_t k = 0; k < SituationEnfants::kNombre; ++k) {
        INFO("situation " << k << " : simulée " << c[k].part << ", générée " << d[k].part << ", " << c[k].annees
                          << " et " << d[k].annees << " années");
        CHECK(std::abs(c[k].part - d[k].part) < 0.08);
    }
    // Trois enfants contre un, le plus jeune ayant moins de 3 ans : un écart que les deux ont.
    CHECK(c[1].part - c[7].part > 0.25);
    CHECK(d[1].part - d[7].part > 0.25);
}

TEST_CASE("carrière : l'activité d'une mère dépend du plus jeune, quel que soit l'ordre des filiations",
          "[fast][population][engine][omp]") {
    const auto jour = [](int y) -> Date { return std::chrono::sys_days{year{y} / 6 / 1}; };
    // Deux enfants, nés en 2009 et en 2018, inscrits dans un ordre ou dans l'autre.
    const auto simuler = [&](bool aine_d_abord) {
        Population pop{2020y};
        for (int i = 0; i < 2'000; ++i) {
            const HouseholdId foyer = add_household(pop);
            const PersonId mere = add_person(pop, foyer, jour(1985));
            const PersonId aine = add_person(pop, foyer, jour(2009));
            const PersonId cadet = add_person(pop, foyer, jour(2018));
            add_episode(pop, mere, jour(2005), std::nullopt, EpisodeState::EmploymentPrivate, Cents{2'500'000});
            add_filiation(pop, mere, aine_d_abord ? aine : cadet);
            add_filiation(pop, mere, aine_d_abord ? cadet : aine);
        }
        Transitions{regles()}.run(View<Transitions::access>{pop}, YearContext{.year = 2020y, .seed = kSeed});
        std::vector<std::pair<Date, EpisodeState>> episodes;
        for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
            episodes.emplace_back(pop.get<episodes::Start>()[e], pop.get<episodes::State>()[e]);
        }
        return episodes;
    };
    const auto a = simuler(true);
    CHECK(a.size() > 2'050);  // des arrêts dans l'année
    CHECK(a == simuler(false));
}

TEST_CASE("carrière : situation d'enfants d'une mère", "[fast][population]") {
    const auto i = [](int n, int age) { return SituationEnfants{n, age}.index(); };
    CHECK(i(0, 0) == SituationEnfants::kSans);
    CHECK(i(2, 18) == SituationEnfants::kSans);
    CHECK(i(1, 0) == 1);
    CHECK(i(1, 2) == 1);
    CHECK(i(1, 3) == 2);
    CHECK(i(1, 5) == 2);
    CHECK(i(1, 6) == 3);
    CHECK(i(2, 17) == 6);
    CHECK(i(3, 0) == 7);
    CHECK(i(7, 17) == 9);
}

TEST_CASE("carrière : effet des enfants sur les risques", "[fast][population]") {
    LabourParams l;
    l.enfants.exposant_acces = 1.0;
    l.enfants.exposant_retrait = 1.0;
    l.enfants.acces_age = {1.0, 2.0, 0.5};
    l.enfants.retrait_age = {3.0, 1.0, 1.0};
    const auto facteur = [&](Sex s, int n, int age, int annee) {
        return l.enfants.facteur(s, SituationEnfants{n, age}, annee);
    };
    // Dares, deux enfants dont le plus jeune a moins de 3 ans : 0,270 en 1985, 0,352 en 1994.
    CHECK(facteur(Sex::Female, 2, 1, 1985).acces == Approx(0.270));
    CHECK(facteur(Sex::Female, 2, 1, 1985).retrait == Approx(3.0 / 0.270));
    CHECK(facteur(Sex::Female, 2, 1, 1988).acces == Approx(0.270 + 0.082 / 3.0));
    CHECK(facteur(Sex::Female, 2, 1, 1960).acces == Approx(0.223));
    CHECK(facteur(Sex::Female, 2, 1, 2060).acces == Approx(0.157));
    CHECK(facteur(Sex::Female, 1, 4, 2007).acces == Approx(2.0 * 0.789));
    for (const FacteurEnfants f : {facteur(Sex::Male, 2, 1, 1985), facteur(Sex::Female, 0, 0, 1985),
                                   facteur(Sex::Female, 2, 18, 1985)}) {
        CHECK(f.acces == 1.0);
        CHECK(f.retrait == 1.0);
    }
    const FacteurEnfants f{.acces = 0.25, .retrait = 8.0};
    const LabourParams::Profil p{Sex::Female, Diploma::Secondary, 1970};
    for (std::size_t i = 0; i < kCareerStateCount; ++i) {
        for (std::size_t j = 0; j < kCareerStateCount; ++j) {
            const EpisodeState a = career_state(i);
            const EpisodeState b = career_state(j);
            const bool active = is_employment(a) || a == EpisodeState::UnemploymentCompensated ||
                                a == EpisodeState::UnemploymentUncompensated;
            const double attendu = is_employment(b) && !is_employment(a)        ? 0.25
                                   : active && b == EpisodeState::Inactivity ? 8.0
                                                                                : 1.0;
            CHECK(l.annual_rate(a, b, p, 2000, 30, false, f) ==
                  Approx(attendu * l.annual_rate(a, b, p, 2000, 30, false)));
        }
    }
}

TEST_CASE("carrière : l'activité des mères suit celle de la Dares, selon leurs enfants",
          "[fast][long][population][omp]") {
    // Dares Analyses n° 2010-027 : femmes de 25 à 49 ans, moyenne de 1990 à 1999, sans enfant puis 1, 2, 3
    // enfants ou plus × plus jeune de moins de 3 ans, de 3 à 5, de 6 à 17. C'est là-dessus que la loi est réglée.
    constexpr std::array<double, SituationEnfants::kNombre> kDares{0.851, 0.803, 0.845, 0.827, 0.624,
                                                                   0.758, 0.793, 0.315, 0.488, 0.597};
    const ParSituation modele = activite_des_femmes(generer(sans_arrivees(2020y, 12'000)), 1990, 2000, 25, 49);
    for (std::size_t k = 0; k < kDares.size(); ++k) {
        INFO("situation " << k << " : " << modele[k].part << " contre " << kDares[k] << ", " << modele[k].annees);
        CHECK(std::abs(modele[k].part - kDares[k]) < 0.09);
    }
}

TEST_CASE("carrière : les enfants d'une mère ne changent que sa carrière", "[fast][population][engine][omp]") {
    // Retrait presque certain avec un enfant de moins de 3 ans, l'année 2010 : toutes ces mères actives au
    // 1er janvier quittent l'activité, les autres femmes et tous les hommes ne changent pas.
    const Population depart = generer(sans_arrivees(2010y, 1000));
    EngineParams p = regles();
    p.labour.enfants.retrait_age[0] = 5000.0;
    const auto simuler = [&](const EngineParams& e) {
        Population pop = depart;
        Transitions{e}.run(View<Transitions::access>{pop}, YearContext{.year = 2010y, .seed = kSeed});
        pop.advance_year();
        return pop;
    };
    const Population neutre = simuler(regles());
    const Population forte = simuler(p);
    const auto dernier = derniere_naissance(depart, first_day_of(2010y));
    std::vector<bool> active(depart.size<Persons>());
    for (const EpisodeId e : depart.table<Episodes>().row_ids()) {
        active[depart.get<episodes::Person>()[e].value()] =
            !depart.get<episodes::End>()[e] && est_active(depart.get<episodes::State>()[e]);
    }
    const auto entrees = [](const Population& pop) {
        std::vector<std::vector<std::pair<Date, EpisodeState>>> r(pop.size<Persons>());
        for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
            if (pop.get<episodes::Start>()[e] >= first_day_of(2010y)) {
                r[pop.get<episodes::Person>()[e].value()].emplace_back(pop.get<episodes::Start>()[e],
                                                                       pop.get<episodes::State>()[e]);
            }
        }
        return r;
    };
    const auto a = entrees(neutre);
    const auto b = entrees(forte);
    std::size_t retraits = 0;
    for (const PersonId q : depart.table<Persons>().row_ids()) {
        const auto i = q.value();
        const bool petite_enfance = depart.get<persons::Sex>()[q] == Sex::Female && dernier[i].enfants > 0 &&
                                    age_on(dernier[i].naissance, first_day_of(2010y)) < 3;
        if (!petite_enfance) {
            CHECK(a[i] == b[i]);
        } else if (active[i]) {
            ++retraits;
            CHECK(std::ranges::any_of(b[i], [](const auto& x) { return x.second == EpisodeState::Inactivity; }));
        }
    }
    CHECK(retraits > 30);
}

TEST_CASE("carrière : la cible garde la moyenne de chaque groupe d'âge", "[fast][population]") {
    for (const int annee : {1975, 1990, 2019}) {
        for (const Sex s : {Sex::Male, Sex::Female}) {
            const auto& ligne = taux().par_sexe[sex_index(s)][static_cast<std::size_t>(annee - taux().premiere_annee)];
            for (std::size_t g = 0; g < TauxEmploi::kGroupes; ++g) {
                double somme = 0.0;
                for (int a = 0; a < 5; ++a) {
                    somme += taux().cible(s, annee, 15 + 5 * static_cast<int>(g) + a, true);
                }
                CHECK(somme / 5.0 == Approx(ligne[g]).margin(1e-9));
            }
        }
    }
}

TEST_CASE("carrière : fin des études selon le diplôme et la génération", "[fast][population]") {
    const LabourParams l;
    CHECK(l.age_fin_etudes({Sex::Male, Diploma::None, 1952}) == 14);
    CHECK(l.age_fin_etudes({Sex::Male, Diploma::None, 1953}) == 16);
    CHECK(l.age_fin_etudes({Sex::Male, Diploma::Secondary, 1952}) == 17);
    CHECK(l.age_fin_etudes({Sex::Male, Diploma::Higher, 1980}) == 20);
    const LabourParams::Profil p{Sex::Female, Diploma::None, 1980};
    CHECK(l.annual_rate(EpisodeState::Studies, EpisodeState::EmploymentPrivate, p, 1995, 15, false) == 0.0);
    CHECK(l.annual_rate(EpisodeState::Studies, EpisodeState::EmploymentPrivate, p, 1996, 16, false) > 0.0);
}

TEST_CASE("carrière : multiplicateurs du risque", "[fast][population]") {
    LabourParams l;
    const auto risque = [&](EpisodeState i, EpisodeState j, Sex s, Diploma d, int age) {
        return l.annual_rate(i, j, {s, d, 2000 - age}, 2000, age, false);
    };
    constexpr auto kPrive = EpisodeState::EmploymentPrivate;
    constexpr auto kPublic = EpisodeState::EmploymentFpSedentaire;
    constexpr auto kChomage = EpisodeState::UnemploymentCompensated;
    constexpr auto kInactif = EpisodeState::Inactivity;
    const auto base = [&](EpisodeState i, EpisodeState j) { return l.annual_rates[career_index(i)][career_index(j)]; };
    CHECK(risque(kPrive, kChomage, Sex::Male, Diploma::None, 30) == Approx(1.4 * base(kPrive, kChomage)));
    CHECK(risque(kPrive, kInactif, Sex::Female, Diploma::Secondary, 30) == Approx(1.5 * base(kPrive, kInactif)));
    CHECK(risque(kPrive, kInactif, Sex::Male, Diploma::Secondary, 55) == Approx(0.8 * 0.5 * base(kPrive, kInactif)));
    CHECK(risque(kChomage, kPrive, Sex::Male, Diploma::Higher, 30) == Approx(1.3 * base(kChomage, kPrive)));
    CHECK(risque(kChomage, kPublic, Sex::Female, Diploma::Higher, 34) == Approx(2.4 * base(kChomage, kPublic)));
    CHECK(risque(kChomage, kPublic, Sex::Female, Diploma::Higher, 35) == Approx(2.4 * 0.15 * base(kChomage, kPublic)));
    // L'accès réglé ne porte que sur l'entrée en emploi.
    l.acces = AccesEmploi{2000, 2000};
    l.acces.fixer(Sex::Male, 2000, 30, 3.0);
    CHECK(risque(kChomage, kPrive, Sex::Male, Diploma::Secondary, 30) == Approx(3.0 * base(kChomage, kPrive)));
    CHECK(risque(kPrive, kChomage, Sex::Male, Diploma::Secondary, 30) == Approx(base(kPrive, kChomage)));
}

TEST_CASE("carrière : une arrivée tardive n'a aucun épisode avant l'arrivée", "[fast][long][population][omp]") {
    SyntheticParams sp = sans_arrivees(2020y, 1500);
    sp.arrivees.part = {1.0, 0.0};
    const Population pop = generer(sp);
    std::vector<std::optional<EpisodeId>> premier(pop.size<Persons>());
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        auto& x = premier[pop.get<episodes::Person>()[e].value()];
        x = x.value_or(e);
    }
    std::size_t tardifs = 0;
    std::size_t fautes = 0;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (!premier[p.value()]) {
            continue;
        }
        const Date naissance = pop.get<persons::BirthDate>()[p];
        const Date debut = pop.get<episodes::Start>()[*premier[p.value()]];
        const EpisodeState etat = pop.get<episodes::State>()[*premier[p.value()]];
        if (debut == add_years(naissance, years{14})) {
            // Femme, ou arrivée qui n'aurait lieu qu'après T0 ou le décès : carrière ordinaire.
            fautes += etat == EpisodeState::Studies ? 0U : 1U;
            fautes += pop.get<persons::Sex>()[p] == Sex::Male && add_years(naissance, years{55}) < pop.as_of() &&
                              !pop.get<persons::DeathDate>()[p]
                          ? 1U
                          : 0U;
        } else {
            ++tardifs;
            const bool juste = etat == EpisodeState::Inactivity && pop.get<persons::Sex>()[p] == Sex::Male &&
                               debut >= add_years(naissance, years{23}) && debut <= add_years(naissance, years{55});
            fautes += juste ? 0U : 1U;
        }
    }
    CHECK(tardifs > 1000);
    CHECK(fautes == 0);
}

TEST_CASE("salaires : quantiles et niveaux de la loi", "[fast][population]") {
    const SalaireParams s;
    const auto salaire = [&](Sex x, Diploma d, EpisodeState e, MilliLog alpha, double z) {
        return s.nouvel_emploi(x, d, alpha, std::nullopt, e, z);
    };
    constexpr auto kPrive = EpisodeState::EmploymentPrivate;
    constexpr auto kPublic = EpisodeState::EmploymentFpSedentaire;
    // Tirage nul : la médiane. 17 700 + 32 200 = 49 900 € ; femme : 0,92 × (17 700 + 0,737 × 32 200).
    CHECK(salaire(Sex::Male, Diploma::Higher, kPrive, MilliLog{0}, 0.0) == Cents{4'990'000});
    CHECK(salaire(Sex::Female, Diploma::Higher, kPrive, MilliLog{0}, 0.0) == Cents{3'811'689});
    CHECK(salaire(Sex::Male, Diploma::Higher, kPublic, MilliLog{0}, 0.0) == Cents{4'350'000});
    CHECK(salaire(Sex::Female, Diploma::Secondary, kPublic, MilliLog{0}, 0.0) == Cents{2'833'600});
    // α = ln 2 double l'excès du privé, et multiplie le salaire public par 2^0,33.
    CHECK(salaire(Sex::Male, Diploma::None, kPrive, MilliLog{693}, 0.0).value() == Approx(1'770'000 + 2'360'000).epsilon(1e-3));
    CHECK(salaire(Sex::Male, Diploma::Higher, kPublic, MilliLog{693}, 0.0).value() == Approx(4'350'000 * std::pow(2.0, 0.33)).epsilon(1e-3));
    // Jamais sous le plancher, à temps complet.
    CHECK(salaire(Sex::Male, Diploma::None, kPrive, MilliLog{-3000}, -4.0) >= s.plancher);
}

TEST_CASE("salaires : ce qu'un emploi garde du précédent", "[fast][population]") {
    SalaireParams s;
    constexpr auto kPrive = EpisodeState::EmploymentPrivate;
    constexpr auto kPublic = EpisodeState::EmploymentFpActive;
    const MilliLog alpha{250};
    for (const EpisodeState avant : {kPrive, kPublic}) {
        for (const EpisodeState apres : {kPrive, kPublic}) {
            const EmploiPrecedent e{avant, s.nouvel_emploi(Sex::Female, Diploma::Higher, alpha, std::nullopt, avant, 1.2)};
            // Persistance entière : le même écart, donc le salaire qu'un tirage de 1,2 donnerait ici.
            s.persistance = 1.0;
            CHECK(s.nouvel_emploi(Sex::Female, Diploma::Higher, alpha, e, apres, -2.0).value() ==
                  Approx(s.nouvel_emploi(Sex::Female, Diploma::Higher, alpha, std::nullopt, apres, 1.2).value()).epsilon(1e-6));
            // Aucune persistance : l'emploi précédent ne compte pas.
            s.persistance = 0.0;
            CHECK(s.nouvel_emploi(Sex::Female, Diploma::Higher, alpha, e, apres, -0.7) ==
                  s.nouvel_emploi(Sex::Female, Diploma::Higher, alpha, std::nullopt, apres, -0.7));
            // À moitié : 0,5 × 1,2 + √0,75 × 0,4.
            s.persistance = 0.5;
            const double z = 0.5 * 1.2 + std::sqrt(0.75) * 0.4;
            CHECK(s.nouvel_emploi(Sex::Female, Diploma::Higher, alpha, e, apres, 0.4).value() ==
                  Approx(s.nouvel_emploi(Sex::Female, Diploma::Higher, alpha, std::nullopt, apres, z).value()).epsilon(1e-6));
        }
    }
}

TEST_CASE("salaires : la simulation garde les écarts d'un emploi à l'autre et en donne un aux enfants",
          "[fast][long][population][engine][omp]") {
    // Persistance entière : deux emplois privés de suite, chômage compris, ont le même salaire.
    EngineParams e = regles();
    e.salaire.persistance = 1.0;
    microsim::testing::sans_emploi_de_retraite(e);  // il reprend le dernier salaire, même public
    const legislation::ContexteRg& ctx = microsim::testing::reference_legislation();
    auto rejouee = rejouer_droits(PopulationBeforeReplay{generer(sans_arrivees(2020y, 2'000), e)}, ctx, e,
                                  kSeed, rng::Replication{0});
    REQUIRE(rejouee.has_value());
    Population pop = std::move(*rejouee);
    const std::size_t avant_t0 = pop.size<Persons>();
    const auto r = simulate(pop, make_annual_scheduler(e, ctx), SimulationOptions{.seed = kSeed, .last_year = 2023y});
    REQUIRE(r.has_value());
    const auto personne = pop.get<episodes::Person>();
    const auto etat = pop.get<episodes::State>();
    const auto salaire = pop.get<episodes::Wage>();
    const auto quotite = pop.get<episodes::Quotite>();
    std::vector<std::optional<Cents>> prive(pop.size<Persons>());
    std::size_t reprises = 0;
    for (const EpisodeId i : pop.table<Episodes>().row_ids()) {
        // Une retraite progressive garde le même salaire, à temps partiel.
        if (etat[i] != EpisodeState::EmploymentPrivate || quotite[i] != kTempsPlein) {
            continue;
        }
        std::optional<Cents>& dernier = prive[personne[i].value()];
        if (dernier && pop.get<episodes::Start>()[i] >= Date{sys_days{2020y / January / 1}}) {
            ++reprises;
            // L'arrondi au centime du salaire public, peu dispersé, se voit un peu plus dans le privé.
            const auto ecart = static_cast<double>((salaire[i] - *dernier).value());
            INFO("personne " << personne[i].value() << " : " << dernier->value() << " puis " << salaire[i].value());
            CHECK(std::abs(ecart) < 1e-5 * static_cast<double>(dernier->value()));
        }
        dernier = salaire[i];
    }
    CHECK(reprises > 300);

    // Enfants nés pendant la simulation : même loi que les autres.
    double carres = 0.0;
    std::size_t enfants = 0;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (p.value() >= avant_t0) {
            const double x = pop.get<persons::EffetSalaire>()[p].value() / 1000.0;
            carres += x * x;
            ++enfants;
        }
    }
    REQUIRE(enfants > 80);
    CHECK(std::sqrt(carres / static_cast<double>(enfants)) == Approx(e.salaire.sigma_effet).epsilon(0.25));
}

TEST_CASE("salaires : profil par âge", "[fast][population]") {
    const SalaireParams s;
    CHECK(s.profil_a(14) == Coefficient{600});
    CHECK(s.profil_a(16) == Coefficient{600});
    CHECK(s.profil_a(22) == Coefficient{630});
    CHECK(s.profil_a(27) == Coefficient{720});  // milieu de 0,63 et 0,81
    CHECK(s.profil_a(45) == Coefficient{1000});
    CHECK(s.profil_a(55) == Coefficient{1065});
    CHECK(s.profil_a(70) == Coefficient{1065});
}

TEST_CASE("salaires : le salaire moyen du modèle suit le SMPT", "[fast][long][population][omp]") {
    // En euros de 2020 au sens du salaire moyen : constant d'une année à l'autre, diplômes et âges compris.
    const SalaireParams s;
    CHECK(s.structure_en(1950) == Coefficient{1180});
    CHECK(s.structure_en(2005) == Coefficient{1065});  // milieu de 1,085 et 1,045
    CHECK(s.structure_en(2070) == Coefficient{955});
    // Chaque sexe et chaque âge pèse comme dans la population de l'Insee (params/demographie/) : milliers de
    // personnes au 1er janvier, par cinq ans d'âge atteint de 15 à 59 ans, hommes puis femmes. Sans cela, 1970
    // ne compterait guère que des jeunes : les salariés âgés de l'époque sont morts avant T0.
    struct Pyramide {
        int annee;
        std::array<std::array<double, 9>, 2> milliers;
    };
    const std::array<Pyramide, 6> insee{{
        {1970, {{{2095, 2189, 1550, 1559, 1682, 1710, 1635, 1029, 1254}, {2036, 2102, 1442, 1462, 1606, 1662, 1657, 1072, 1363}}}},
        {1985, {{{2197, 2182, 2117, 2147, 2232, 1536, 1486, 1546, 1501}, {2096, 2148, 2111, 2121, 2154, 1476, 1457, 1567, 1590}}}},
        {1995, {{{2020, 2155, 2166, 2237, 2192, 2166, 2205, 1495, 1405}, {1931, 2115, 2172, 2254, 2221, 2185, 2177, 1479, 1445}}}},
        {2005, {{{2116, 2026, 1922, 2134, 2211, 2238, 2148, 2089, 2101}, {2029, 2011, 1949, 2161, 2246, 2302, 2232, 2177, 2163}}}},
        {2015, {{{2097, 1946, 1951, 1998, 2017, 2212, 2227, 2210, 2076}, {1996, 1889, 1997, 2085, 2079, 2249, 2280, 2291, 2202}}}},
        {2019, {{{2162, 1963, 1864, 1971, 2062, 2014, 2249, 2194, 2140}, {2048, 1886, 1882, 2078, 2171, 2077, 2294, 2266, 2256}}}},
    }};
    const auto demographie = charger_demographie(std::filesystem::path{MICROSIM_PARAMS_DIR} / "demographie");
    REQUIRE(demographie.has_value());
    SyntheticParams sp = sans_arrivees(2020y, 43'000);
    sp.situation = demographie->situation;
    const Population pop = generer(sp);
    EpisodeColumns cols{pop.get<episodes::Start>(), pop.get<episodes::End>(), pop.get<episodes::State>(),
                        pop.get<episodes::Wage>(), pop.get<episodes::Quotite>()};
    cols.salarie = SalarieColumns{&s, pop.get<episodes::Person>(), pop.get<persons::BirthDate>(), {}, {}};
    const auto death = pop.get<persons::DeathDate>();
    for (const auto& [an, milliers] : insee) {
        // Avant le rejeu, personne n'est parti à la retraite : les moins de 60 ans seulement.
        const auto cellule = [&, annee = an](PersonId p) -> std::optional<std::size_t> {
            const int age = annee - static_cast<int>(year_of(cols.salarie.birth[p]));
            return age >= 15 && age < 60 ? std::optional{sex_index(pop.get<persons::Sex>()[p]) * 9 +
                                                         static_cast<std::size_t>((age - 15) / 5)}
                                         : std::nullopt;
        };
        std::array<double, 18> masse{}, jours{}, vivants{};
        for (const PersonId p : pop.table<Persons>().row_ids()) {
            if (const auto c = cellule(p); c && (!death[p] || *death[p] > first_day_of(Year{an}))) {
                vivants[*c] += 1.0;
            }
        }
        for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
            const Date debut = std::max(cols.start[e], first_day_of(Year{an}));
            const Date fin = std::min(cols.end[e].value_or(pop.as_of()), first_day_of(Year{an + 1}));
            const auto c = cellule(cols.salarie.person[e]);
            if (c && is_employment(cols.state[e]) && debut < fin) {
                const double j = static_cast<double>((fin - debut).count());
                masse[*c] += j * static_cast<double>(salaire_annuel(cols, e, Year{an}).value());
                jours[*c] += j;
            }
        }
        double m = 0, j = 0;
        int cellules = 0;
        for (std::size_t c = 0; c < 18; ++c) {
            if (vivants[c] < 60.0) {
                continue;  // femmes de 55 à 59 ans en 1970 : presque aucune n'est encore là en 2020
            }
            ++cellules;
            m += milliers[c / 9][c % 9] * masse[c] / vivants[c];
            j += milliers[c / 9][c % 9] * jours[c] / vivants[c];
        }
        INFO("année " << an);
        CHECK(cellules >= (an == 1970 ? 15 : 18));
        // SMPT de 2020 : 36 231 €. Tolérance : 3 %.
        CHECK(m / j == Approx(3'623'110.0).epsilon(0.03));
    }
}

TEST_CASE("salaires : le générateur suit la loi, colonnes de la personne comprises", "[fast][long][population][omp]") {
    const SalaireParams s;
    const Population pop = generer(sans_arrivees(2020y, 6000));
    const auto effet = pop.get<persons::EffetSalaire>();
    double somme = 0, carres = 0;
    for (const MilliLog a : effet) {
        somme += a.value() / 1000.0;
        carres += a.value() / 1000.0 * (a.value() / 1000.0);
    }
    const double n = static_cast<double>(effet.size());
    // Écart type de la moyenne : 0,52 / √n, soit 0,004 ; bornes à 4 écarts types.
    CHECK(std::abs(somme / n) < 4.0 * s.sigma_effet / std::sqrt(n));
    CHECK(std::sqrt(carres / n) == Approx(s.sigma_effet).epsilon(0.03));

    // Écarts propres aux emplois privés consécutifs d'un même homme : écart type et corrélation.
    const auto person = pop.get<episodes::Person>();
    const auto state = pop.get<episodes::State>();
    const auto wage = pop.get<episodes::Wage>();
    const auto ecart = [&](EpisodeId e) {
        const PersonId p = person[e];
        const double mediane = static_cast<double>(
            s.exces_median[static_cast<std::size_t>(pop.get<persons::Diploma>()[p])].value());
        return std::log(static_cast<double>((wage[e] - s.plancher).value()) / mediane) - effet[p].value() / 1000.0;
    };
    double xx = 0, yy = 0, xy = 0, m = 0;
    std::optional<EpisodeId> avant;
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        if (!is_employment(state[e])) {
            continue;
        }
        const bool garde = state[e] == EpisodeState::EmploymentPrivate && pop.get<persons::Sex>()[person[e]] == Sex::Male;
        if (garde && avant && person[*avant] == person[e]) {
            const double x = ecart(*avant), y = ecart(e);
            xx += x * x, yy += y * y, xy += x * y, m += 1;
        }
        avant = garde ? std::optional{e} : std::nullopt;
    }
    REQUIRE(m > 10'000);
    CHECK(std::sqrt(yy / m) == Approx(s.sigma_emploi).epsilon(0.03));
    CHECK(xy / std::sqrt(xx * yy) == Approx(s.persistance).margin(0.03));
}

TEST_CASE("taux d'emploi : erreurs du fichier", "[fast][population]") {
    const std::filesystem::path f = std::filesystem::temp_directory_path() / "microsim_taux_emploi_test.csv";
    const auto message = [&](const std::string& contenu) {
        std::ofstream{f} << contenu;
        const auto r = charger_taux_emploi(f);
        REQUIRE_FALSE(r.has_value());
        return r.error().message;
    };
    const std::string fin = ";1;1;1;1;1;1;1;1;x\n";
    CHECK(message("autre;2000" + fin) == "sexe inconnu");
    CHECK(message("homme;2000;1;1;1;1;1;1;1;100001;x\n") == "nombre illisible ou hors de [0, 100000]");
    CHECK(message("homme;2000" + fin + "homme;2002" + fin).starts_with("années non consécutives"));
    CHECK(message("homme;2000" + fin).starts_with("moins de cinq années"));
    std::filesystem::remove(f);
    CHECK_FALSE(charger_taux_emploi(f).has_value());
}

TEST_CASE("sorties des seniors : les carrières d'avant T0 n'en dépendent pas", "[fast][population][omp]") {
    EngineParams e = regles();
    e.sorties_seniors.multiplicateur = {{{50.0, 50.0}, {50.0, 50.0}}};
    const Population neutre = generer(sans_arrivees(2020y, 300));
    const Population levier = generer(sans_arrivees(2020y, 300), e);
    REQUIRE(neutre.size<Episodes>() == levier.size<Episodes>());
    std::size_t differents = 0;
    for (const EpisodeId i : neutre.table<Episodes>().row_ids()) {
        differents += neutre.get<episodes::Person>()[i] != levier.get<episodes::Person>()[i] ||
                              neutre.get<episodes::Start>()[i] != levier.get<episodes::Start>()[i] ||
                              neutre.get<episodes::End>()[i] != levier.get<episodes::End>()[i] ||
                              neutre.get<episodes::State>()[i] != levier.get<episodes::State>()[i] ||
                              neutre.get<episodes::Wage>()[i] != levier.get<episodes::Wage>()[i]
                          ? 1U
                          : 0U;
    }
    CHECK(differents == 0);
}
