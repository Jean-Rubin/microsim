// Mortalité, fécondité et situation conjugale de l'Insee (J5, tâche 8) : chargement, moyennes conservées
// malgré les écarts entre diplômes, couples et rangs, population de départ.
#include "microsim/calendar.hpp"
#include "microsim/engine/hazard.hpp"
#include "microsim/engine/transitions.hpp"
#include "microsim/population/demographie.hpp"
#include "microsim/population/population.hpp"
#include "microsim/population/synthetic.hpp"
#include "microsim/table/group_index.hpp"
#include "support/engine_support.hpp"
#include "support/population_gen.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace microsim;
using namespace std::chrono;
using Catch::Approx;

const std::filesystem::path kDossier = std::filesystem::path{MICROSIM_PARAMS_DIR} / "demographie";

const Demographie& insee() {
    static const Demographie d = [] {
        auto r = charger_demographie(kDossier);
        REQUIRE(r.has_value());
        return std::move(*r);
    }();
    return d;
}

double quotient(double risque) { return -std::expm1(-risque); }

/// Quotient du fichier, par année et âge atteint.
double q_insee(Sex s, int annee, int age) {
    return insee().quotients[sex_index(s)][static_cast<std::size_t>(annee - insee().premiere_annee)]
                            [static_cast<std::size_t>(age)];
}

/// Population de départ, avec les lois et la situation de l'Insee.
Population depart(std::uint32_t foyers, std::uint32_t graine = 1) {
    SyntheticParams p;
    p.households = foyers;
    p.situation = insee().situation;
    auto r = generate_synthetic_population(rng::Seed{graine}, p, testing::parametres_de_reference());
    REQUIRE(r.has_value());
    REQUIRE(validate(*r).empty());
    return std::move(*r).into_population_for_replay();
}

}  // namespace

TEST_CASE("démographie : fichiers chargés, valeurs publiées retrouvées", "[fast][demographie]") {
    const Demographie& d = insee();
    CHECK(d.premiere_annee == 1962);
    CHECK(d.quotients[0].size() == 109);  // 1962 à 2070
    CHECK(d.naissances.size() == 109);
    // Insee, projections 2026 (docs/sources-J5.md, § 11) : décès des hommes à 65 ans et indicateur
    // conjoncturel de fécondité en 2020.
    double icf = 0.0;
    for (const double x : d.naissances[2020 - 1962]) {
        icf += x;
    }
    CHECK(icf == Approx(1.79).margin(0.03));
    // MAR5 : 72 % des hommes et 60 % des femmes de 65 à 69 ans mariés ou pacsés.
    for (const auto& [s, part] : {std::pair{Sex::Male, 0.721}, std::pair{Sex::Female, 0.602}}) {
        double maries = 0.0, total = 0.0;
        for (int a = 65; a < 70; ++a) {
            maries += d.situation.de(s, a).maries;
            total += d.situation.de(s, a).total();
        }
        CHECK(maries / total == Approx(part).margin(0.003));
    }
}

TEST_CASE("démographie : fichiers incomplets ou aberrants refusés", "[fast][demographie]") {
    const auto dossier = std::filesystem::temp_directory_path() / "microsim_demographie_test";
    const auto essai = [&](const std::string& fichier, const std::string& avant, const std::string& apres) {
        std::filesystem::remove_all(dossier);
        std::filesystem::copy(kDossier, dossier);
        std::string texte;
        {
            const std::ifstream in{dossier / fichier};
            std::ostringstream lu;
            lu << in.rdbuf();
            texte = lu.str();
        }
        const auto i = texte.find(avant);
        REQUIRE(i != std::string::npos);
        texte.replace(i, avant.size(), apres);
        std::ofstream{dossier / fichier} << texte;
        const auto r = charger_demographie(dossier);
        return !r.has_value() && r.error().fichier.filename() == fichier;
    };
    CHECK(essai("mortalite.csv", "\nhomme;1963;", "\nhomme;1964;"));       // année sautée
    CHECK(essai("mortalite.csv", "\nhomme;1963;", "\nhomme;1963;99"));     // quotient au-dessus de 0,95
    CHECK(essai("mortalite_diplome.csv", "\nhomme;31;", "\nhomme;32;"));
    CHECK(essai("fecondite.csv", "\n1963;", "\n1963;x"));
    CHECK(essai("situation_conjugale.csv", "\nfemme;40;", "\nfemme;40;-"));
    std::filesystem::remove(dossier / "fecondite.csv");
    CHECK_FALSE(charger_demographie(dossier).has_value());
    std::filesystem::remove_all(dossier);
}

