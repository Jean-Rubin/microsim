// Cibles de J5 (tâche 1) : chargement, erreurs de format, protocole figé. Valeurs attendues :
// docs/sources-J5.md, § 6 et 7. Le protocole est vérifié ici pour qu'une ligne déplacée du calage
// vers la validation, ou l'inverse, ne passe pas inaperçue.

#include "microsim/calibration/moments.hpp"
#include "microsim/engine/alignment.hpp"
#include "microsim/engine/alignment_targets.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace {

using namespace microsim;

const std::filesystem::path kCibles = std::filesystem::path{MICROSIM_PARAMS_DIR} / "cibles";

std::vector<Moment> charger(std::string_view nom) {
    auto r = charger_moments(kCibles / nom);
    if (!r) {
        FAIL(r.error().fichier << ":" << r.error().ligne << " " << r.error().message);
    }
    return *std::move(r);
}

const std::vector<Moment>& moments() {
    static const std::vector<Moment> m = charger("moments.csv");
    return m;
}

const Moment& trouver(std::string_view nom, int annee, std::optional<Sex> sexe, int age_min, int age_max) {
    const auto it = std::ranges::find_if(moments(), [&](const Moment& m) {
        return m.nom == nom && m.annee == Year{annee} && m.sexe == sexe && m.age_min == age_min &&
               m.age_max == age_max;
    });
    if (it == moments().end()) {
        FAIL("moment absent : " << nom << " " << annee);
    }
    return *it;
}

std::expected<std::vector<Moment>, MomentsLoadError> lire(const std::string& contenu) {
    const auto chemin = std::filesystem::temp_directory_path() / "microsim_test_moments.csv";
    std::ofstream{chemin, std::ios::binary} << contenu;
    auto r = charger_moments(chemin);
    std::filesystem::remove(chemin);
    return r;
}

}  // namespace

