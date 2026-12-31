// Lots du régime général exécutés par tranches, depuis les threads OpenMP
// (lots_rg.hpp) : sorties et échecs identiques avec 1 et 4 threads, et
// identiques à ceux de lots assez petits pour tenir en une tranche (un seul
// appel au backend). Les lots dépassent la taille d'une tranche (64 lignes en
// liquidation, 16 384 en acquisition et en service) : plusieurs tranches, et
// des échecs dans plusieurs d'entre elles.

#include "support/engine_support.hpp"

#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/lots_rg.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <omp.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using namespace microsim::testing;
using namespace std::chrono;

Date date(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

/// Exécute f avec n threads OpenMP, puis rétablit le réglage.
template <class F>
auto with_threads(int n, const F& f) {
    const int saved = omp_get_max_threads();
    omp_set_num_threads(n);
    auto r = f();
    omp_set_num_threads(saved);
    return r;
}

/// Résultat d'une famille : échecs du lot, puis sorties ligne par ligne.
template <class Sorties>
struct Resultat {
    std::vector<LegislationFailure> echecs;
    Sorties sorties;

    friend bool operator==(const Resultat&, const Resultat&) = default;
};

void ajouter_echecs(std::vector<LegislationFailure>& echecs, const BatchResult& r) {
    if (!r) {
        echecs.insert(echecs.end(), r.error().begin(), r.error().end());
    }
}

// --- Liquidation -----------------------------------------------------------------

struct SortiesLiquidation {
    std::vector<PersonId> person;
    std::vector<StatutLiquidation> statut;
    std::vector<Trimestres> duree_assurance;
    std::vector<Trimestres> decote;
    std::vector<MontantsPensionRg> montants;

    friend bool operator==(const SortiesLiquidation&, const SortiesLiquidation&) = default;
};

/// Personnes [debut, fin) : naissances et carrières variées ; une sur 50 en échec
/// (date d'effet hors du 1er du mois : assertion de R. 351-37, que Catala
/// signale sur la sortie standard), une sur 11 avant l'âge d'ouverture (droit non
/// ouvert, sans échec).
void remplir(LotLiquidationRg& liq, std::size_t debut, std::size_t fin) {
    liq.clear();
    for (std::size_t i = debut; i < fin; ++i) {
        const int k = static_cast<int>(i);
        const int naissance = 1950 + k % 15;
        const auto mois = static_cast<unsigned>(1 + k % 12);
        Date effet = date(naissance + 62 + k % 5, mois, 1);
        if (i % 50 == 3) {
            effet = date(naissance + 63, mois, 2);
        } else if (i % 11 == 5) {
            effet = date(naissance + 55, mois, 1);
        }
        liq.ouvrir(PersonId{static_cast<std::uint32_t>(i)}, date(naissance, mois, static_cast<unsigned>(1 + k % 28)),
                   effet, MajorationsEnfantsRg{Trimestres{8 * (k % 4)}, NombreEnfants{k % 4}, NombreEnfants{k % 5}});
        const int premiere = naissance + 20 + k % 4;
        const int derniere = std::min(premiere + 20 + k % 25, static_cast<int>(year_month_day{effet}.year()) - 1);
        for (int y = premiere; y <= derniere; ++y) {
            const std::int32_t assimiles = (k + y) % 3 == 0 ? 1 : 0;
            liq.ligne(Year{y}, Cents{1'000'000 + 3'000 * ((k * 31 + y) % 300)}, Trimestres{4 - assimiles},
                      Trimestres{assimiles});
        }
        liq.fermer();
    }
}

void lire(const LotLiquidationRg& liq, SortiesLiquidation& s) {
    for (std::size_t i = 0; i < liq.size(); ++i) {
        s.person.push_back(liq.person(i));
        s.statut.push_back(liq.statut(i));
        s.duree_assurance.push_back(liq.duree_assurance(i));
        s.decote.push_back(liq.trimestres_decote(i));
        s.montants.push_back(liq.montants(i));
    }
}

/// Lot de n personnes exécuté par lots successifs de `par_lot` personnes.
Resultat<SortiesLiquidation> liquider(const ContexteRg& ctx, std::size_t n, std::size_t par_lot) {
    Resultat<SortiesLiquidation> r;
    LotLiquidationRg liq;
    for (std::size_t debut = 0; debut < n; debut += par_lot) {
        remplir(liq, debut, std::min(n, debut + par_lot));
        ajouter_echecs(r.echecs, liq.executer(ctx));
        lire(liq, r.sorties);
    }
    return r;
}

// --- Acquisition et service ----------------------------------------------------------

struct SortiesAcquisition {
    std::vector<Cents> spc;
    std::vector<Trimestres> cotises;
    std::vector<Trimestres> assimiles;
    std::vector<Trimestres> avpf;

    friend bool operator==(const SortiesAcquisition&, const SortiesAcquisition&) = default;
};

Resultat<SortiesAcquisition> acquerir(const ContexteRg& ctx, std::size_t n, std::size_t par_lot) {
    Resultat<SortiesAcquisition> r;
    LotAcquisitionRg acq;
    for (std::size_t debut = 0; debut < n; debut += par_lot) {
        acq.commencer(ctx, Year{2026});
        for (std::size_t i = debut; i < std::min(n, debut + par_lot); ++i) {
            const auto k = static_cast<std::int32_t>(i);
            BilanAnnuel b;
            b.salaire[static_cast<std::size_t>(Emploi::Prive)] = Cents{(std::int64_t{k} * 7'919) % 6'000'000};
            b.jours[state_index(EpisodeState::UnemploymentCompensated)] = Jours{k % 200};
            b.jours[state_index(EpisodeState::EmploymentPrivate)] = Jours{365 - k % 200};
            // Un compte sur cinq se clôt dans l'année.
            const Date effet = first_of_month_plus(first_day_of(Year{2026}), std::chrono::months{k % 12});
            acq.ajouter(PersonId{static_cast<std::uint32_t>(i)}, b, k % 5 == 0 ? std::optional{effet} : std::nullopt,
                        std::chrono::months{k % 7 == 0 ? k % 13 : 0});
        }
        ajouter_echecs(r.echecs, acq.executer(ctx));
        for (std::size_t i = 0; i < acq.size(); ++i) {
            r.sorties.spc.push_back(acq.salaire_porte_au_compte(i));
            r.sorties.cotises.push_back(acq.trimestres_cotises(i));
            r.sorties.assimiles.push_back(acq.trimestres_assimiles(i));
            r.sorties.avpf.push_back(acq.trimestres_avpf(i));
        }
    }
    return r;
}

/// Montants variés : toutes les égalités que LotServiceRg exploite, et aucune.
MontantsPensionRg montants_varies(int k) {
    const Cents base{50'000 + 37 * k};
    switch (k % 4) {
        case 0: return {base, base, Cents{0}, base};                                       // taux plein seul
        case 1: return {base, base, Cents{0}, base + Cents{9'001}};                        // décote
        case 2: return {base + Cents{1'875}, base, Cents{1'875}, base};                    // surcote
        default: return {base + Cents{5'003}, base, Cents{0}, base + Cents{4'321 + k}};    // 10 %, décote
    }
}

Date effet_varie(int k) { return date(2024 + k % 4, static_cast<unsigned>(1 + k % 12), 1); }

Resultat<std::vector<MontantsPensionRg>> servir(const ContexteRg& ctx, std::size_t n, std::size_t par_lot) {
    Resultat<std::vector<MontantsPensionRg>> r;
    LotServiceRg srv;
    for (std::size_t debut = 0; debut < n; debut += par_lot) {
        srv.clear();
        for (std::size_t i = debut; i < std::min(n, debut + par_lot); ++i) {
            const auto k = static_cast<int>(i);
            // Effets avant et après le 1er janvier 2027 : revalorisées ou recopiées.
            srv.ajouter(PersonId{static_cast<std::uint32_t>(i)}, montants_varies(k), effet_varie(k));
        }
        ajouter_echecs(r.echecs, srv.executer(ctx, Year{2027}));
        for (std::size_t i = 0; i < srv.size(); ++i) {
            r.sorties.push_back(srv.montants(i));
        }
    }
    return r;
}

}  // namespace

TEMPLATE_TEST_CASE("lots RG : liquidation par tranches, identique avec 1 et 4 threads", "[fast][legislation][omp]",
                   TestLegislation, NativeTestLegislation) {
    const TestType legislation;
    const ContexteRg& ctx = legislation.context();
    constexpr std::size_t n = 300;  // 5 tranches de 64 lignes au plus

    const auto un = with_threads(1, [&] { return liquider(ctx, n, n); });
    const auto quatre = with_threads(4, [&] { return liquider(ctx, n, n); });
    // Lots de 50 personnes : une tranche chacun, un seul appel au backend.
    const auto reference = with_threads(1, [&] { return liquider(ctx, n, 50); });

    REQUIRE(un.sorties.person.size() == n);
    // Des échecs dans plusieurs tranches, rendus dans l'ordre du lot.
    REQUIRE(un.echecs.size() == n / 50);
    CHECK(std::ranges::is_sorted(un.echecs, {}, [](const LegislationFailure& f) { return f.person.value(); }));
    CHECK(std::ranges::all_of(un.echecs,
                              [](const LegislationFailure& f) { return f.error == LegislationError::AssertionFailed; }));
    CHECK(std::ranges::count(un.sorties.statut, StatutLiquidation::DroitNonOuvert) > 0);
    CHECK(un == reference);
    CHECK(quatre == reference);
}

TEST_CASE("lots RG : acquisition et service par tranches, identiques avec 1 et 4 threads",
          "[fast][legislation][omp]") {
    const ContexteRg& ctx = reference_legislation();
    constexpr std::size_t n = 20'000;  // 2 tranches de 16 384 lignes au plus

    SECTION("acquisition") {
        const auto un = with_threads(1, [&] { return acquerir(ctx, n, n); });
        const auto quatre = with_threads(4, [&] { return acquerir(ctx, n, n); });
        const auto reference = with_threads(1, [&] { return acquerir(ctx, n, 5'000); });
        REQUIRE(un.sorties.spc.size() == n);
        CHECK(un.echecs.empty());
        CHECK(std::ranges::count_if(un.sorties.avpf, [](Trimestres t) { return t > Trimestres{0}; }) > 100);
        CHECK(un == reference);
        CHECK(quatre == reference);
    }
    SECTION("service") {
        const auto un = with_threads(1, [&] { return servir(ctx, n, n); });
        const auto quatre = with_threads(4, [&] { return servir(ctx, n, n); });
        const auto reference = with_threads(1, [&] { return servir(ctx, n, 5'000); });
        REQUIRE(un.sorties.size() == n);
        CHECK(un.echecs.empty());
        CHECK(un == reference);
        CHECK(quatre == reference);
    }
}

TEST_CASE("lots RG : service, chaque montant revalorisé comme s'il était seul", "[fast][legislation]") {
    const ContexteRg& ctx = reference_legislation();
    constexpr int n = 48;
    const auto lot = servir(ctx, n, n);
    REQUIRE(lot.echecs.empty());
    // Appel direct du backend, une ligne par montant.
    std::vector<PersonId> person;
    std::vector<Cents> avant;
    std::vector<Date> effet;
    for (int k = 0; k < n; ++k) {
        const MontantsPensionRg m = montants_varies(k);
        for (const Cents c : {m.total, m.base, m.surcote, m.base_taux_plein}) {
            person.push_back(PersonId{static_cast<std::uint32_t>(k)});
            avant.push_back(c);
            effet.push_back(effet_varie(k));
        }
    }
    std::vector<Cents> apres(avant.size());
    REQUIRE(ctx.backend.service_rg(Year{2027}, ServiceRgIn{person, avant, effet}, ServiceRgOut{apres}).has_value());
    CHECK(apres != avant);
    for (std::size_t k = 0; k < static_cast<std::size_t>(n); ++k) {
        CHECK(lot.sorties[k] ==
              MontantsPensionRg{apres[4 * k], apres[4 * k + 1], apres[4 * k + 2], apres[4 * k + 3]});
    }
}

TEST_CASE("lots RG : service sans coefficient, un seul échec par pension", "[fast][legislation]") {
    LotServiceRg srv;
    srv.ajouter(PersonId{4}, montants_varies(3), date(2024, 1, 1));  // trois lignes
    srv.ajouter(PersonId{7}, montants_varies(0), date(2024, 1, 1));
    const BatchResult r = srv.executer(reference_legislation(), Year{2500});
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error() == std::vector<LegislationFailure>{{PersonId{4}, LegislationError::MissingBareme},
                                                       {PersonId{7}, LegislationError::MissingBareme}});
}
