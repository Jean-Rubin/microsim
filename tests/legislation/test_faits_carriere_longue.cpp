// Faits de carrière longue donnés aux liquidations (J4 bis, tâche 3) : début d'activité, et
// trimestres de 2023 avant la réforme (carriere_longue.hpp).

#include "support/engine_support.hpp"
#include "support/population_gen.hpp"

#include "microsim/legislation/carriere_longue.hpp"
#include "microsim/legislation/droits_propres.hpp"
#include "microsim/population/population.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/table/group_index.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <optional>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using namespace microsim::testing;
using namespace std::chrono_literals;

constexpr Date le(int annee, unsigned mois, unsigned jour) {
    return std::chrono::sys_days{std::chrono::year{annee} / std::chrono::month{mois} / std::chrono::day{jour}};
}

struct Episode {
    Date debut;
    EpisodeState etat;
};

/// Personne qui enchaîne ces épisodes, dont le dernier est en cours.
PersonId personne(Population& pop, Date naissance, const std::vector<Episode>& episodes) {
    const PersonId p = add_person(pop, add_household(pop), naissance);
    for (std::size_t i = 0; i < episodes.size(); ++i) {
        add_episode(pop, p, episodes[i].debut,
                    i + 1 < episodes.size() ? std::optional{episodes[i + 1].debut} : std::nullopt, episodes[i].etat,
                    is_employment(episodes[i].etat) ? Cents{1'800'000} : Cents{0});
    }
    return p;
}

/// Droits de toute la carrière, jusqu'au 31 décembre 2023.
Population rejouee(Population pop) {
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, reference_legislation(), DepartureParams{},
                            rng::Seed{3}, rng::Replication{0});
    REQUIRE(r.has_value());
    return std::move(*r);
}

class Faits {
public:
    explicit Faits(const Population& pop)
        : ep_de_{group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>())},
          rg_de_{group_by<droits_rg::Person>(pop.table<DroitsRg>(), pop.size<Persons>())},
          fp_de_{group_by<droits_fp::Person>(pop.table<DroitsFp>(), pop.size<Persons>())},
          points_de_{group_by<droits_agirc_arrco::Person>(pop.table<DroitsAgircArrco>(), pop.size<Persons>())},
          familles_{familles(pop)},
          faits{.birth = pop.get<persons::BirthDate>(),
                .debut_activite = pop.get<persons::DebutActivite>(),
                .dr = {pop.get<droits_rg::Year>(), pop.get<droits_rg::SalairePorteAuCompte>(),
                       pop.get<droits_rg::TrimestresCotises>(), pop.get<droits_rg::TrimestresAssimiles>()},
                .droits_de = rg_de_,
                .aa = {pop.get<droits_agirc_arrco::PointsTranche1>(), pop.get<droits_agirc_arrco::PointsTranche2>()},
                .points_de = points_de_,
                .familles = familles_,
                .publics = {.fp = {pop.get<droits_fp::Year>(), pop.get<droits_fp::Traitement>(),
                                   pop.get<droits_fp::JoursSedentaires>(), pop.get<droits_fp::JoursActifs>(),
                                   pop.get<droits_fp::Trimestres>()},
                            .lignes_de = fp_de_,
                            .ep = {pop.get<episodes::Start>(), pop.get<episodes::End>(), pop.get<episodes::State>(),
                                   pop.get<episodes::Wage>()},
                            .episodes_de = ep_de_,
                            .versant = pop.get<persons::Versant>(),
                            .depart = pop.get<persons::DateDepart>()}} {}
    Faits(const Faits&) = delete;
    Faits& operator=(const Faits&) = delete;

private:
    GroupIndex<PersonId, EpisodeId> ep_de_;
    GroupIndex<PersonId, DroitsRgId> rg_de_;
    GroupIndex<PersonId, DroitsFpId> fp_de_;
    GroupIndex<PersonId, DroitsAgircArrcoId> points_de_;
    FamillesRg familles_;

public:
    FaitsDroitsPropres faits;
};

