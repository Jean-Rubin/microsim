// Bancs d'essai du backend Catala (tâche 12, SPEC.md § 7.4) ; méthode et
// résultats dans docs/mesures-catala-J1.md.
//
// Entrées réelles : une population synthétique (MICROSIM_BENCH_HOUSEHOLDS foyers,
// 2 820 par défaut, soit environ 10⁴ personnes) est générée puis rejouée ; un
// décorateur enregistre les lots que le rejeu envoie au backend (acquisitions
// de toutes les années passées, liquidations des retraités et de la
// planification des départs, revalorisations). Les bancs rejouent ces lignes.
//
// Familles de bancs :
//   Acquisition/<lot>, Liquidation/<lot>, Service/<lot> : coût par appel, selon la
//     taille du lot (effet de catala_do et de catala_free_all) ;
//   Liquidation_classe/<classe> : par longueur de carrière et par statut ;
//   *_etape/<étape> : découpage de l'adaptateur (vide, entrées, entrées + champ
//     d'application, complet) ; les différences donnent chaque part ;
//   Liquidation_free/<lignes>, Acquisition_free/<lignes> : fréquence de
//     catala_free_all ;
//   Liquidation_threads : N threads (verrou du runtime, ou runtime corrigé selon
//     la construction : preset bench-patch) ;
//   *_contexte/<k> : leviers absents, fournis aux valeurs par défaut, réforme ;
//   Decote_etape/<étape>, Sam_etape/<étape> : borne native (DecoteRg et SamRg
//     contre int64).
// Construction bench-count : compteurs d'allocation du runtime par ligne.

#include "bench_support.hpp"
#include "catala_backend_rows.hpp"
#include "catala_glue.hpp"
#include "native_rules.hpp"

#include "microsim/engine/transition_params.hpp"
#include "microsim/legislation/decote_rg.hpp"
#include "microsim/legislation/sam_rg.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/synthetic.hpp"
#include "microsim/population/synthetic_params.hpp"

#include <benchmark/benchmark.h>
#include <omp.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#if MICROSIM_CATALA_COUNT_ALLOCS
extern "C" void microsim_catala_alloc_counters(unsigned long* calls, unsigned long* bytes, unsigned long* blocks);
#endif

