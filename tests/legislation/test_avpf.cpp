// Assurance vieillesse des parents au foyer : qui en relève (legislation/avpf.hpp ; J5, tâche 10 bis).
// Ce que les mois valent est du droit : test_regime_general.cpp et legislation/regime_general/tests/.

#include "support/engine_support.hpp"
#include "support/population_gen.hpp"

#include "microsim/legislation/avpf.hpp"
#include "microsim/population/rang_avpf.hpp"
#include "microsim/population/validate.hpp"
#include "microsim/table/group_index.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using namespace microsim::testing;
using namespace std::chrono;

constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

/// Un parent et ses mois d'affiliation, année par année.
class Parent {
public:
    explicit Parent(Sex sexe = Sex::Female) : p{add_person(pop, add_household(pop), ymd(1950, 5, 10), std::nullopt, sexe)} {
        rang(0);
    }
    void rang(std::int32_t r) { pop.get_mut<persons::RangAvpf>()[p] = Taux{r}; }
    void enfant(Date ne, std::optional<Date> mort = std::nullopt, Upbringing u = Upbringing::Raised) {
        add_filiation(pop, p, add_person(pop, add_household(pop), ne, mort), u);
    }
    void episode(Date debut, std::optional<Date> fin, EpisodeState etat) {
        add_episode(pop, p, debut, fin, etat, is_employment(etat) ? Cents{1'000'000} : Cents{0});
    }
    [[nodiscard]] int mois(Fenetre f, const AvpfParams* params = &kParams) const {
        ContexteRg ctx = reference_legislation();
        ctx.avpf = params;
        const EpisodeColumns ep{pop.get<episodes::Start>(), pop.get<episodes::End>(), pop.get<episodes::State>(),
                                pop.get<episodes::Wage>(), pop.get<episodes::Quotite>()};
        const auto eps = group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>());
        return static_cast<int>(mois_avpf(ctx, familles(pop), p, ep, eps[p], f).count());
    }
    [[nodiscard]] int mois(int annee) const { return mois({ymd(annee, 1, 1), ymd(annee + 1, 1, 1)}); }

    static constexpr AvpfParams kParams{};
    Population pop{Year{2020}};
    PersonId p;
};

}  // namespace