TEST_CASE("mortalité : l'écart entre diplômes laisse la moyenne de l'Insee", "[fast][long][demographie]") {
    const EngineParams p = testing::parametres_de_reference();
    const TauxMortalite& t = p.mortality.table;
    // Une génération, ses parts de diplômés avançant avec ses survivants à partir de 2020.
    double pire = 0.0;
    for (const Sex s : {Sex::Male, Sex::Female}) {
        for (const int generation : {1925, 1940, 1955, 1970, 1990, 2021}) {
            std::array<double, 3> n = p.diplomes.de(s, generation);
            for (int y = std::max(1962, generation); y <= 2070 && y - generation <= 100; ++y) {
                const int age = y - generation;
                double deces = 0.0, vivants = 0.0;
                for (std::size_t d = 0; d < 3; ++d) {
                    const double q = quotient(t.risque(s, static_cast<Diploma>(d), y, age));
                    deces += n[d] * q;
                    vivants += n[d];
                    n[d] *= y >= TauxMortalite::kAnneeDiplomes ? 1.0 - q : 1.0;
                }
                pire = std::max(pire, std::abs(deces / vivants / q_insee(s, y, age) - 1.0));
            }
        }
    }
    CHECK(pire < 1e-9);

    // Sens de l'écart : un homme de 65 ans sans diplôme meurt au moins 1,5 fois plus qu'un diplômé du
    // supérieur (Insee, 2020-2022) ; aucun écart avant 18 ans.
    const auto rapport = [&](int age) {
        return t.risque(Sex::Male, Diploma::None, 2030, age) / t.risque(Sex::Male, Diploma::Higher, 2030, age);
    };
    CHECK(rapport(65) > 1.5);
    CHECK(rapport(17) == Approx(1.0));
    CHECK(rapport(65) > rapport(95));

    // Même risque du 1er janvier au 31 décembre, selon l'âge atteint.
    const MortalityParams& m = p.mortality;
    const Date ne_en_janvier = sys_days{1950y / January / 2}, ne_en_decembre = sys_days{1950y / December / 30};
    CHECK(m.annual_rate(Sex::Male, Diploma::None, ne_en_janvier, sys_days{2025y / June / 1}) ==
          m.annual_rate(Sex::Male, Diploma::None, ne_en_decembre, sys_days{2025y / June / 1}));
    CHECK(m.annual_rate(Sex::Male, Diploma::None, ne_en_janvier, sys_days{2025y / December / 31}) <
          m.annual_rate(Sex::Male, Diploma::None, ne_en_janvier, sys_days{2026y / January / 1}));
}

TEST_CASE("mortalité : la simulation applique le quotient du diplôme", "[fast][long][demographie][omp]") {
    // 8 000 hommes de 70 ans, moitié sans diplôme, moitié diplômés du supérieur, une année.
    const EngineParams p = testing::parametres_de_reference();
    constexpr std::uint32_t n = 8'000;
    Population pop{2020y};
    for (std::uint32_t i = 0; i < n; ++i) {
        const PersonId q = testing::add_person(pop, testing::add_household(pop), sys_days{1950y / July / 1}, std::nullopt, Sex::Male);
        testing::add_episode(pop, q, sys_days{1966y / July / 1}, std::nullopt, EpisodeState::Inactivity, Cents{0});
        pop.get_mut<persons::Diploma>()[q] = i % 2 == 0 ? Diploma::None : Diploma::Higher;
    }
    Transitions{p}.run(View<Transitions::access>{pop}, YearContext{2020y, rng::Seed{1}});
    std::array<double, 2> deces{};
    for (const PersonId q : pop.table<Persons>().row_ids()) {
        deces[q.value() % 2] += pop.get<persons::DeathDate>()[q] ? 1.0 : 0.0;
    }
    for (const std::size_t i : {0U, 1U}) {
        const double attendu = n / 2.0 * quotient(p.mortality.table.risque(Sex::Male, i == 0 ? Diploma::None : Diploma::Higher, 2020, 70));
        INFO((i == 0 ? "sans diplôme : " : "supérieur : ") << deces[i] << " décès, attendu " << attendu);
        CHECK(std::abs(deces[i] - attendu) < 4.0 * std::sqrt(attendu));  // quatre écarts types
    }
    CHECK(deces[0] > 1.3 * deces[1]);
}