TEST_CASE("moments : valeurs publiées, unités et usages", "[fast][calibration]") {
    const Moment& t = trouver("taux_retraites", 2024, Sex::Female, 62, 62);
    CHECK(t.usage == UsageMoment::Validation);
    CHECK(std::holds_alternative<Taux>(t.valeur));
    CHECK(t.tolerance == ValeurMoment{Taux{3'000}});

    CHECK(trouver("age_conjoncturel_depart", 2024, std::nullopt, 0, 120).valeur ==
          ValeurMoment{CentiAnnees{6'295}});
    CHECK(trouver("pension_mediane", 2020, Sex::Male, 0, 120).valeur == ValeurMoment{Cents{174'500}});
    CHECK(trouver("duree_validee_retraites", 2020, Sex::Female, 67, 67).valeur ==
          ValeurMoment{CentiTrimestres{15'840}});
    CHECK(trouver("taux_emploi", 2025, Sex::Male, 60, 64).valeur == ValeurMoment{Taux{45'400}});
    CHECK(trouver("trimestres_cotises", 2012, Sex::Female, 50, 50).valeur ==
          ValeurMoment{CentiTrimestres{7'730}});
}

TEST_CASE("moments : hommes retraités à 60 et 61 ans, sans les régimes absents du modèle", "[fast][calibration]") {
    // Modification du 1er janvier 2027 (docs/sources-J5.md, § 7) : taux du COR (millièmes de point) × (1 − retraités de
    // six régimes ÷ retraités de tous les régimes), arrondi au centième de point. DREES, EACR, hommes.
    struct Cellule {
        int annee;
        int age;
        double cor;
        double absents;
        double tous;
    };
    for (const Cellule& c : {Cellule{2021, 60, 22'870, 23'777, 95'124}, Cellule{2022, 60, 21'150, 20'896, 88'226},
                             Cellule{2023, 60, 19'740, 19'141, 85'037}, Cellule{2024, 60, 12'010, 17'200, 53'399},
                             Cellule{2021, 61, 34'220, 25'521, 139'951}, Cellule{2022, 61, 32'610, 24'267, 134'899},
                             Cellule{2023, 61, 27'920, 21'440, 115'984}, Cellule{2024, 61, 26'880, 19'723, 116'076}}) {
        INFO(c.annee << ", " << c.age << " ans");
        const Moment& m = trouver("taux_retraites", c.annee, Sex::Male, c.age, c.age);
        const auto attendu = static_cast<std::int32_t>(10.0 * std::round(c.cor * (1.0 - c.absents / c.tous) / 10.0));
        CHECK(m.valeur == ValeurMoment{Taux{attendu}});
        CHECK(m.tolerance == ValeurMoment{Taux{3'000}});
        CHECK(m.usage == (c.annee == 2024 ? UsageMoment::Validation : UsageMoment::CalageAbc));
    }
    // Les autres cellules restent celles du COR : femmes, et hommes dès 62 ans.
    CHECK(trouver("taux_retraites", 2021, Sex::Male, 62, 62).source ==
          trouver("taux_retraites", 2021, Sex::Female, 60, 60).source);
}

TEST_CASE("moments : protocole figé", "[fast][calibration]") {
    std::map<UsageMoment, int> lignes;
    for (const Moment& m : moments()) {
        ++lignes[m.usage];
        INFO(m.nom << " " << static_cast<int>(m.annee));
        switch (m.usage) {
            case UsageMoment::CalageAbc:
                // 2020 exclue : confinement, et départs de T0 (docs/sources-J5.md, § 8).
                CHECK((m.annee >= Year{2021} && m.annee <= Year{2023}));
                break;
            case UsageMoment::CalagePopulation:
            case UsageMoment::CalageDirect:
                CHECK(m.annee <= Year{2023});
                break;
            case UsageMoment::Projection:
                CHECK(m.annee > Year{2025});
                break;
            case UsageMoment::Entree:
            case UsageMoment::Validation:
                break;
        }
    }
    CHECK(lignes[UsageMoment::Entree] == 36);
    CHECK(lignes[UsageMoment::CalagePopulation] == 81);
    CHECK(lignes[UsageMoment::CalageAbc] == 75);
    CHECK(lignes[UsageMoment::CalageDirect] == 14);
    CHECK(lignes[UsageMoment::Validation] == 123);
    CHECK(lignes[UsageMoment::Projection] == 8);

    // Tout moment calé par l'ABC a sa validation après 2023.
    for (const Moment& m : moments()) {
        if (m.usage != UsageMoment::CalageAbc) {
            continue;
        }
        INFO(m.nom);
        CHECK(trouver(m.nom, 2024, m.sexe, m.age_min, m.age_max).usage == UsageMoment::Validation);
    }
}

TEST_CASE("moments : population et solde migratoire de l'Insee", "[fast][calibration]") {
    std::map<int, Count> population;
    std::map<int, Count> solde;
    for (const Moment& m : charger("population_insee.csv")) {
        CHECK(m.usage == UsageMoment::Entree);
        auto& somme = m.nom == "solde_migratoire" ? solde : population;
        somme[static_cast<int>(m.annee)] += std::get<Count>(m.valeur);
    }
    // Total publié, à l'arrondi des tranches près (une demi-personne par tranche).
    const Count ecart2020 = population[2020] - Count{67'439'393};
    CHECK((ecart2020 >= Count{-20} && ecart2020 <= Count{20}));
    CHECK(population.size() == 4);
    CHECK(solde[2026] == Count{150'000});
    CHECK(solde[2025] == Count{176'000});
    CHECK(solde[2022] == Count{270'777});  // total seul, sans détail par âge
}

TEST_CASE("cibles démographiques : table de l'Insee lue par charger_cibles", "[fast][calibration]") {
    const auto r = charger_cibles(kCibles / "demographie_insee.csv");
    REQUIRE(r.has_value());
    CHECK(check_alignment(AlignmentParams{.theta = {}, .targets = *r}) == std::nullopt);

    // Espérance de vie à 60 ans recalculée à partir des quotients, contre celle que publie l'Insee.
    // L'âge atteint 61 commence en moyenne à 60 ans et demi : on ajoute la demi-année.
    for (const int annee : {2024, 2030, 2050}) {
        for (const Sex sexe : {Sex::Male, Sex::Female}) {
            std::array<double, kMaxAlignmentAge + 1> q{};
            for (const TargetBand& b : *r) {
                if (b.year == Year{annee} && b.sex == sexe && b.event == DemographicEvent::Death) {
                    q.at(static_cast<std::size_t>(b.age_min)) = std::get<TargetRate>(b.value).per_head;
                }
            }
            double survie = 1.0;
            double esperance = 0.5;
            for (std::size_t age = 61; age < q.size(); ++age) {
                esperance += survie * (1.0 - q.at(age) / 2.0);
                survie *= 1.0 - q.at(age);
            }
            const auto publiee = std::get<CentiAnnees>(trouver("esperance_vie_60", annee, sexe, 60, 60).valeur);
            INFO(annee << " " << esperance);
            CHECK(esperance == Catch::Approx(static_cast<double>(publiee.value()) / 100.0).margin(0.15));
        }
    }
}

TEST_CASE("moments : lignes refusées", "[fast][calibration]") {
    const std::string ok = "calage_abc;x;2022;femme;60;64;part;100;10;source\n";
    REQUIRE(lire(ok).has_value());

    const auto refuse = [](const std::string& contenu, std::size_t ligne, std::string_view message) {
        const auto r = lire(contenu);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().ligne == ligne);
        CHECK(r.error().message.contains(message));
    };
    refuse("calage;x;2022;femme;60;64;part;100;10;s\n", 1, "usage");
    refuse("validation;;2022;femme;60;64;part;100;10;s\n", 1, "moment absent");
    refuse("validation;x;22;femme;60;64;part;100;10;s\n", 1, "année");
    refuse("validation;x;2022;f;60;64;part;100;10;s\n", 1, "sexe");
    refuse("validation;x;2022;femme;64;60;part;100;10;s\n", 1, "âges");
    refuse("validation;x;2022;femme;60;121;part;100;10;s\n", 1, "âges");
    refuse("validation;x;2022;femme;60;64;euros;100;10;s\n", 1, "unité");
    refuse("validation;x;2022;femme;60;64;part;1.5;10;s\n", 1, "unité");
    refuse("validation;x;2022;femme;60;64;part;100;0;s\n", 1, "tolérance");
    refuse("validation;x;2022;femme;60;64;part;100;10;\n", 1, "source");
    refuse("validation;x;2022;femme;60;64;part;100;10\n", 1, "champs");
    // La même cellule ne sert pas à la fois au calage et à la validation.
    refuse(ok + "# commentaire\nvalidation;x;2022;femme;60;64;part;100;10;s\n", 3, "déjà déclaré pour");
    refuse(ok + "validation;x;2024;femme;60;64;centimes;100;10;s\n", 2, "autre unité");
    CHECK(charger_moments("absent.csv").error().ligne == 0);
}
