#include "microsim/engine/emploi_retraite.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/engine/draws.hpp"
#include "microsim/engine/hazard.hpp"
#include "microsim/engine/progressive.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace microsim {

namespace {

/// En deçà de ce nombre d'itérations, une boucle reste en série (engine/transitions.cpp).
constexpr std::int64_t kParallelMin = 4096;

/// Retraité pendant les tours. Dans chaque état, un seul risque ; son horloge est retirée à chaque
/// réalisation, au rang suivant.
struct Retraite {
    std::size_t i;  // indice dans `exposes`
    Date cursor;
    Date horizon;  // min(décès, fin), exclu
    bool en_emploi;
    std::uint16_t reprises = 0;  // déjà eues dans l'année
    std::uint16_t arrets = 0;
};

/// Prochaine reprise, ou prochain arrêt, depuis r.cursor ; nullopt : censure à l'horizon.
[[nodiscard]] std::optional<Date> prochain_changement(const CumulEmploiParams& params, const rng::StreamKey& key,
                                                      const RetraiteExpose& x, Diploma diploma, Date birth,
                                                      const Retraite& r) noexcept {
    constexpr std::size_t kCuts = CumulEmploiParams::kAncienneteCuts;
    std::array<Date, kCuts + 1> cuts{};
    for (std::size_t k = 0; k < kCuts; ++k) {
        cuts[k] = add_years(x.depart, params.anciennete_cuts[k]);
    }
    cuts[kCuts] = next_birthday_after(birth, r.cursor);
    const auto pieces = hazard::date_pieces(r.cursor, r.horizon, cuts, [&](Date d) {
        const int age = age_on(birth, d);
        if (r.en_emploi) {
            return hazard::per_day(params.arret_annual_rate(age));
        }
        std::size_t anciennete = 0;
        while (anciennete < kCuts && d >= cuts[anciennete]) {
            ++anciennete;
        }
        return hazard::per_day(params.reprise_annual_rate(age, anciennete, diploma));
    });
    const std::uint16_t rank = r.en_emploi ? r.arrets : r.reprises;
    const std::uint8_t risk = r.en_emploi ? draws::cumul_emploi::kArret : draws::cumul_emploi::kReprise;
    assert(rank <= draws::kMaxRank);
    const std::optional<double> tau = hazard::first_passage(
        pieces.view(),
        hazard::unit_exponential(rng::uniform(key, x.person, rng::EventRank{rank}, draws::draw_index(risk, 0))));
    if (!tau) {
        return std::nullopt;
    }
    return r.cursor + std::chrono::days{static_cast<std::chrono::days::rep>(hazard::effect_offset(*tau))};
}

/// Quotité d'un emploi repris : un seul tirage, temps partiel si u < p, puis u / p donne la valeur.
[[nodiscard]] Quotite tirer_quotite(const CumulEmploiParams& params, double u) noexcept {
    if (u >= params.p_temps_partiel) {
        return kTempsPlein;
    }
    return quotite_uniforme(params.quotite_partielle, u / params.p_temps_partiel);
}

}  // namespace

void simuler_emploi_des_retraites(View<Transitions::access> v, const CumulEmploiParams& params,
                                  const rng::StreamKey& key, std::vector<RetraiteExpose>& exposes) {
    const auto diploma = v.read<persons::Diploma>();
    const auto birth = v.read<persons::BirthDate>();
    std::vector<Retraite> retraites;
    retraites.reserve(exposes.size());
    for (std::size_t i = 0; i < exposes.size(); ++i) {
        const RetraiteExpose& x = exposes[i];
        const Date horizon = std::min(x.deces.value_or(x.fin), x.fin);
        if (x.debut < horizon) {
            retraites.push_back({.i = i, .cursor = x.debut, .horizon = horizon, .en_emploi = x.en_emploi});
        }
    }
    std::vector<std::optional<Date>> changement;
    while (!retraites.empty()) {
        changement.assign(retraites.size(), std::nullopt);
        const auto m = static_cast<std::int64_t>(retraites.size());
#pragma omp parallel for schedule(static) if (m > kParallelMin)
        for (std::int64_t k = 0; k < m; ++k) {
            const auto j = static_cast<std::size_t>(k);
            const RetraiteExpose& x = exposes[retraites[j].i];
            changement[j] = prochain_changement(params, key, x, diploma[x.person], birth[x.person], retraites[j]);
        }
        std::size_t kept = 0;
        for (std::size_t k = 0; k < retraites.size(); ++k) {
            Retraite r = retraites[k];
            RetraiteExpose& x = exposes[r.i];
            const std::optional<Date>& d = changement[k];
            if (!d || (x.deces && *d >= *x.deces)) {
                continue;  // censure, ou changement le jour du décès
            }
            Quotite quotite = kTempsPlein;
            Cents wage{0};
            if (!r.en_emploi) {
                quotite = tirer_quotite(params, rng::uniform(key, x.person, rng::EventRank{r.reprises},
                                                             draws::draw_index(draws::cumul_emploi::kQuotite, 0)));
                wage = salaire_a_la_quotite(v.read<episodes::Wage>()[x.dernier_emploi], quotite);
            }
            const std::optional<Date> fin = v.read<episodes::End>()[x.ouvert];
            v.write<episodes::End>()[x.ouvert] = *d;
            x.ouvert = v.append<Episodes>(
                Field<episodes::Person>{x.person}, Field<episodes::Start>{*d}, Field<episodes::End>{fin},
                Field<episodes::State>{r.en_emploi ? EpisodeState::Retirement : EpisodeState::EmploymentPrivate},
                Field<episodes::Wage>{wage}, Field<episodes::Quotite>{quotite});
            ++(r.en_emploi ? r.arrets : r.reprises);
            r.en_emploi = !r.en_emploi;
            r.cursor = *d;
            if (r.cursor < r.horizon) {
                retraites[kept++] = r;
            }
        }
        retraites.resize(kept);
    }
}

}  // namespace microsim