TEST_CASE("fécondité : les taux de l'Insee retrouvés malgré les écarts selon le couple et le rang",
          "[fast][long][demographie]") {
    const EngineParams p = testing::parametres_de_reference();
    const FertilityParams& f = p.fertility;
    const auto couple = insee().part_en_couple();
    const double delai = static_cast<double>(f.min_gap.count()) / hazard::kDaysPerYear;
    double pire = 0.0;
    for (const int generation : {1950, 1965, 1980, 2000}) {
        // Femmes de la génération, par nombre d'enfants, comme si la vie en couple était tirée chaque année.
        std::array<double, 4> n{1.0, 0.0, 0.0, 0.0};
        for (int age = 15; age <= 50; ++age) {
            const int y = generation + age;
            const auto a = static_cast<std::size_t>(age - 15);
            const Date naissance = sys_days{Year{generation} / July / 1}, jour = sys_days{Year{y} / March / 1};
            const double taux = insee().naissances[static_cast<std::size_t>(std::clamp(y, 1962, 2070) - 1962)][a];
            const double exposees = 1.0 - delai * taux / (1.0 + f.p_twins);
            std::array<double, 4> accouchements{};
            double enfants = 0.0;
            for (std::uint32_t k = 0; k < 4; ++k) {
                accouchements[k] = n[k] * exposees * (couple[a] * f.annual_rate_at(naissance, jour, k, true) +
                                                      (1.0 - couple[a]) * f.annual_rate_at(naissance, jour, k, false));
                enfants += accouchements[k] * (1.0 + f.p_twins);
            }
            pire = std::max(pire, std::abs(enfants - taux));
            for (std::size_t k = 0; k < 3; ++k) {
                n[k] -= accouchements[k];
                n[k + 1] += accouchements[k];
            }
        }
    }
    CHECK(pire < 1e-9);
    const Date nee = sys_days{1995y / July / 1}, jour = sys_days{2025y / March / 1};
    CHECK(f.annual_rate_at(nee, jour, 1, true) == Approx(1.8 / 0.6 * f.annual_rate_at(nee, jour, 2, true)));
    CHECK(f.annual_rate_at(sys_days{1974y / July / 1}, jour, 0, true) == 0.0);  // 51 ans
}

TEST_CASE("population de départ : pyramide et situation conjugale de l'Insee", "[fast][long][demographie][omp]") {
    const Population pop = depart(12'000);
    const auto birth = pop.get<persons::BirthDate>();
    const auto death = pop.get<persons::DeathDate>();
    const auto sex = pop.get<persons::Sex>();
    // Par sexe et tranche de dix ans : personnes, mariées, en union libre, veuves.
    using Compte = std::array<double, 4>;
    std::array<std::array<Compte, 9>, 2> modele{}, publie{};
    std::vector<int> en_union(pop.size<Persons>(), 0);
    std::vector<std::optional<Date>> derniere(pop.size<Persons>());
    std::vector<bool> veuf(pop.size<Persons>(), false);
    for (const UnionId u : pop.table<Unions>().row_ids()) {
        const auto fin = pop.get<unions::End>()[u];
        for (const PersonId p : {pop.get<unions::PartnerA>()[u], pop.get<unions::PartnerB>()[u]}) {
            if (!fin) {
                en_union[p.value()] = pop.get<unions::MarriageDate>()[u] ? 1 : 2;
            } else if (!derniere[p.value()] || *fin > *derniere[p.value()]) {
                derniere[p.value()] = fin;
                veuf[p.value()] = pop.get<unions::EndReason>()[u] == UnionEndReason::Widowhood;
            }
        }
    }
    double vivants = 0.0, france = 0.0;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (death[p]) {
            continue;
        }
        vivants += 1.0;
        Compte& c = modele[sex_index(sex[p])][static_cast<std::size_t>(std::min(age_on(birth[p], pop.as_of()) / 10, 8))];
        c[0] += 1.0;
        c[1] += en_union[p.value()] == 1 ? 1.0 : 0.0;
        c[2] += en_union[p.value()] == 2 ? 1.0 : 0.0;
        c[3] += en_union[p.value()] == 0 && veuf[p.value()] ? 1.0 : 0.0;
    }
    for (std::size_t s = 0; s < 2; ++s) {
        for (std::size_t a = 0; a < SituationConjugale::kAges; ++a) {
            const auto& e = insee().situation.par_sexe[s][a];
            Compte& c = publie[s][std::min<std::size_t>(a / 10, 8)];
            c[0] += e.total();
            c[1] += e.maries;
            c[2] += e.union_libre;
            c[3] += e.veufs;
            france += e.total();
        }
    }
    // 28 000 personnes : une tranche en compte 1 000 à 2 000 (écart type de Poisson de 3 %, moins pour les
    // références, à position équirépartie). Tolérances : 10 % de la tranche, 3 points sur les parts ; 5 points
    // de 20 à 29 ans, où le modèle marie trop d'hommes de deux points environ : l'état du couple est tiré
    // selon l'âge de la femme (EAD-084).
    for (std::size_t s = 0; s < 2; ++s) {
        for (std::size_t k = 0; k < 9; ++k) {
            INFO((s == 0 ? "hommes de " : "femmes de ") << 10 * k << " ans");
            CHECK(modele[s][k][0] / vivants == Approx(publie[s][k][0] / france).epsilon(0.10));
            for (std::size_t j = 1; j < 4; ++j) {
                INFO("part " << j);
                CHECK(modele[s][k][j] / modele[s][k][0] == Approx(publie[s][k][j] / publie[s][k][0]).margin(k == 2 ? 0.05 : 0.03));
            }
        }
    }
}

