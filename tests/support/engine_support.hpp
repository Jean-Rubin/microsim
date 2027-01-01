#pragma once

// Outils de test du moteur temporel (tâche 6).

#include "microsim/calibration/moments.hpp"
#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/engine/transition_params.hpp"
#include "microsim/population/acces_emploi.hpp"
#include "microsim/legislation/avpf.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/baremes_transitions.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/native_backend.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/macro/hypotheses.hpp"
#include "microsim/population/population.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/synthetic.hpp"
#include "microsim/population/synthetic_params.hpp"
#include "microsim/table/group_index.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

namespace microsim::testing {

/// Hypothèses macro des tests : inflation 1,5 % et croissance réelle du salaire
/// moyen 0,7 % par an à partir de 2021. Valeurs de TEST, choisies non nulles pour
/// exercer la conversion en euros courants ; ce ne sont pas celles du COR.
inline macro::HypothesesMacro test_hypotheses() {
    return macro::HypothesesMacro{Year{2020}, {macro::Palier{Year{2021}, Taux{1'500}, Taux{700}}}};
}

/// Hypothèses du scénario de référence du COR (params/hypotheses_macro.csv).
inline macro::HypothesesMacro cor_hypotheses() {
    auto h = macro::charger_hypotheses(std::filesystem::path{MICROSIM_PARAMS_DIR} / "hypotheses_macro.csv");
    REQUIRE(h.has_value());
    return std::move(*h);
}

/// Versants et primes des tests : parts rondes, stables quand params/fonction_publique.csv
/// change. 40 % au SRE ; primes de 25 % au SRE et de 20 % à la CNRACL.
inline legislation::PartsFp test_parts_fp() {
    return legislation::PartsFp::uniformes(Taux{40'000}, Taux{25'000}, Taux{20'000});
}

/// Législation des tests : barèmes publiés de legislation/baremes et des carrières longues
/// (params/), prolongés de 1901 à 2100 par des hypothèses macro (test_hypotheses() par défaut, stables
/// quand le fichier du COR change), backend Catala par défaut.
/// Non copiable : le contexte pointe sur ses propres membres.
template <class Backend>
class BasicTestLegislation {
public:
    explicit BasicTestLegislation(legislation::ReformeRg reforme = {},
                                  const macro::HypothesesMacro& hypotheses = test_hypotheses(),
                                  legislation::ReformeAgircArrco reforme_aa = {},
                                  legislation::ReformeAspa reforme_aspa = {}, legislation::ReformeFp reforme_fp = {},
                                  legislation::ReformeCumul reforme_cumul = {})
        : indices_{hypotheses, Year{1900}, Year{2100}},
          backend_{baremes(indices_), std::move(reforme), reforme_aa, reforme_aspa, reforme_fp, reforme_cumul},
          ctx_{legislation::LegislationBackendRef{backend_}, &indices_, test_parts_fp(), nullptr, &avpf_} {}
    BasicTestLegislation(const BasicTestLegislation&) = delete;
    BasicTestLegislation& operator=(const BasicTestLegislation&) = delete;

    [[nodiscard]] const legislation::ContexteRg& context() const noexcept { return ctx_; }
    [[nodiscard]] const legislation::BaremesRg& baremes_du_test() const noexcept { return backend_.baremes(); }

private:
    static legislation::BaremesRg baremes(const macro::IndicesMacro& indices) {
        auto publies = legislation::charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
        REQUIRE(publies.has_value());
        const std::filesystem::path params{MICROSIM_PARAMS_DIR};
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
        auto b = legislation::baremes_depuis_hypotheses(*publies, indices, Year{1901}, Year{2100});
        REQUIRE(b.has_value());
        return std::move(*b);
    }

    macro::IndicesMacro indices_;
    Backend backend_;
    legislation::AvpfParams avpf_;
    legislation::ContexteRg ctx_;
};

using TestLegislation = BasicTestLegislation<legislation::CatalaBackend>;
using NativeTestLegislation = BasicTestLegislation<legislation::NativeBackend>;

/// Législation de référence des tests, construite une fois.
inline const TestLegislation& legislation_de_reference() {
    static const TestLegislation l;
    return l;
}
inline const legislation::ContexteRg& reference_legislation() { return legislation_de_reference().context(); }

/// Liens entre parents et enfants d'une population (trimestres pour enfants).
inline legislation::FamillesRg familles(const Population& pop) {
    return legislation::FamillesRg{legislation::FamillesColumns{
        pop.get<persons::Sex>(), pop.get<persons::BirthDate>(), pop.get<persons::DeathDate>(),
        pop.get<filiations::Parent>(), pop.get<filiations::Child>(), pop.get<filiations::Upbringing>(),
        pop.get<persons::RangAvpf>(), pop.get<persons::Inaptitude>(), pop.get<persons::DebutInaptitude>()}};
}

/// Trimestres pour enfants d'une personne, pour une pension à la date `effet`.
inline legislation::MajorationsEnfantsRg majorations_enfants(const legislation::ContexteRg& ctx,
                                                             const legislation::FamillesRg& f, PersonId p,
                                                             Date effet) {
    legislation::LotEnfantsRg lot;
    lot.ajouter(f, p, effet);
    REQUIRE(lot.executer(ctx).has_value());
    return lot.total(0);
}

/// Population synthétique générée puis rejouée avec la législation de référence. `params` ne sert qu'au
/// rejeu : les carrières passées suivent les lois par défaut, même si le test arrête le marché du travail.
inline Population replayed_population(rng::Seed seed, std::uint32_t households, const EngineParams& params = {},
                                      rng::Replication replication = rng::Replication{0}) {
    SyntheticParams sp;
    sp.households = households;
    auto generated = generate_synthetic_population(seed, sp, {}, {}, replication);
    REQUIRE(generated.has_value());
    auto replayed = rejouer_droits(std::move(*generated), reference_legislation(), params, seed, replication);
    REQUIRE(replayed.has_value());
    return std::move(*replayed);
}

/// Ce que le rejeu écrit, retiré ; restent les épisodes, et avec eux les départs passés, à rejouer
/// tels quels.
inline PopulationBeforeReplay sans_droits(Population pop) {
    pop.table<DroitsRg>() = {};
    pop.table<DroitsAgircArrco>() = {};
    pop.table<DroitsFp>() = {};
    pop.table<Pensions>() = {};
    pop.table<DroitsReversion>() = {};
    pop.table<Allocations>() = {};
    pop.table<ReductionsCumul>() = {};
    pop.table<DroitsCumul>() = {};
    std::ranges::fill(pop.get_mut<persons::PlannedRetirement>(), std::nullopt);
    std::ranges::fill(pop.get_mut<persons::PlannedEffetRg>(), std::nullopt);
    std::ranges::fill(pop.get_mut<persons::PlannedProgressive>(), std::nullopt);
    std::ranges::fill(pop.get_mut<persons::Versant>(), std::nullopt);
    std::ranges::fill(pop.get_mut<persons::DebutActivite>(), std::nullopt);
    return PopulationBeforeReplay{std::move(pop)};
}

/// Retire l'emploi après le départ : la retraite redevient absorbante.
inline void sans_emploi_de_retraite(EngineParams& p) {
    p.cumul_emploi.reprise_annual_rates.fill(0.0);
    p.cumul_emploi.arret_annual_rates.fill(0.0);
}

/// Paramètres sans aucun événement : ni décès, ni naissance, ni transition, ni
/// emploi après le départ, et multiplicateurs neutres. Les tests ajoutent les risques qu'ils étudient.
inline EngineParams quiet_params() {
    EngineParams p;
    p.mortality.gompertz_a = {0.0, 0.0};
    p.fertility.annual_rate = 0.0;
    for (auto& row : p.labour.annual_rates) {
        row.fill(0.0);
    }
    p.labour.age_multiplier.fill(1.0);
    p.labour.acces_prive_diplome.fill(1.0);
    p.labour.perte_diplome.fill(1.0);
    p.labour.acces_public = {{{1.0, 1.0, 1.0}, {1.0, 1.0, 1.0}}};
    p.labour.acces_public_tardif = 1.0;
    p.labour.inactivite_sexe.fill(1.0);
    sans_emploi_de_retraite(p);
    return p;
}

/// Paramètres du scénario de référence : l'accès à l'emploi est réglé sur les taux observés. Sans
/// ce réglage (`EngineParams{}`), presque tout le monde travaille.
inline EngineParams parametres_de_reference() {
    static const EngineParams p = [] {
        const auto taux = charger_taux_emploi(std::filesystem::path{MICROSIM_PARAMS_DIR} / "taux_emploi.csv");
        REQUIRE(taux.has_value());
        EngineParams e;
        const auto demographie = charger_demographie(std::filesystem::path{MICROSIM_PARAMS_DIR} / "demographie");
        REQUIRE(demographie.has_value());
        e.labour.acces = regler_acces(*taux, e.labour, e.diplomes, maternites(*demographie, e));
        brancher_demographie(e, *demographie);
        return e;
    }();
    return p;
}

/// Les mêmes, avec l'immigration nette que donne le solde publié par l'Insee.
inline EngineParams parametres_avec_immigration() {
    EngineParams p = parametres_de_reference();
    const auto cibles = charger_moments(std::filesystem::path{MICROSIM_PARAMS_DIR} / "cibles/population_insee.csv");
    REQUIRE(cibles.has_value());
    auto f = flux_migratoires(*cibles, Year{2020});
    REQUIRE(f.has_value());
    p.immigration.flux = std::move(*f);
    return p;
}

/// Trajectoire d'une personne : date de décès et épisodes (début, fin, état, salaire).
struct Trajectory {
    std::optional<Date> death;
    std::vector<std::tuple<Date, std::optional<Date>, EpisodeState, Cents>> episodes;

    friend bool operator==(const Trajectory&, const Trajectory&) = default;
};

inline std::vector<Trajectory> trajectories(const Population& pop) {
    const auto groups = group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>());
    std::vector<Trajectory> out(pop.size<Persons>());
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        Trajectory& t = out[p.value()];
        t.death = pop.get<persons::DeathDate>()[p];
        for (const EpisodeId e : groups[p]) {
            t.episodes.emplace_back(pop.get<episodes::Start>()[e], pop.get<episodes::End>()[e],
                                    pop.get<episodes::State>()[e], pop.get<episodes::Wage>()[e]);
        }
    }
    return out;
}

}  // namespace microsim::testing
