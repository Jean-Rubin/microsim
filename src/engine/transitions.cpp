#include "microsim/engine/transitions.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/alignment.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/engine/draws.hpp"
#include "microsim/engine/emploi_retraite.hpp"
#include "microsim/engine/hazard.hpp"
#include "microsim/engine/hazard_scales.hpp"
#include "microsim/engine/progressive.hpp"
#include "microsim/rng/philox.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace microsim {

namespace {

using std::chrono::days;
using std::chrono::years;

/// En deçà de ce nombre d'itérations, une boucle reste en série : démarrer une
/// équipe de threads coûterait plus. Le résultat est le même dans les deux cas.
constexpr std::int64_t kParallelMin = 4096;

[[nodiscard]] Date effect_date(Date origin, double tau) noexcept {
    return origin + days{static_cast<days::rep>(hazard::effect_offset(tau))};
}

/// Situation d'une personne pendant les tours.
struct Career {
    EpisodeState state;
    Date start;    // début de l'épisode en cours (ancienneté)
    Date cursor;   // instant courant
    Date horizon;  // min(décès, départ, 1er janvier t+1), exclu
    std::optional<EmploiPrecedent> emploi{};  // dernier emploi à temps complet, en cours ou passé
};

struct LabourEvent {
    Date date;
    EpisodeState to;
    Cents wage;
};

/// Morceaux du risque de décès sur [from, to), dans une année civile : celui de MortalityParams, coupé
/// à l'anniversaire, certain à l'âge ω (risque infini). Avant alignement.
[[nodiscard]] hazard::Pieces<3> death_pieces(const EngineParams& params, const HazardScales& scales, Sex sex,
                                             Diploma diploma, Date birth, Date from, Date to) noexcept {
    const MortalityParams& m = params.mortality;
    const Date omega = add_years(birth, m.omega);
    const auto rate_at = [&](Date d) {
        if (d >= omega) {
            return hazard::kInfinite;
        }
        return hazard::per_day(m.annual_rate(sex, diploma, birth, d) *
                               scales(RiskFamily::Death, sex, age_on(birth, d)));
    };
    return hazard::date_pieces(from, to, std::array<Date, 2>{next_birthday_after(birth, from), omega}, rate_at);
}

/// Exponentielle unité de l'horloge de décès : une seule par (personne, année),
/// rang 0. Le décès ne dépend pas du marché du travail.
[[nodiscard]] double death_clock(const rng::StreamKey& key, PersonId p) noexcept {
    return hazard::unit_exponential(rng::uniform(key, p, rng::EventRank{0}, draws::draw_index(0, 0)));
}

/// Date d'effet du premier passage de e, ou nullopt (censure au 1er janvier suivant).
template <std::size_t N>
[[nodiscard]] std::optional<Date> passage_date(const hazard::Pieces<N>& pieces, Date from, double e) noexcept {
    const std::optional<double> tau = hazard::first_passage(pieces.view(), e);
    if (!tau) {
        return std::nullopt;
    }
    return effect_date(from, *tau);
}

/// Horloges des risques du marché du travail d'une personne pendant une année :
/// une par état de destination. Une horloge porte ce qui reste de son exponentielle
/// unité, une fois ôté le risque cumulé déjà consommé, quel que soit l'état où il
/// l'a été. Elle n'est retirée (k + 1) qu'à la réalisation de son risque.
struct LabourClocks {
    static constexpr double kUndrawn = -1.0;

    std::array<double, kCareerStateCount> remaining;  // kUndrawn : à tirer au premier usage
    std::array<std::uint16_t, kCareerStateCount> occurrence{};  // k : réalisations déjà eues dans l'année
    std::uint16_t hires = 0;                                    // entrées en emploi déjà eues dans l'année