TEST_CASE("population de départ : descendance, enfants adultes et veuvages", "[fast][long][demographie][omp]") {
    const Population pop = depart(12'000);
    const auto birth = pop.get<persons::BirthDate>();
    const auto death = pop.get<persons::DeathDate>();
    const auto sex = pop.get<persons::Sex>();
    const Date t0 = pop.as_of();

    // Descendance des femmes nées de 1945 à 1974, et ce que donnent les taux de l'Insee jusqu'en 2019.
    std::vector<std::uint32_t> enfants(pop.size<Persons>(), 0);
    std::size_t adultes_avec_parent = 0;
    for (const FiliationId f : pop.table<Filiations>().row_ids()) {
        const PersonId parent = pop.get<filiations::Parent>()[f], enfant = pop.get<filiations::Child>()[f];
        ++enfants[parent.value()];
        adultes_avec_parent += !death[enfant] && age_on(birth[enfant], t0) >= 25 ? 1U : 0U;
    }
    CHECK(adultes_avec_parent == 0);  // un adulte de 25 ans ou plus est d'un autre foyer
    double modele = 0.0, insee_ = 0.0, femmes = 0.0, sans = 0.0, nombreuses = 0.0;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const int g = static_cast<int>(year_of(birth[p]));
        if (death[p] || sex[p] != Sex::Female || g < 1945 || g > 1974) {
            continue;
        }
        femmes += 1.0;
        modele += enfants[p.value()];
        sans += enfants[p.value()] == 0 ? 1.0 : 0.0;
        nombreuses += enfants[p.value()] >= 3 ? 1.0 : 0.0;
        for (int a = 15; a <= 50 && g + a <= 2019; ++a) {
            insee_ += insee().naissances[static_cast<std::size_t>(std::max(g + a, 1962) - 1962)][static_cast<std::size_t>(a - 15)];
        }
    }
    // 5 800 femmes : écart type de la moyenne 0,017 enfant, soit 0,8 %. Tolérance de 4 %.
    REQUIRE(femmes > 5'000);
    CHECK(modele / insee_ == Approx(1.0).epsilon(0.04));
    // Insee, enquête Famille et logements 2011, femmes nées de 1946 à 1965 : 12 à 13,5 % sans enfant, 29 à
    // 31 % avec trois ou plus. Le modèle : 11 et 33 %.
    CHECK(sans / femmes == Approx(0.125).margin(0.03));
    CHECK(nombreuses / femmes == Approx(0.30).margin(0.05));

    // Un enfant sorti à sa majorité n'a pas de carrière.
    const auto episodes = group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>());
    std::size_t sortis = 0;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (death[p] == add_years(birth[p], years{18})) {
            ++sortis;
            CHECK(episodes[p].empty());
        }
    }
    CHECK(sortis > 1'000);

    // Âge moyen au veuvage des femmes de 65 ans ou plus : le mari est mort selon la mortalité de l'époque,
    // donc tard. Un décès uniforme sur la durée de l'union donnerait environ 50 ans.
    double age = 0.0, veuves = 0.0;
    for (const UnionId u : pop.table<Unions>().row_ids()) {
        const PersonId a = pop.get<unions::PartnerA>()[u];
        if (pop.get<unions::EndReason>()[u] == UnionEndReason::Widowhood && sex[a] == Sex::Female &&
            age_on(birth[a], t0) >= 65) {
            age += age_on(birth[a], *pop.get<unions::End>()[u]);
            veuves += 1.0;
        }
    }
    REQUIRE(veuves > 500);
    CHECK(age / veuves > 63.0);
    CHECK(age / veuves < 74.0);
}