constexpr auto kPrive = EpisodeState::EmploymentPrivate;
constexpr auto kPublic = EpisodeState::EmploymentFpSedentaire;
constexpr auto kChomage = EpisodeState::UnemploymentCompensated;

TEST_CASE("Clause de sauvegarde : trimestres de 2023, compte d'un effet au 1er août", "[fast][legislation][carriere_longue]") {
    Population pop{2024y};
    const Date debut = le(1981, 1, 1);
    const PersonId prive = personne(pop, le(1963, 10, 20), {{debut, kPrive}});
    const PersonId premier = personne(pop, le(1961, 9, 1), {{debut, kPrive}});
    const PersonId trop_vieux = personne(pop, le(1961, 8, 31), {{debut, kPrive}});
    const PersonId trop_jeune = personne(pop, le(1964, 1, 1), {{debut, kPrive}});
    const PersonId tardif = personne(pop, le(1963, 10, 20), {{le(1990, 1, 1), kPrive}});
    const PersonId chomeur = personne(pop, le(1962, 5, 5), {{debut, kPrive}, {le(2022, 1, 1), kChomage}});
    const PersonId agent = personne(pop, le(1962, 5, 5), {{debut, kPrive}, {le(1995, 1, 1), kPublic}});
    const PersonId retabli = personne(pop, le(1962, 5, 5), {{debut, kPrive}, {le(2023, 3, 1), kPublic}});
    const PersonId arrive = personne(pop, le(1962, 5, 5),
                                     {{debut, kPrive}, {le(2022, 1, 1), EpisodeState::Inactivity}, {le(2023, 8, 1), kPublic}});
    // Parti à 60 ans pour carrière longue, le 1er avril 2023, puis salarié de nouveau.
    const PersonId cumulant = personne(pop, le(1962, 5, 5),
                                       {{debut, kPrive}, {le(2023, 4, 1), EpisodeState::Retirement}, {le(2023, 4, 15), kPrive}});
    pop = rejouee(std::move(pop));
    const Faits f{pop};
    CarrieresLongues longues = f.faits.carrieres_longues();

    const auto annee_2023 = [&](PersonId p, Date effet, std::optional<Date> depart = std::nullopt) {
        const std::array demandes{DemandeCarriereLongue{.person = p, .effet = effet, .depart = depart}};
        REQUIRE(longues.compter_2023(reference_legislation(), demandes).has_value());
        CHECK(longues[p].debut == pop.get<persons::DebutActivite>()[p]);
        return longues[p].annee_2023;
    };
    const auto t = [](int cotises, int assimiles) {
        return std::optional{TrimestresAnnee{Trimestres{cotises}, Trimestres{assimiles}}};
    };
    const Date effet = le(2023, 9, 1);

    // Un semestre à 18 000 € par an en valide quatre (R. 351-9 : le salaire, pas les mois).
    CHECK(annee_2023(prive, effet) == t(4, 0));
    CHECK(annee_2023(prive, le(2025, 11, 1)) == t(4, 0));
    CHECK(annee_2023(premier, effet) == t(4, 0));
    // Parti le 1er avril : un trimestre civil, 4 438 €, soit deux trimestres de 1 690,50 €.
    CHECK(annee_2023(prive, effet, le(2023, 4, 1)) == t(2, 0));
    CHECK(annee_2023(prive, effet, le(2022, 12, 1)) == t(0, 0));
    // De même pour un départ qui a eu lieu, que la demande ne rappelle pas : son emploi de
    // retraité ne compte pas.
    CHECK(annee_2023(cumulant, effet) == t(2, 0));
    CHECK(annee_2023(cumulant, effet, le(2023, 4, 1)) == t(2, 0));
    // Hors de la clause : effet d'avant la réforme, génération, pas de début d'activité.
    CHECK(annee_2023(prive, le(2023, 8, 1)) == std::nullopt);
    CHECK(annee_2023(trop_vieux, effet) == std::nullopt);
    CHECK(annee_2023(trop_jeune, effet) == std::nullopt);
    CHECK(annee_2023(tardif, effet) == std::nullopt);
    // Chômage jusqu'au 30 juin : 181 jours, un trimestre assimilé pour cinquante.
    CHECK(annee_2023(chomeur, effet) == t(0, 3));
    // Services publics jusqu'au 31 juillet : 212 jours, deux trimestres et 32 jours négligés.
    CHECK(annee_2023(agent, effet) == t(2, 0));
    // Rétablis au régime général : deux mois d'emploi privé, un trimestre ; 153 jours de
    // services, deux (un seul au 30 juin : 122 jours).
    CHECK(annee_2023(retabli, effet) == t(3, 0));
    CHECK(annee_2023(arrive, effet) == t(0, 0));

    // Un appel remplace le précédent.
    const std::array deux{DemandeCarriereLongue{.person = agent, .effet = effet},
                          DemandeCarriereLongue{.person = chomeur, .effet = effet}};
    REQUIRE(longues.compter_2023(reference_legislation(), deux).has_value());
    CHECK(longues[agent].annee_2023 == t(2, 0));
    CHECK(longues[chomeur].annee_2023 == t(0, 3));
    CHECK(longues[prive].annee_2023 == std::nullopt);
}