namespace {

using namespace microsim;
using namespace microsim::legislation;
using namespace microsim::bench;
namespace ld = microsim::legislation::detail;

// --- Législations -----------------------------------------------------------------------

const BenchLegislation& reference() {
    static const BenchLegislation l;
    return l;
}

/// Les leviers fournis à la valeur du droit en vigueur : mêmes résultats que reference()
/// (vérifié au démarrage), coût des `contexte` isolé. Absents : l'âge d'annulation de la décote, son
/// coefficient et le nombre d'années du salaire moyen, qui dépendent de la génération et de l'effet.
ReformeRg leviers_par_defaut() {
    ReformeRg r;
    r.heures_smic_par_trimestre = std::chrono::hours{150};
    r.jours_chomage_par_trimestre = Jours{50};
    r.trimestres_max_par_annee = Trimestres{4};
    r.decalage_age_ouverture_droits = std::chrono::months{0};
    r.decalage_aod_nes_a_partir_du = Date{std::chrono::year{1800} / 1 / 1};
    r.decalage_aod_effet_a_partir_du = Date{std::chrono::year{1800} / 1 / 1};
    r.decalage_duree_requise = Trimestres{0};
    r.taux_plein = Taux{50'000};
    r.taux_surcote_par_trimestre = Taux{1'250};
    r.age_ouverture_surcote_parentale = std::chrono::months{63 * 12};
    r.anticipation_surcote_parentale = std::chrono::months{12};
    r.taux_maximum_pension = Taux{50'000};
    r.nombre_enfants_majoration_pension = NombreEnfants{3};
    r.taux_majoration_enfants = Taux{10'000};
    r.reduction_annees_sam_un_enfant = std::chrono::years{1};
    r.reduction_annees_sam_plusieurs_enfants = std::chrono::years{2};
    r.reversion_effet_a_partir_du = Date{std::chrono::year{1800} / 1 / 1};
    r.plafond_ressources_reversion = PlafondRessources::Applique;
    r.taux_reversion = Taux{54'000};
    r.age_reversion = std::chrono::months{55 * 12};
    r.heures_smic_plafond_reversion = std::chrono::hours{2'080};
    r.coefficient_menage_reversion = Taux{160'000};
    r.abattement_activite_reversion = Taux{30'000};
    r.taux_majoration_reversion = Taux{11'100};
    r.sous_indexation = Taux{0};
    return r;
}

const BenchLegislation& defaults() {
    static const BenchLegislation l{leviers_par_defaut()};
    return l;
}

/// Réforme de scenarios/aod_plus_1an.toml (tâche 11).
const BenchLegislation& aod_plus_1an() {
    static const BenchLegislation l{[] {
        ReformeRg r;
        r.decalage_age_ouverture_droits = std::chrono::months{12};
        r.decalage_aod_nes_a_partir_du = Date{std::chrono::year{1965} / 1 / 1};
        r.decalage_aod_effet_a_partir_du = Date{std::chrono::year{2028} / 1 / 1};
        return r;
    }()};
    return l;
}

// --- Données ---------------------------------------------------------------------------

/// Classes de longueur de carrière (lignes du compte) et de statut.
constexpr std::array<std::size_t, 4> kLongueurMin{0, 15, 30, 42};
constexpr std::array<const char*, 4> kLongueurNom{"lignes_0-14", "lignes_15-29", "lignes_30-41", "lignes_42+"};
constexpr std::array<const char*, 3> kStatutNom{"taux_plein", "decote", "non_ouvert"};

std::size_t classe_longueur(std::size_t n) {
    std::size_t c = 0;
    while (c + 1 < kLongueurMin.size() && n >= kLongueurMin[c + 1]) {
        ++c;
    }
    return c;
}

struct Data {
    Year acq_annee{};
    AcquisitionRows acq;  ///< lignes de l'année acq_annee
    LiquidationRows mix;  ///< toutes les liquidations enregistrées, dans l'ordre
    std::array<LiquidationRows, kLongueurMin.size() * kStatutNom.size()> classes;
    Year srv_annee{};
    ServiceRows srv;

    // Décote : entrées tirées des liquidations (durées calculées par Catala).
    std::vector<PersonId> d_person;
    std::vector<Date> d_effet;
    std::vector<Date> d_annulation;
    std::vector<Trimestres> d_duree;
    std::vector<Trimestres> d_requise;
};

template <class Map>
Year annee_la_plus_frequente(const std::vector<Year>& annees, Map& compte) {
    for (const Year y : annees) {
        ++compte[static_cast<int>(y)];
    }
    const auto it = std::ranges::max_element(compte, {}, [](const auto& kv) { return kv.second; });
    return Year{it->first};
}

Data build_data() {
    const std::uint32_t households = env_uint("MICROSIM_BENCH_HOUSEHOLDS", 2'820);
    const std::size_t limit = 400'000;
    const RecordingBackend recorder{reference().backend(), limit};
    const ContexteRg ctx{LegislationBackendRef{recorder}, &reference().indices(), reference().context().parts_fp};

    SyntheticParams sp;
    sp.households = households;
    auto generated = generate_synthetic_population(rng::Seed{20201}, sp, {}, {}, rng::Replication{0});
    if (!generated) {
        die("population synthétique");
    }
    // Un seul thread : RecordingBackend n'accepte pas d'appels simultanés.
    const int saved_threads = omp_get_max_threads();
    omp_set_num_threads(1);
    if (auto replayed = rejouer_droits(std::move(*generated), ctx, EngineParams{}, rng::Seed{0}, rng::Replication{0}); !replayed) {
        die("rejeu des droits");
    }
    omp_set_num_threads(saved_threads);

    Data d;
    {
        std::map<int, std::size_t> compte;
        d.acq_annee = annee_la_plus_frequente(recorder.acquisitions().annee, compte);
        const AcquisitionRows& a = recorder.acquisitions();
        for (std::size_t i = 0; i < a.person.size(); ++i) {
            if (a.annee[i] == d.acq_annee) {
                d.acq.annee.push_back(a.annee[i]);
                d.acq.person.push_back(a.person[i]);
                d.acq.salaire.push_back(a.salaire[i]);
                d.acq.chomage.push_back(a.chomage[i]);
                d.acq.avant_arret.push_back(a.avant_arret[i]);
            }
        }
    }
    {
        std::map<int, std::size_t> compte;
        d.srv_annee = annee_la_plus_frequente(recorder.services().annee, compte);
        const ServiceRows& s = recorder.services();
        for (std::size_t i = 0; i < s.person.size(); ++i) {
            if (s.annee[i] == d.srv_annee) {
                d.srv.annee.push_back(s.annee[i]);
                d.srv.person.push_back(s.person[i]);
                d.srv.pension.push_back(s.pension[i]);
                d.srv.effet.push_back(s.effet[i]);
            }
        }
    }

    d.mix = recorder.liquidations();
    LiquidationOutputs out{d.mix.size()};
    if (!reference().backend().liquidation_rg(d.mix.view(), out.view())) {
        die("liquidation des lignes enregistrées");
    }
    for (std::size_t i = 0; i < d.mix.size(); ++i) {
        const std::size_t statut = out.statut[i] == StatutLiquidation::DroitNonOuvert ? 2
                                   : out.decote[i].value() > 0                         ? 1
                                                                                       : 0;
        d.classes[classe_longueur(d.mix.longueur(i)) * kStatutNom.size() + statut].push(d.mix, i);

        // Âge d'annulation de la décote : 67 ans, celui des nés depuis 1955, pris pour tous (seul le
        // temps compte ici) ; un 29 février donne le 28 (date arrondi inférieur).
        const std::chrono::year_month_day n{d.mix.naissance[i]};
        const std::chrono::year_month_day a = n + std::chrono::years{67};
        d.d_person.push_back(d.mix.person[i]);
        d.d_effet.push_back(d.mix.effet[i]);
        d.d_annulation.push_back(a.ok() ? Date{a} : Date{a.year() / a.month() / std::chrono::last});
        d.d_duree.push_back(out.duree_tous_regimes[i]);
        d.d_requise.push_back(out.duree_requise[i]);
    }

    // Les leviers fournis aux valeurs par défaut doivent donner les mêmes résultats.
    LiquidationOutputs out_def{d.mix.size()};
    if (!defaults().backend().liquidation_rg(d.mix.view(), out_def.view()) || out_def.pension != out.pension ||
        out_def.taux != out.taux || out_def.statut != out.statut) {
        die("leviers aux valeurs par défaut : résultats différents du droit en vigueur");
    }

    std::fprintf(stderr,
                 "données : %u foyers ; acquisition %d : %zu lignes ; liquidations : %zu ; service %d : %zu lignes\n",
                 households, static_cast<int>(d.acq_annee), d.acq.person.size(), d.mix.size(),
                 static_cast<int>(d.srv_annee), d.srv.person.size());
    for (std::size_t c = 0; c < d.classes.size(); ++c) {
        std::fprintf(stderr, "  %s/%s : %zu\n", kLongueurNom[c / kStatutNom.size()], kStatutNom[c % kStatutNom.size()],
                     d.classes[c].size());
    }
    return d;
}

const Data& data() {
    static const Data d = build_data();
    return d;
}

/// Taille de lot plafonnée par MICROSIM_BENCH_MAX_ROWS (test de fumée sous
/// sanitizers) ; sans la variable, la taille demandée.
std::size_t rows(std::size_t n) {
    static const std::size_t cap = env_uint("MICROSIM_BENCH_MAX_ROWS", 0);
    return cap == 0 ? n : std::min(n, cap);
}

// --- Compteurs -------------------------------------------------------------------------

/// Débit et coût par ligne ; compteurs d'allocation dans la construction bench-count.
class Probe {
public:
    explicit Probe(benchmark::State& state) : state_{&state} {
#if MICROSIM_CATALA_COUNT_ALLOCS
        microsim_catala_alloc_counters(&calls_, &bytes_, &blocks_);
#endif
    }

    void finish(std::size_t rows_per_iteration) {
        benchmark::State& s = *state_;
        const auto rows = static_cast<double>(s.iterations()) * static_cast<double>(rows_per_iteration);
        s.SetItemsProcessed(static_cast<std::int64_t>(rows));
        s.counters["s_par_ligne"] = benchmark::Counter(static_cast<double>(rows_per_iteration),
                                                       benchmark::Counter::kIsIterationInvariantRate |
                                                           benchmark::Counter::kInvert);
#if MICROSIM_CATALA_COUNT_ALLOCS
        unsigned long calls = 0, bytes = 0, blocks = 0;
        microsim_catala_alloc_counters(&calls, &bytes, &blocks);
        s.counters["malloc_par_ligne"] = static_cast<double>(calls - calls_) / rows;
        s.counters["octets_par_ligne"] = static_cast<double>(bytes - bytes_) / rows;
        s.counters["blocs_par_ligne"] = static_cast<double>(blocks - blocks_) / rows;
#endif
    }

private:
    benchmark::State* state_;
#if MICROSIM_CATALA_COUNT_ALLOCS
    unsigned long calls_ = 0, bytes_ = 0, blocks_ = 0;
#endif
};

void check(const BatchResult& r, benchmark::State& state) {
    if (!r) {
        state.SkipWithError("échec du backend");
    }
}

// --- Lots ------------------------------------------------------------------------------

/// Lot de `n` lignes d'acquisition, prises en boucle dans les lignes enregistrées.
struct LotAcquisition {
    explicit LotAcquisition(std::size_t n)
        : person(n), salaire(n), chomage(n), avant_arret(n), spc(n), cotises(n), assimiles(n) {
        const AcquisitionRows& a = data().acq;
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t k = i % a.person.size();
            person[i] = a.person[k];
            salaire[i] = a.salaire[k];
            chomage[i] = a.chomage[k];
            avant_arret[i] = a.avant_arret[k];
        }
    }
    [[nodiscard]] AcquisitionRgIn in() const noexcept { return {person, salaire, chomage, avant_arret}; }
    [[nodiscard]] AcquisitionRgOut out() noexcept { return {spc, cotises, assimiles}; }

    std::vector<PersonId> person;
    std::vector<Cents> salaire;
    std::vector<Jours> chomage;
    std::vector<Trimestres> avant_arret;
    std::vector<Cents> spc;
    std::vector<Trimestres> cotises;
    std::vector<Trimestres> assimiles;
};

/// Lot de `n` liquidations, prises en boucle dans `from`.
struct LotLiquidation {
    LotLiquidation(const LiquidationRows& from, std::size_t n) : out{n} {
        for (std::size_t i = 0; i < n; ++i) {
            rows.push(from, i % from.size());
        }
    }
    LiquidationRows rows;
    LiquidationOutputs out;
};

// --- Coût par appel ------------------------------------------------------------------------

void BM_Acquisition(benchmark::State& state) {
    const auto n = rows(static_cast<std::size_t>(state.range(0)));
    LotAcquisition lot{n};
    const auto in = lot.in();
    const auto out = lot.out();
    Probe probe{state};
    for (auto _ : state) {
        check(reference().backend().acquisition_rg(data().acq_annee, in, out), state);
    }
    probe.finish(n);
}

void BM_Liquidation(benchmark::State& state) {
    const auto n = rows(static_cast<std::size_t>(state.range(0)));
    LotLiquidation lot{data().mix, n};
    const auto in = lot.rows.view();
    const auto out = lot.out.view();
    Probe probe{state};
    for (auto _ : state) {
        check(reference().backend().liquidation_rg(in, out), state);
    }
    probe.finish(n);
}

/// Même lot, backend natif (décision de la tâche 12).
void BM_Liquidation_natif(benchmark::State& state) {
    const auto n = rows(static_cast<std::size_t>(state.range(0)));
    LotLiquidation lot{data().mix, n};
    const auto in = lot.rows.view();
    const auto out = lot.out.view();
    Probe probe{state};
    for (auto _ : state) {
        check(reference().native().liquidation_rg(in, out), state);
    }
    probe.finish(n);
}

/// Classe de carrière (longueur × statut) ; range(1) : 0 Catala, 1 natif.
void BM_Liquidation_classe(benchmark::State& state) {
    const LiquidationRows& from = data().classes[static_cast<std::size_t>(state.range(0))];
    if (from.size() == 0) {
        state.SkipWithMessage("classe vide");
        for (auto _ : state) {
        }
        return;
    }
    double longueur = 0;
    for (std::size_t i = 0; i < from.size(); ++i) {
        longueur += static_cast<double>(from.longueur(i));
    }
    state.counters["lignes_moyennes"] = longueur / static_cast<double>(from.size());
    state.counters["effectif"] = static_cast<double>(from.size());
    const std::size_t n = rows(1024);
    LotLiquidation lot{from, n};
    const auto in = lot.rows.view();
    const auto out = lot.out.view();
    Probe probe{state};
    const bool natif = state.range(1) != 0;
    for (auto _ : state) {
        check(natif ? reference().native().liquidation_rg(in, out) : reference().backend().liquidation_rg(in, out),
              state);
    }
    probe.finish(n);
}

void BM_Service(benchmark::State& state) {
    const auto n = rows(static_cast<std::size_t>(state.range(0)));
    const ServiceRows& s = data().srv;
    std::vector<PersonId> person(n);
    std::vector<Cents> avant(n);
    std::vector<Date> effet(n);
    std::vector<Cents> apres(n);
    for (std::size_t i = 0; i < n; ++i) {
        person[i] = s.person[i % s.person.size()];
        avant[i] = s.pension[i % s.person.size()];
        effet[i] = s.effet[i % s.person.size()];
    }
    const ServiceRgIn in{person, avant, effet};
    const ServiceRgOut out{apres};
    Probe probe{state};
    for (auto _ : state) {
        check(reference().backend().service_rg(data().srv_annee, in, out), state);
    }
    probe.finish(n);
}

// --- Découpage de l'adaptateur ------------------------------------------------------------

/// Étapes cumulées : 0 vide (run_rows, catala_do, catala_free_all seuls),
/// 1 entrées construites, 2 entrées + champ d'application, 3 complet (code de
/// production : entrées, champ, sorties).
enum Etape : std::int64_t { Vide = 0, Entrees = 1, EntreesChamp = 2, Complet = 3, Natif = 4 };

std::optional<LegislationError> ligne_vide(const void*, std::size_t) { return std::nullopt; }

std::optional<LegislationError> acquisition_entrees(const void* c, std::size_t i) {
    RgAcquisition__AcquisitionAnnuelle_in in{};
    ld::acquisition_entree(*static_cast<const ld::AcquisitionBatch*>(c), i, in);
    benchmark::DoNotOptimize(in);
    return std::nullopt;
}

std::optional<LegislationError> acquisition_entrees_champ(const void* c, std::size_t i) {
    RgAcquisition__AcquisitionAnnuelle_in in{};
    ld::acquisition_entree(*static_cast<const ld::AcquisitionBatch*>(c), i, in);
    benchmark::DoNotOptimize(RgAcquisition__acquisition_annuelle(&in));
    return std::nullopt;
}

void BM_Acquisition_etape(benchmark::State& state) {
    const std::size_t n = rows(1024);
    LotAcquisition lot{n};
    const auto in = lot.in();
    const auto out = lot.out();
    const ld::AcquisitionBatch batch{&in, &out, reference().backend().baremes().valeurs(data().acq_annee),
                                         &reference().backend().reforme()};
    ld::RowFunction f = &ligne_vide;
    switch (state.range(0)) {
        case Entrees: f = &acquisition_entrees; break;
        case EntreesChamp: f = &acquisition_entrees_champ; break;
        case Complet: f = &ld::acquisition_row; break;
        default: break;
    }
    Probe probe{state};
    for (auto _ : state) {
        benchmark::DoNotOptimize(ld::run_rows(n, f, &batch, ld::kRowsPerFreeLight));
    }
    probe.finish(n);
}

std::optional<LegislationError> liquidation_entrees(const void* c, std::size_t i) {
    RgLiquidation__LiquidationRg_in in{};
    const auto e = ld::liquidation_entree(*static_cast<const ld::LiquidationBatch*>(c), i, in);
    benchmark::DoNotOptimize(in);
    return e;
}

std::optional<LegislationError> liquidation_entrees_champ(const void* c, std::size_t i) {
    RgLiquidation__LiquidationRg_in in{};
    if (const auto e = ld::liquidation_entree(*static_cast<const ld::LiquidationBatch*>(c), i, in)) {
        return e;
    }
    benchmark::DoNotOptimize(RgLiquidation__liquidation_rg(&in));
    return std::nullopt;
}

void BM_Liquidation_etape(benchmark::State& state) {
    const std::size_t n = rows(1024);
    LotLiquidation lot{data().mix, n};
    const auto in = lot.rows.view();
    const auto out = lot.out.view();
    const ld::LiquidationBatch batch{&in, &out, &reference().backend().baremes(),
                                         &reference().backend().reforme()};
    ld::RowFunction f = &ligne_vide;
    switch (state.range(0)) {
        case Entrees: f = &liquidation_entrees; break;
        case EntreesChamp: f = &liquidation_entrees_champ; break;
        case Complet: f = &ld::liquidation_row; break;
        default: break;
    }
    Probe probe{state};
    for (auto _ : state) {
        benchmark::DoNotOptimize(ld::run_rows(n, f, &batch));
    }
    probe.finish(n);
}

// --- Fréquence de catala_free_all ------------------------------------------------------------

void BM_Liquidation_free(benchmark::State& state) {
    const std::size_t n = rows(16'384);
    LotLiquidation lot{data().mix, n};
    const auto in = lot.rows.view();
    const auto out = lot.out.view();
    const ld::LiquidationBatch batch{&in, &out, &reference().backend().baremes(),
                                         &reference().backend().reforme()};
    const auto rows_per_free = static_cast<std::size_t>(state.range(0));
    Probe probe{state};
    for (auto _ : state) {
        benchmark::DoNotOptimize(ld::run_rows(n, &ld::liquidation_row, &batch, rows_per_free));
    }
    probe.finish(n);
}

void BM_Acquisition_free(benchmark::State& state) {
    const std::size_t n = rows(16'384);
    LotAcquisition lot{n};
    const auto in = lot.in();
    const auto out = lot.out();
    const ld::AcquisitionBatch batch{&in, &out, reference().backend().baremes().valeurs(data().acq_annee),
                                         &reference().backend().reforme()};
    const auto rows_per_free = static_cast<std::size_t>(state.range(0));
    Probe probe{state};
    for (auto _ : state) {
        benchmark::DoNotOptimize(ld::run_rows(n, &ld::acquisition_row, &batch, rows_per_free));
    }
    probe.finish(n);
}

// --- Threads -------------------------------------------------------------------------------

/// Chaque thread liquide son propre lot (sorties distinctes) avec le même backend.
/// Construction par défaut : appels sérialisés par le verrou du runtime.
/// Preset bench-patch : runtime corrigé, appels concurrents.
void BM_Liquidation_threads(benchmark::State& state) {
    const std::size_t n = rows(256);
    LotLiquidation lot{data().mix, n};
    const auto in = lot.rows.view();
    const auto out = lot.out.view();
    Probe probe{state};
    for (auto _ : state) {
        check(reference().backend().liquidation_rg(in, out), state);
    }
    probe.finish(n);
}

// --- Variables contexte ------------------------------------------------------------------------

const BenchLegislation& legislation_contexte(std::int64_t k) {
    switch (k) {
        case 1: return defaults();
        case 2: return aod_plus_1an();
        default: return reference();
    }
}

void BM_Liquidation_contexte(benchmark::State& state) {
    const std::size_t n = rows(1024);
    const CatalaBackend& backend = legislation_contexte(state.range(0)).backend();
    LotLiquidation lot{data().mix, n};
    const auto in = lot.rows.view();
    const auto out = lot.out.view();
    Probe probe{state};
    for (auto _ : state) {
        check(backend.liquidation_rg(in, out), state);
    }
    probe.finish(n);
}

void BM_Acquisition_contexte(benchmark::State& state) {
    const std::size_t n = rows(1024);
    const CatalaBackend& backend = legislation_contexte(state.range(0)).backend();
    LotAcquisition lot{n};
    const auto in = lot.in();
    const auto out = lot.out();
    Probe probe{state};
    for (auto _ : state) {
        check(backend.acquisition_rg(data().acq_annee, in, out), state);
    }
    probe.finish(n);
}

// --- Borne native : décote -----------------------------------------------------------------------

std::optional<LegislationError> decote_entrees(const void* c, std::size_t i) {
    RgLiquidation__DecoteRg_in in{};
    ld::decote_entree(*static_cast<const ld::DecoteBatch*>(c), i, in);
    benchmark::DoNotOptimize(in);
    return std::nullopt;
}

std::optional<LegislationError> decote_entrees_champ(const void* c, std::size_t i) {
    RgLiquidation__DecoteRg_in in{};
    ld::decote_entree(*static_cast<const ld::DecoteBatch*>(c), i, in);
    benchmark::DoNotOptimize(RgLiquidation__decote_rg(&in));
    return std::nullopt;
}

void BM_Decote_etape(benchmark::State& state) {
    const std::size_t n = rows(1024);
    const Data& d = data();
    std::vector<PersonId> person(n);
    std::vector<Date> effet(n);
    std::vector<Date> annulation(n);
    std::vector<Trimestres> duree(n);
    std::vector<Trimestres> requise(n);
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t k = i % d.d_person.size();
        person[i] = d.d_person[k];
        effet[i] = d.d_effet[k];
        annulation[i] = d.d_annulation[k];
        duree[i] = d.d_duree[k];
        requise[i] = d.d_requise[k];
    }
    std::vector<Trimestres> decote(n);
    std::vector<Taux> taux(n);
    const DecoteRgIn in{person, effet, annulation, duree, requise, Taux{50'000}, Taux{1'250}};
    const DecoteRgOut out{decote, taux};
    const ld::DecoteBatch batch{&in, &out};
    Probe probe{state};
    switch (state.range(0)) {
        case Natif:
            for (auto _ : state) {
                check(microsim::bench::decote_rg_natif(in, out), state);
                benchmark::ClobberMemory();
            }
            break;
        case Complet:
            for (auto _ : state) {
                check(decote_rg_catala(in, out), state);
            }
            break;
        default: {
            const ld::RowFunction f = state.range(0) == Entrees        ? &decote_entrees
                                          : state.range(0) == EntreesChamp ? &decote_entrees_champ
                                                                           : &ligne_vide;
            for (auto _ : state) {
                benchmark::DoNotOptimize(ld::run_rows(n, f, &batch));
            }
            break;
        }
    }
    probe.finish(n);
}

// --- Borne native : SAM -------------------------------------------------------------------------

std::optional<LegislationError> sam_entrees(const void* c, std::size_t i) {
    RgLiquidation__SamRg_in in{};
    const auto e = ld::sam_entree(*static_cast<const ld::SamBatch*>(c), i, in);
    benchmark::DoNotOptimize(in);
    return e;
}

std::optional<LegislationError> sam_entrees_champ(const void* c, std::size_t i) {
    RgLiquidation__SamRg_in in{};
    if (const auto e = ld::sam_entree(*static_cast<const ld::SamBatch*>(c), i, in)) {
        return e;
    }
    benchmark::DoNotOptimize(RgLiquidation__sam_rg(&in));
    return std::nullopt;
}

/// Mêmes carrières que Liquidation/1024 (mélange des liquidations enregistrées).
void BM_Sam_etape(benchmark::State& state) {
    const std::size_t n = rows(1024);
    LotLiquidation lot{data().mix, n};
    const LiquidationRgIn liq = lot.rows.view();
    std::vector<Cents> sam(n);
    const SamRgIn in{liq.person, liq.date_effet, liq.carriere, &reference().backend().baremes(),
                     std::chrono::years{25}};
    const SamRgOut out{sam};
    const ld::SamBatch batch{&in, &out};
    Probe probe{state};
    switch (state.range(0)) {
        case Natif:
            for (auto _ : state) {
                check(microsim::bench::sam_rg_natif(in, out), state);
                benchmark::ClobberMemory();
            }
            break;
        case Complet:
            for (auto _ : state) {
                check(sam_rg_catala(in, out), state);
            }
            break;
        default: {
            const ld::RowFunction f = state.range(0) == Entrees        ? &sam_entrees
                                      : state.range(0) == EntreesChamp ? &sam_entrees_champ
                                                                       : &ligne_vide;
            for (auto _ : state) {
                benchmark::DoNotOptimize(ld::run_rows(n, f, &batch));
            }
            break;
        }
    }
    probe.finish(n);
}

// --- Enregistrement ----------------------------------------------------------------------------

void lots(benchmark::Benchmark* b) {
    for (const std::int64_t n : {1, 64, 1024, 10'000}) {
        b->Arg(n);
    }
}

void etapes(benchmark::Benchmark* b) {
    b->ArgName("etape");
    for (const std::int64_t e : {Vide, Entrees, EntreesChamp, Complet}) {
        b->Arg(e);
    }
}

}  // namespace

BENCHMARK(BM_Acquisition)->Apply(lots);
BENCHMARK(BM_Liquidation)->Apply(lots);
BENCHMARK(BM_Service)->Apply(lots);
BENCHMARK(BM_Liquidation_natif)->Apply(lots);
BENCHMARK(BM_Liquidation_classe)
    ->ArgNames({"classe", "natif"})
    ->ArgsProduct({benchmark::CreateDenseRange(0, static_cast<int>(kLongueurMin.size() * kStatutNom.size()) - 1, 1),
                   {0, 1}});
BENCHMARK(BM_Acquisition_etape)->Apply(etapes);
BENCHMARK(BM_Liquidation_etape)->Apply(etapes);
BENCHMARK(BM_Liquidation_free)->ArgName("lignes")->Arg(1)->Arg(64)->Arg(1024)->Arg(16'384);
BENCHMARK(BM_Acquisition_free)->ArgName("lignes")->Arg(1)->Arg(16)->Arg(64)->Arg(1024)->Arg(16'384);
BENCHMARK(BM_Liquidation_threads)->ThreadRange(1, 16)->Threads(6)->Threads(12)->Threads(22)->UseRealTime();
BENCHMARK(BM_Liquidation_contexte)->ArgName("leviers")->Arg(0)->Arg(1)->Arg(2);
BENCHMARK(BM_Acquisition_contexte)->ArgName("leviers")->Arg(0)->Arg(1);
BENCHMARK(BM_Decote_etape)->ArgName("etape")->Arg(Vide)->Arg(Entrees)->Arg(EntreesChamp)->Arg(Complet)->Arg(Natif);
BENCHMARK(BM_Sam_etape)->ArgName("etape")->Arg(Vide)->Arg(Entrees)->Arg(EntreesChamp)->Arg(Complet)->Arg(Natif);

BENCHMARK_MAIN();