TEST_CASE("AVPF : un jeune enfant, sans emploi", "[fast][legislation][avpf]") {
    // Né le 15 mars 1976 ; la mère quitte son emploi le 1er juin, et le reprend en septembre 1979.
    Parent m;
    m.enfant(ymd(1976, 3, 15));
    m.episode(ymd(1970, 1, 1), ymd(1976, 6, 1), EpisodeState::EmploymentPrivate);
    m.episode(ymd(1976, 6, 1), ymd(1978, 2, 1), EpisodeState::Inactivity);
    m.episode(ymd(1978, 2, 1), ymd(1979, 9, 1), EpisodeState::UnemploymentUncompensated);
    m.episode(ymd(1979, 9, 1), std::nullopt, EpisodeState::EmploymentPrivate);
    CHECK(m.mois(1975) == 0);
    CHECK(m.mois(1976) == 7);  // juin à décembre
    CHECK(m.mois(1977) == 12);
    CHECK(m.mois(1978) == 12);
    CHECK(m.mois(1979) == 3);  // trois ans le 15 mars
    CHECK(m.mois(1980) == 0);
    // Compte arrêté, ou ouvert en cours de mois : seuls les premiers du mois comptent.
    CHECK(m.mois({ymd(1977, 1, 1), ymd(1977, 4, 1)}) == 3);
    CHECK(m.mois({ymd(1977, 1, 15), ymd(1977, 4, 2)}) == 3);
    CHECK(m.mois({ymd(1977, 4, 1), ymd(1977, 4, 1)}) == 0);
    CHECK(m.mois({ymd(1977, 1, 1), ymd(1978, 1, 1)}, nullptr) == 0);
    // Les 75 % de 1976 et 1977, les 87,7 % ensuite.
    m.rang(74'999);
    CHECK(m.mois(1977) == 12);
    m.rang(75'000);
    CHECK(m.mois(1977) == 0);
    CHECK(m.mois(1978) == 12);
    m.rang(87'700);
    CHECK(m.mois(1978) == 0);
}

TEST_CASE("AVPF : pas avant juillet 1972, quel que soit le parent qui élève l'enfant", "[fast][legislation][avpf]") {
    Parent m;
    m.enfant(ymd(1971, 1, 10));
    m.episode(ymd(1970, 1, 1), std::nullopt, EpisodeState::Inactivity);
    CHECK(m.mois(1971) == 0);
    CHECK(m.mois(1972) == 6);
    CHECK(m.mois(1973) == 12);
    CHECK(m.mois(1974) == 1);
    Parent sans;
    sans.enfant(ymd(1975, 1, 10), std::nullopt, Upbringing::NotRaised);
    sans.episode(ymd(1970, 1, 1), std::nullopt, EpisodeState::Inactivity);
    CHECK(sans.mois(1976) == 12);  // la garde change sans date : ignorée (EAD-088)
    Parent deuil;
    deuil.enfant(ymd(1976, 1, 10), ymd(1977, 4, 20));
    deuil.episode(ymd(1970, 1, 1), std::nullopt, EpisodeState::Inactivity);
    CHECK(deuil.mois(1977) == 4);
}

TEST_CASE("AVPF : famille nombreuse", "[fast][legislation][avpf]") {
    // Quatre enfants jusqu'en 1977, trois depuis ; tous les affiliés depuis 1978.
    Parent quatre;
    Parent trois;
    for (const int ne : {1965, 1967, 1969, 1971}) {
        quatre.enfant(ymd(ne, 6, 10));
        if (ne > 1965) {
            trois.enfant(ymd(ne, 6, 10));
        }
    }
    for (Parent* m : {&quatre, &trois}) {
        m->episode(ymd(1964, 1, 1), std::nullopt, EpisodeState::Inactivity);
    }
    CHECK(quatre.mois(1975) == 12);
    CHECK(trois.mois(1975) == 0);
    CHECK(trois.mois(1978) == 12);
    quatre.rang(99'999);
    CHECK(quatre.mois(1975) == 0);
    CHECK(quatre.mois(1978) == 12);

    // L'aîné a vingt ans le 10 juin 1999 ; depuis 2000, la limite est de vingt et un ans. Un enfant né
    // avant T0 sort du modèle à dix-huit ans, sans être mort.
    Parent grands;
    grands.enfant(ymd(1979, 6, 10), ymd(1997, 6, 10));
    grands.enfant(ymd(1982, 1, 10), ymd(2000, 1, 10));
    grands.enfant(ymd(1985, 1, 10), ymd(2003, 1, 10));
    grands.episode(ymd(1978, 1, 1), std::nullopt, EpisodeState::Inactivity);
    CHECK(grands.mois(1998) == 12);
    CHECK(grands.mois(1999) == 6);
    CHECK(grands.mois(2000) == 6);
    CHECK(grands.mois(2001) == 0);
}

TEST_CASE("AVPF : pères depuis 1985", "[fast][legislation][avpf]") {
    Parent pere{Sex::Male};
    pere.enfant(ymd(1983, 12, 15));
    pere.episode(ymd(1980, 1, 1), std::nullopt, EpisodeState::Inactivity);
    CHECK(pere.mois(1984) == 0);
    CHECK(pere.mois(1985) == 12);
    pere.rang(21'999);
    CHECK(pere.mois(1985) == 12);
    pere.rang(22'000);
    CHECK(pere.mois(1985) == 0);
}

TEST_CASE("AVPF : emploi repris depuis moins de deux ans", "[fast][legislation][avpf]") {
    // Ressources de l'avant-dernière année : un emploi repris le 1er septembre 2004 ne compte que deux
    // ans plus tard. L'emploi public a son propre régime.
    for (const bool prive : {true, false}) {
        INFO("emploi privé " << prive);
        Parent m;
        m.enfant(ymd(2004, 2, 10));
        m.episode(ymd(2001, 1, 1), ymd(2004, 9, 1), EpisodeState::Inactivity);
        m.episode(ymd(2004, 9, 1), std::nullopt,
                  prive ? EpisodeState::EmploymentPrivate : EpisodeState::EmploymentFpSedentaire);
        CHECK(m.mois(2004) == (prive ? 10 : 6));  // de mars
        CHECK(m.mois(2005) == (prive ? 12 : 0));
        CHECK(m.mois(2006) == (prive ? 8 : 0));   // jusqu'en août
    }
}

TEST_CASE("AVPF : rang permanent, uniforme", "[fast][rng][avpf]") {
    constexpr std::uint32_t n = 20'000;
    std::array<int, 10> dixiemes{};
    for (std::uint32_t i = 0; i < n; ++i) {
        const Taux r = tirer_rang_avpf(rng::Seed{7}, rng::Replication{0}, PersonId{i});
        REQUIRE(r >= Taux{0});
        REQUIRE(r <= kRangAvpfMax);
        ++dixiemes.at(static_cast<std::size_t>(r.value() / 10'000));
    }
    for (const int d : dixiemes) {
        CHECK(std::abs(d - 2'000) < 200);  // écart type 42
    }
}

TEST_CASE("AVPF : carrières rejouées, incidence et levier", "[fast][legislation][avpf][omp]") {
    // Femmes nées de 1944 à 1960, à T0 : la moitié environ a des trimestres de parent au foyer
    // (docs/sources-J5.md, § 14), une trentaine chacune : 28 à 32 selon la Cnav. Aucun sans le levier.
    const Population pop = replayed_population(rng::Seed{20'201}, 2'000);
    const auto cumul = [](const Population& population) {
        std::vector<int> t(population.size<Persons>(), 0);
        for (const DroitsRgId d : population.table<DroitsRg>().row_ids()) {
            t[population.get<droits_rg::Person>()[d].value()] += population.get<droits_rg::TrimestresAvpf>()[d].value();
        }
        return t;
    };
    std::array<int, 2> personnes{};
    std::array<int, 2> beneficiaires{};
    std::array<int, 2> trimestres{};
    const std::vector<int> avec = cumul(pop);
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const Date ne = pop.get<persons::BirthDate>()[p];
        if (ne < ymd(1944, 1, 1) || ne >= ymd(1961, 1, 1)) {
            continue;
        }
        const std::size_t s = pop.get<persons::Sex>()[p] == Sex::Female ? 0 : 1;
        ++personnes.at(s);
        beneficiaires.at(s) += avec[p.value()] > 0 ? 1 : 0;
        trimestres.at(s) += avec[p.value()];
    }
    INFO(beneficiaires[0] << " femmes sur " << personnes[0] << ", " << trimestres[0] << " trimestres ; "
                          << beneficiaires[1] << " hommes sur " << personnes[1]);
    REQUIRE(personnes[0] > 300);
    CHECK(beneficiaires[0] * 100 > 35 * personnes[0]);
    CHECK(beneficiaires[0] * 100 < 60 * personnes[0]);
    CHECK(trimestres[0] > 22 * beneficiaires[0]);
    CHECK(trimestres[0] < 40 * beneficiaires[0]);
    CHECK(beneficiaires[1] * 100 < 15 * personnes[1]);

    // Le levier : mêmes carrières, aucun trimestre.
    AvpfParams aucune;
    aucune.affiliation = AffiliationAvpf::Aucune;
    CHECK(aucune.actifs() == nullptr);
    CHECK(Parent::kParams.actifs() == &Parent::kParams);
    ContexteRg sans = reference_legislation();
    sans.avpf = nullptr;
    SyntheticParams sp;
    sp.households = 300;
    auto genere = generate_synthetic_population(rng::Seed{20'201}, sp);
    REQUIRE(genere.has_value());
    const auto coupee = rejouer_droits(std::move(*genere), sans, EngineParams{}, rng::Seed{20'201}, rng::Replication{0});
    REQUIRE(coupee.has_value());
    int total = 0;
    for (const int t : cumul(*coupee)) {
        total += t;
    }
    CHECK(total == 0);
    CHECK(coupee->size<DroitsRg>() > 0);
}