    LabourClocks() noexcept { remaining.fill(kUndrawn); }
};

/// Prochain événement du marché du travail depuis c.cursor, ou nullopt (censure
/// à l'horizon). Méthode des temps latents : une horloge par destination ; on
/// retient le premier passage le plus précoce (à égalité, la destination de plus
/// petite valeur). Les horloges avancent jusqu'à la date d'effet de l'événement.
[[nodiscard]] std::optional<LabourEvent> next_labour_event(const EngineParams& params, const HazardScales& scales,
                                                           const rng::StreamKey& key_labour,
                                                           const rng::StreamKey& key_wage, PersonId p,
                                                           const LabourParams::Profil& profil,
                                                           MilliLog effet_salaire, Date birth,
                                                           int annee, const FacteurEnfants& enfants,
                                                           const FacteurInaptitude& sante, const Career& c,
                                                           LabourClocks& clocks) noexcept {
    const LabourParams& l = params.labour;
    const std::size_t from = career_index(c.state);
    const days threshold = l.duration_threshold[from];
    const bool has_threshold = threshold > days{0};
    const Date threshold_date = has_threshold ? c.start + threshold : c.horizon;
    const std::array<Date, 2> cuts{next_birthday_after(birth, c.cursor), threshold_date};
    // Morceaux du risque d'aller vers la destination j, du curseur à l'horizon.
    const auto pieces_to = [&](std::size_t j) {
        const EpisodeState dest = career_state(j);
        const RiskFamily family = labour_family(dest);
        return hazard::date_pieces(c.cursor, c.horizon, cuts, [&](Date d) {
            const int age = age_on(birth, d);
            const bool after = has_threshold && d >= threshold_date;
            return hazard::per_day(l.annual_rate(c.state, dest, profil, annee, age, after, enfants, sante) *
                                   scales(family, profil.sex, age) *
                                   params.sorties_seniors(c.state, dest, profil.sex, age));
        });
    };

    double best = hazard::kInfinite;
    std::optional<std::size_t> to;
    for (std::size_t j = 0; j < kCareerStateCount; ++j) {
        if (l.annual_rates[from][j] == 0.0) {
            continue;  // risque nul : l'horloge ne s'écoule pas
        }
        if (clocks.remaining[j] == LabourClocks::kUndrawn) {
            assert(clocks.occurrence[j] <= draws::kMaxRank);
            clocks.remaining[j] = hazard::unit_exponential(
                rng::uniform(key_labour, p, rng::EventRank{clocks.occurrence[j]},
                             draws::draw_index(draws::labour_risk(career_state(j)), 0)));
        }
        const std::optional<double> tau = hazard::first_passage(pieces_to(j).view(), clocks.remaining[j]);
        if (tau && *tau < best) {
            best = *tau;
            to = j;
        }
    }
    if (!to) {
        return std::nullopt;
    }

    // Risque consommé jusqu'au début du jour d'effet : l'état d'origine dure
    // jusque-là. Une horloge atteinte dans l'intervalle s'est réalisée : celle de
    // l'événement retenu, et celles qui ont sonné plus tard le même jour, sans effet
    // puisqu'il y a au plus un événement par jour. Elles seront retirées. Les autres
    // gardent leur reste. Dans les deux cas l'horloge est, au jour d'effet, une
    // exponentielle unité indépendante du passé : la loi est exacte. Les morceaux
    // sont recalculés : peu de personnes ont un événement dans l'année.
    const std::int64_t offset = hazard::effect_offset(best);
    for (std::size_t j = 0; j < kCareerStateCount; ++j) {
        if (l.annual_rates[from][j] == 0.0) {
            continue;
        }
        const double left =
            clocks.remaining[j] - hazard::cumulative_until(pieces_to(j).view(), static_cast<double>(offset));
        if (j == *to || left <= 0.0) {
            clocks.remaining[j] = LabourClocks::kUndrawn;
            ++clocks.occurrence[j];
        } else {
            clocks.remaining[j] = left;
        }
    }

    const EpisodeState dest = career_state(*to);
    Cents wage{0};
    if (is_employment(dest)) {
        assert(clocks.hires <= draws::kMaxRank);
        const auto u = [&](std::uint8_t k) {
            return rng::uniform(key_wage, p, rng::EventRank{clocks.hires}, draws::draw_index(0, k));
        };
        wage = params.salaire.nouvel_emploi(profil.sex, profil.diploma, effet_salaire, c.emploi, dest,
                                            tirer_normale(u(0), u(1)));
        ++clocks.hires;
    }
    return LabourEvent{effect_date(c.cursor, best), dest, wage};
}

}  // namespace