TEST_CASE("Clause de sauvegarde : cas C11 jusqu'aux pensions propres", "[fast][legislation][carriere_longue]") {
    // Né le 20 octobre 1963, débuts à la fin de 1981 : avant 20 ans, pas avant 18. Il a ses 168
    // trimestres cotisés avant la réforme, et part à 60 ans le 1er novembre 2023. La règle
    // nouvelle demande 60 ans et 3 mois.
    Population pop{2024y};
    const PersonId salarie = personne(pop, le(1963, 10, 20), {{le(1981, 10, 1), kPrive}});
    const PersonId agent = personne(pop, le(1963, 10, 20), {{le(1981, 10, 1), kPrive}, {le(1984, 1, 1), kPublic}});
    // 1981 à 1983 en moins : dix trimestres de moins, et plus de début avant 20 ans.
    const PersonId sans = personne(pop, le(1963, 10, 20), {{le(1984, 1, 1), kPrive}});
    pop = rejouee(std::move(pop));
    CHECK(pop.get<persons::DebutActivite>()[salarie] == DebutAvant::Ans20);
    CHECK(pop.get<persons::DebutActivite>()[agent] == DebutAvant::Ans20);
    const Faits f{pop};

    const Date effet = le(2023, 11, 1);
    const std::vector<DepartEnRetraite> departs{
        {.person = salarie, .effet_public = std::nullopt, .effet_rg = effet},
        {.person = agent, .effet_public = effet, .effet_rg = effet},
        {.person = sans, .effet_public = std::nullopt, .effet_rg = effet}};
    const ResultatLiquidations r = liquider_droits_propres(reference_legislation(), f.faits, departs);
    REQUIRE(r.pensions.size() == 3);
    CHECK(r.pensions[0].valide);
    CHECK(r.pensions[0].rg.base == r.pensions[0].rg.base_taux_plein);
    CHECK(r.pensions[1].valide);
    REQUIRE(r.pensions[1].publique.has_value());
    CHECK(r.pensions[1].publique->montants.base == r.pensions[1].publique->montants.base_taux_plein);
    CHECK_FALSE(r.pensions[2].valide);
    REQUIRE(r.echecs.size() == 1);
    CHECK(r.echecs[0].echec == LegislationFailure{sans, LegislationError::DroitNonOuvert});

    // Un mois plus tôt, il n'a pas 60 ans.
    const std::vector<DepartEnRetraite> trop_tot{{.person = salarie, .effet_public = std::nullopt, .effet_rg = le(2023, 10, 1)},
                                                 {.person = agent, .effet_public = le(2023, 10, 1), .effet_rg = std::nullopt}};
    CHECK(liquider_droits_propres(reference_legislation(), f.faits, trop_tot).echecs.size() == 2);
}

}  // namespace