void Transitions::run(View<access> v, const YearContext& ctx) const noexcept {
    const EngineParams& params = *params_;
    const HazardScales& scales = *ctx.scales;
    const Date jan1 = first_day_of(ctx.year);
    const Date next_jan1 = first_day_of(ctx.year + years{1});
    const rng::StreamKey key_death{ctx.seed, rng::StreamId::Mortalite, ctx.year, ctx.replication};
    const rng::StreamKey key_labour{ctx.seed, rng::StreamId::MarcheTravail, ctx.year, ctx.replication};
    const rng::StreamKey key_wage{ctx.seed, rng::StreamId::Salaires, ctx.year, ctx.replication};
    const rng::StreamKey key_cumul{ctx.seed, rng::StreamId::CumulEmploi, ctx.year, ctx.replication};

    const auto sex = v.read<persons::Sex>();
    const auto diploma = v.read<persons::Diploma>();
    const auto birth = v.read<persons::BirthDate>();
    const auto effet = v.read<persons::EffetSalaire>();
    const auto inaptitude = v.read<persons::Inaptitude>();
    const auto debut = v.read<persons::DebutInaptitude>();
    const std::size_t n_persons = sex.size();

    // Dernier épisode de chaque personne : l'état courant est déduit, jamais
    // stocké (comme un GroupIndex). Les épisodes d'une personne sont dans l'ordre
    // chronologique (EpisodeOrder), le dernier est donc le plus récent.
    // Et son dernier emploi à temps plein avant le départ, dont le salaire sert à un emploi de
    // retraité : celui d'une retraite progressive n'en est que la suite.
    std::vector<EpisodeId> last(n_persons);
    std::vector<EpisodeId> last_job(n_persons);
    {
        const auto person = v.read<episodes::Person>();
        const auto start = v.read<episodes::Start>();
        const auto state = v.read<episodes::State>();
        const auto quotite = v.read<episodes::Quotite>();
        const auto depart = v.read<persons::DateDepart>();
        for (const EpisodeId e : v.rows<Episodes>()) {
            const PersonId p = person[e];
            last[p.value()] = e;
            if (is_employment(state[e]) && quotite[e] == kTempsPlein && (!depart[p] || start[e] < *depart[p])) {
                last_job[p.value()] = e;
            }
        }
    }

    // Mères : effet de leurs enfants nés avant le 1er janvier. Personne ne le lit pour un homme.
    std::vector<FacteurEnfants> effet_enfants(n_persons);
    {
        struct Enfants {
            Date dernier = Date::min();
            int nombre = 0;
        };
        std::vector<Enfants> enfants(n_persons);
        const auto parent = v.read<filiations::Parent>();
        const auto enfant = v.read<filiations::Child>();
        for (const FiliationId f : v.rows<Filiations>()) {
            const PersonId m = parent[f];
            if (sex[m] == Sex::Female && birth[enfant[f]] < jan1) {
                Enfants& e = enfants[m.value()];
                e.dernier = std::max(e.dernier, birth[enfant[f]]);
                ++e.nombre;
            }
        }
        for (const PersonId p : v.rows<Persons>()) {
            if (const Enfants& e = enfants[p.value()]; e.nombre > 0) {
                effet_enfants[p.value()] = params.labour.enfants.facteur(
                    Sex::Female, SituationEnfants{e.nombre, age_on(e.dernier, jan1)}, static_cast<int>(ctx.year));
            }
        }
    }

    // Personnes vivantes au 1er janvier, dans l'ordre des identifiants.
    std::vector<PersonId> alive;
    alive.reserve(n_persons);
    {
        const auto death = v.read<persons::DeathDate>();
        for (const PersonId p : v.rows<Persons>()) {
            if (!death[p]) {
                alive.push_back(p);
            }
        }
    }
    const std::size_t n_alive = alive.size();

    // 1. Décès. Sans cible, la date est le premier passage de l'horloge E (tâche 6).
    //    Dans une bande visée par une cible (engine/alignment.hpp) :
    //      a. seuils tᵢ = Eᵢ/Λᵢ, Λᵢ risque cumulé sur l'année entière : rien ne
    //         censure le décès en J1, la personne y est exposée jusqu'au 1er janvier
    //         suivant (ou jusqu'à ω) ;
    //      b. θ par bande, et décès retenus (statistique d'ordre) ;
    //      c. date au premier passage de min(Eᵢ/θ, Λᵢ) pour les retenus ; le plafond
    //         à Λᵢ absorbe l'arrondi quand Eᵢ/θ est à un ulp de Λᵢ.
    const YearTargets targets{params.alignment, ctx.year, DemographicEvent::Death};
    std::vector<std::uint32_t> band(n_alive, YearTargets::kNoBand);
    std::vector<unsigned char> selected(n_alive, 0);
    BandSolutions solved;
    std::vector<Count> exposed(targets.bands().size(), Count{0});
    if (!targets.empty()) {
        for (std::size_t i = 0; i < n_alive; ++i) {
            const PersonId p = alive[i];
            band[i] = targets.band_of(sex[p], age_reached(ctx.year, birth[p]));
            if (band[i] != YearTargets::kNoBand) {
                exposed[band[i]] += Count{1};
            }
        }
        std::vector<std::uint32_t> members;  // indices dans `alive` des personnes visées
        for (std::size_t i = 0; i < n_alive; ++i) {
            if (band[i] != YearTargets::kNoBand) {
                members.push_back(static_cast<std::uint32_t>(i));
            }
        }
        std::vector<Threshold> thresholds(members.size());
        std::vector<std::uint32_t> member_band(members.size());
        const auto m = static_cast<std::int64_t>(members.size());
#pragma omp parallel for schedule(static) if (m > kParallelMin)
        for (std::int64_t k = 0; k < m; ++k) {
            const auto j = static_cast<std::size_t>(k);
            const std::size_t i = members[j];
            const PersonId p = alive[i];
            const auto pieces = death_pieces(params, scales, sex[p], diploma[p], birth[p], jan1, next_jan1);
            const double t = activation_threshold(death_clock(key_death, p), hazard::cumulative(pieces.view()));
            thresholds[j] = Threshold{t, 1, threshold_key(i, 0)};
            member_band[j] = band[i];
        }
        solved = solve_bands(targets, thresholds, member_band, exposed);
        for (std::size_t b = 0; b < solved.cells.size(); ++b) {
            for (const Threshold& t : solved.selected(b)) {
                selected[threshold_index(t.key)] = 1;
            }
        }
    }

    //    Puis entrée dans l'historique et situation au 1er janvier.
    std::vector<std::optional<Date>> death(n_alive);
    std::vector<Career> career(n_alive);
    std::vector<std::optional<Date>> entry(n_alive);
    std::vector<unsigned char> in_labour(n_alive, 0);
    std::vector<std::optional<Date>> departure(n_alive);
    std::vector<unsigned char> fragile(n_alive, 0);  // départ que toute transition annule
    std::vector<std::optional<Date>> progressive(n_alive);
    {
        const auto planned = v.read<persons::PlannedRetirement>();
        const auto anticipe = v.read<persons::DepartAnticipe>();
        const auto progressive_planned = v.read<persons::PlannedProgressive>();
        const auto depart = v.read<persons::DateDepart>();
        const auto ep_start = v.read<episodes::Start>();
        const auto ep_state = v.read<episodes::State>();
        const auto ep_quotite = v.read<episodes::Quotite>();
        const auto ep_wage = v.read<episodes::Wage>();
        const auto n = static_cast<std::int64_t>(n_alive);
#pragma omp parallel for schedule(static) if (n > kParallelMin)
        for (std::int64_t k = 0; k < n; ++k) {
            const auto i = static_cast<std::size_t>(k);
            const PersonId p = alive[i];
            // Dans une bande visée, les non-retenus (la grande majorité) ne meurent
            // pas cette année : rien à recalculer.
            if (band[i] == YearTargets::kNoBand) {
                const auto pieces = death_pieces(params, scales, sex[p], diploma[p], birth[p], jan1, next_jan1);
                death[i] = passage_date(pieces, jan1, death_clock(key_death, p));
            } else if (selected[i] != 0) {
                const auto pieces = death_pieces(params, scales, sex[p], diploma[p], birth[p], jan1, next_jan1);
                const double theta = solved.cells[band[i]].theta;
                const double e = std::min(death_clock(key_death, p) / theta, hazard::cumulative(pieces.view()));
                death[i] = passage_date(pieces, jan1, e);
                assert(death[i].has_value());
            }
            Date horizon = death[i].value_or(next_jan1);
            Career c{.state = EpisodeState::Studies, .start = jan1, .cursor = jan1, .horizon = horizon};
            if (const EpisodeId e = last[p.value()]; e.is_valid()) {
                c.state = ep_state[e];
                c.start = ep_start[e];
                in_labour[i] = depart[p] ? 0 : 1;
                if (const EpisodeId j = last_job[p.value()]; j.is_valid()) {
                    c.emploi = EmploiPrecedent{ep_state[j], ep_wage[j]};
                }
                // Retraite progressive en cours : le même emploi qu'à temps plein.
                if (in_labour[i] != 0 && ep_quotite[e] != kTempsPlein && last_job[p.value()].is_valid()) {
                    c.start = ep_start[last_job[p.value()]];
                }
                // Départ planifié : vivant le jour d (décès strictement après d).
                if (const std::optional<Date> d = planned[p];
                    d && in_labour[i] != 0 && *d >= jan1 && *d < next_jan1 && *d < horizon) {
                    departure[i] = *d;
                    fragile[i] = anticipe[p] ? 1 : 0;
                    c.horizon = *d;
                }
                if (const std::optional<Date> d = progressive_planned[p];
                    d && in_labour[i] != 0 && !departure[i] && is_employment(c.state) && *d >= jan1 &&
                    *d < next_jan1 && *d < horizon) {
                    progressive[i] = *d;
                }
            } else {
                // Sans historique : il commence à l'âge d'entrée, s'il tombe
                // avant le décès. Il ne peut être antérieur au 1er janvier que dans
                // une population initiale qui n'aurait pas ouvert l'historique.
                const Date s = std::max(add_years(birth[p], params.history_start_age), jan1);
                if (s < horizon) {
                    c.start = s;
                    c.cursor = s;
                    entry[i] = s;
                    in_labour[i] = 1;
                }
            }
            career[i] = c;
        }
    }

    // 2. Marché du travail, par tours. Chaque tour tire un événement par personne
    //    active, en parallèle, sans rien écrire dans la population (chaque
    //    itération n'avance que les horloges de sa personne) ; puis, en série, le
    //    journal du tour et le compactage stable de la liste.
    struct Logged {
        std::uint32_t i;  // indice dans `alive`
        LabourEvent event;
    };
    std::vector<std::vector<Logged>> journal;
    std::vector<std::uint32_t> active;
    active.reserve(n_alive);
    for (std::size_t i = 0; i < n_alive; ++i) {
        if (in_labour[i] != 0 && career[i].cursor < career[i].horizon) {
            active.push_back(static_cast<std::uint32_t>(i));
        }
    }
    std::vector<LabourClocks> clocks(n_alive);
    std::vector<std::optional<LabourEvent>> next;
    while (!active.empty()) {
        // Chaque événement avance le curseur d'au moins un jour : au plus 366 tours
        // avec événement, puis un tour de censure.
        assert(journal.size() <= draws::kMaxRank);
        next.assign(active.size(), std::nullopt);
        const auto m = static_cast<std::int64_t>(active.size());
#pragma omp parallel for schedule(static) if (m > kParallelMin)
        for (std::int64_t k = 0; k < m; ++k) {
            const std::uint32_t i = active[static_cast<std::size_t>(k)];
            const PersonId p = alive[i];
            next[static_cast<std::size_t>(k)] = next_labour_event(
                params, scales, key_labour, key_wage, p,
                LabourParams::Profil{sex[p], diploma[p], static_cast<int>(year_of(birth[p]))}, effet[p], birth[p],
                static_cast<int>(ctx.year), effet_enfants[p.value()],
                debut[p] ? params.labour.inaptitude.facteur(inaptitude[p], sex[p], age_reached(ctx.year, birth[p]),
                                                            *debut[p] <= jan1)
                         : FacteurInaptitude{},
                career[i], clocks[i]);
        }

        std::vector<Logged>& log = journal.emplace_back();
        log.reserve(active.size());
        std::size_t kept = 0;
        for (std::size_t k = 0; k < active.size(); ++k) {
            const std::uint32_t i = active[k];
            const std::optional<LabourEvent>& ev = next[k];
            if (!ev || (death[i] && ev->date >= *death[i]) || (departure[i] && ev->date >= *departure[i])) {
                continue;  // censure, ou transition le jour du décès ou du départ, ou après
            }
            log.push_back(Logged{i, *ev});
            if (progressive[i] && ev->date <= *progressive[i]) {
                progressive[i].reset();
            }
            Career& c = career[i];
            if (fragile[i] != 0) {
                departure[i].reset();
                fragile[i] = 0;
                c.horizon = death[i].value_or(next_jan1);
            }
            c.state = ev->to;
            if (is_employment(ev->to)) {
                c.emploi = EmploiPrecedent{ev->to, ev->wage};
            }
            c.start = ev->date;
            c.cursor = ev->date;
            if (c.cursor < c.horizon) {
                active[kept++] = i;
            }
        }
        active.resize(kept);
    }

    // 3. Application, en série. Ordre des ajouts : entrées, retraites progressives (avant toute
    //    transition gardée de la même personne), puis tour par tour, personne par personne : chronologique pour chaque personne. Les vues
    //    d'Episodes sont redemandées après chaque ajout (view.hpp).
    std::vector<EpisodeId> open(n_alive);
    for (std::size_t i = 0; i < n_alive; ++i) {
        const PersonId p = alive[i];
        open[i] = last[p.value()];
        if (entry[i]) {
            open[i] = v.append<Episodes>(Field<episodes::Person>{p}, Field<episodes::Start>{*entry[i]},
                                         Field<episodes::End>{std::nullopt},
                                         Field<episodes::State>{EpisodeState::Studies},
                                         Field<episodes::Wage>{Cents{0}}, Field<episodes::Quotite>{kTempsPlein});
        }
    }
    for (std::size_t i = 0; i < n_alive; ++i) {
        if (progressive[i]) {
            const PersonId p = alive[i];
            const EpisodeId emploi = open[i];
            const Quotite q = quotite_progressive(params.departure.progressive, ctx.seed, ctx.replication, p);
            const EpisodeState state = v.read<episodes::State>()[emploi];
            const Cents wage = salaire_a_la_quotite(v.read<episodes::Wage>()[emploi], q);
            v.write<episodes::End>()[emploi] = *progressive[i];
            open[i] = v.append<Episodes>(Field<episodes::Person>{p}, Field<episodes::Start>{*progressive[i]},
                                         Field<episodes::End>{std::nullopt}, Field<episodes::State>{state},
                                         Field<episodes::Wage>{wage}, Field<episodes::Quotite>{q});
        }
    }
    for (const std::vector<Logged>& log : journal) {
        for (const Logged& l : log) {
            assert(open[l.i].is_valid());
            v.write<episodes::End>()[open[l.i]] = l.event.date;
            open[l.i] = v.append<Episodes>(Field<episodes::Person>{alive[l.i]}, Field<episodes::Start>{l.event.date},
                                           Field<episodes::End>{std::nullopt},
                                           Field<episodes::State>{l.event.to},
                                           Field<episodes::Wage>{l.event.wage},
                                           Field<episodes::Quotite>{kTempsPlein});
            if (is_employment(l.event.to)) {
                last_job[alive[l.i].value()] = open[l.i];
            }
        }
    }

    // Départs : fermeture de l'épisode en cours à d, épisode Retirement ensuite.
    for (std::size_t i = 0; i < n_alive; ++i) {
        if (departure[i]) {
            assert(open[i].is_valid());
            v.write<episodes::End>()[open[i]] = *departure[i];
            open[i] = v.append<Episodes>(Field<episodes::Person>{alive[i]}, Field<episodes::Start>{*departure[i]},
                                         Field<episodes::End>{std::nullopt},
                                         Field<episodes::State>{EpisodeState::Retirement},
                                         Field<episodes::Wage>{Cents{0}}, Field<episodes::Quotite>{kTempsPlein});
            v.write<persons::DateDepart>()[alive[i]] = departure[i];
        }
    }

    // 4. Emploi après le départ (engine/emploi_retraite.hpp) : retraités du 1er janvier, et partants
    //    de l'année dès leur départ.
    {
        std::vector<RetraiteExpose> retraites;
        std::vector<std::uint32_t> rang;  // indice dans `alive`
        const auto depart = v.read<persons::DateDepart>();
        const auto ep_state = v.read<episodes::State>();
        for (std::size_t i = 0; i < n_alive; ++i) {
            const PersonId p = alive[i];
            if (const std::optional<Date>& d = depart[p]; d && last_job[p.value()].is_valid()) {
                retraites.push_back({.person = p,
                                     .depart = *d,
                                     .debut = std::max(*d, jan1),
                                     .fin = next_jan1,
                                     .deces = death[i],
                                     .en_emploi = is_employment(ep_state[open[i]]),
                                     .ouvert = open[i],
                                     .dernier_emploi = last_job[p.value()]});
                rang.push_back(static_cast<std::uint32_t>(i));
            }
        }
        simuler_emploi_des_retraites(v, params.cumul_emploi, key_cumul, retraites);
        for (std::size_t k = 0; k < retraites.size(); ++k) {
            open[rang[k]] = retraites[k].ouvert;
        }
    }

    // Décès : date, fermeture de l'épisode en cours.
    {
        const auto death_w = v.write<persons::DeathDate>();
        const auto end_w = v.write<episodes::End>();
        for (std::size_t i = 0; i < n_alive; ++i) {
            if (death[i]) {
                death_w[alive[i]] = *death[i];
                if (open[i].is_valid()) {
                    end_w[open[i]] = *death[i];
                }
            }
        }
    }

    // Journal d'alignement : une ligne par bande visée.
    for (std::size_t b = 0; b < targets.bands().size(); ++b) {
        append_alignment_log(v, ctx.year, targets.bands()[b], exposed[b], solved.cells[b]);
    }
}

}  // namespace microsim
