#include "microsim/output/tables.hpp"

#include "microsim/calendar.hpp"
#include "microsim/population/schema.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <optional>
#include <type_traits>

namespace microsim::output {

namespace {

// --- Modalités des énumérations : dictionnaires des colonnes ------------------------
// Le code d'une modalité est sa position dans `values` ; le dictionnaire écrit
// est toujours complet. Le switch de name() (sans default) fait échouer la
// compilation (-Wswitch) si une modalité est ajoutée sans nom.

template <class E>
struct Names;

template <>
struct Names<Sex> {
    static constexpr std::array values{Sex::Male, Sex::Female};
    static constexpr std::string_view name(Sex v) {
        switch (v) {
            case Sex::Male: return "male";
            case Sex::Female: return "female";
        }
        return "?";
    }
};
template <>
struct Names<Diploma> {
    static constexpr std::array values{Diploma::None, Diploma::Secondary, Diploma::Higher};
    static constexpr std::string_view name(Diploma v) {
        switch (v) {
            case Diploma::None: return "none";
            case Diploma::Secondary: return "secondary";
            case Diploma::Higher: return "higher";
        }
        return "?";
    }
};
template <>
struct Names<EpisodeState> {
    static constexpr std::array values{EpisodeState::EmploymentPrivate,         EpisodeState::EmploymentFpSedentaire,
                                       EpisodeState::EmploymentFpActive,        EpisodeState::UnemploymentCompensated,
                                       EpisodeState::UnemploymentUncompensated, EpisodeState::SicknessDisability,
                                       EpisodeState::Studies,                   EpisodeState::Inactivity,
                                       EpisodeState::Retirement};
    static constexpr std::string_view name(EpisodeState v) {
        switch (v) {
            case EpisodeState::EmploymentPrivate: return "employment_private";
            case EpisodeState::EmploymentFpSedentaire: return "employment_fp_sedentaire";
            case EpisodeState::EmploymentFpActive: return "employment_fp_active";
            case EpisodeState::UnemploymentCompensated: return "unemployment_compensated";
            case EpisodeState::UnemploymentUncompensated: return "unemployment_uncompensated";
            case EpisodeState::SicknessDisability: return "sickness_disability";
            case EpisodeState::Studies: return "studies";
            case EpisodeState::Inactivity: return "inactivity";
            case EpisodeState::Retirement: return "retirement";
        }
        return "?";
    }
};
template <>
struct Names<UnionEndReason> {
    static constexpr std::array values{UnionEndReason::Ongoing, UnionEndReason::Separation, UnionEndReason::Widowhood};
    static constexpr std::string_view name(UnionEndReason v) {
        switch (v) {
            case UnionEndReason::Ongoing: return "ongoing";
            case UnionEndReason::Separation: return "separation";
            case UnionEndReason::Widowhood: return "widowhood";
        }
        return "?";
    }
};
template <>
struct Names<Upbringing> {
    static constexpr std::array values{Upbringing::NotRaised, Upbringing::Raised};
    static constexpr std::string_view name(Upbringing v) {
        switch (v) {
            case Upbringing::NotRaised: return "not_raised";
            case Upbringing::Raised: return "raised";
        }
        return "?";
    }
};
template <>
struct Names<Regime> {
    static constexpr std::array values{Regime::Rg};
    static constexpr std::string_view name(Regime v) {
        switch (v) {
            case Regime::Rg: return "rg";
        }
        return "?";
    }
};
template <>
struct Names<PensionKind> {
    static constexpr std::array values{PensionKind::DroitPropre};
    static constexpr std::string_view name(PensionKind v) {
        switch (v) {
            case PensionKind::DroitPropre: return "droit_propre";
        }
        return "?";
    }
};
template <>
struct Names<DemographicEvent> {
    static constexpr std::array values{DemographicEvent::Death, DemographicEvent::Birth};
    static constexpr std::string_view name(DemographicEvent v) {
        switch (v) {
            case DemographicEvent::Death: return "death";
            case DemographicEvent::Birth: return "birth";
        }
        return "?";
    }
};
template <>
struct Names<AlignmentStatus> {
    static constexpr std::array values{AlignmentStatus::Aligned, AlignmentStatus::AlignedOffByJump,
                                       AlignmentStatus::NoExposure, AlignmentStatus::CappedHigh,
                                       AlignmentStatus::CappedLow};
    static constexpr std::string_view name(AlignmentStatus v) {
        switch (v) {
            case AlignmentStatus::Aligned: return "aligned";
            case AlignmentStatus::AlignedOffByJump: return "aligned_off_by_jump";
            case AlignmentStatus::NoExposure: return "no_exposure";
            case AlignmentStatus::CappedHigh: return "capped_high";
            case AlignmentStatus::CappedLow: return "capped_low";
        }
        return "?";
    }
};

template <class E>
std::vector<std::string> dictionary() {
    std::vector<std::string> d;
    for (const E v : Names<E>::values) {
        d.emplace_back(Names<E>::name(v));
    }
    return d;
}

template <class E>
std::int8_t code(E v) {
    const auto& vals = Names<E>::values;
    const auto it = std::ranges::find(vals, v);
    assert(it != vals.end());
    return static_cast<std::int8_t>(it - vals.begin());
}

// --- Construction de colonnes -------------------------------------------------------

ColumnData int32_col(std::string name) {
    return ColumnData{std::move(name), Int32Data{}, {}};
}
ColumnData int64_col(std::string name) {
    return ColumnData{std::move(name), Int64Data{}, {}};
}
template <class E>
ColumnData dict_col(std::string name) {
    return ColumnData{std::move(name), DictData{{}, dictionary<E>()}, {}};
}

std::vector<std::int32_t>& i32(ColumnData& c) {
    return std::get<Int32Data>(c.values).v;
}
std::vector<std::int64_t>& i64(ColumnData& c) {
    return std::get<Int64Data>(c.values).v;
}
std::vector<std::int8_t>& codes(ColumnData& c) {
    return std::get<DictData>(c.values).codes;
}

/// Colonnes scenario et replication en tête de table.
void add_keys(TableData& t, const RunKeys& keys) {
    t.columns.push_back(ColumnData{"scenario", DictData{{}, {keys.scenario}}, {}});
    t.columns.push_back(int32_col("replication"));
}
void push_keys(TableData& t, const RunKeys& keys) {
    codes(t.columns[0]).push_back(0);
    i32(t.columns[1]).push_back(static_cast<std::int32_t>(keys.replication));
}

std::int32_t date32(Date d) {
    return static_cast<std::int32_t>(d.time_since_epoch().count());
}

bool alive_on(Date birth, const std::optional<Date>& death, Date d) {
    return birth <= d && (!death || *death > d);
}

// Mesures des agrégats, dans l'ordre des colonnes.
enum Measure : std::size_t {
    AliveStart,
    Births,
    Deaths,
    AliveEnd,
    Departures,
    PensionsInService,
    PensionMonthlySum,
    DroitsRows,
    TrimestresCotises,
    TrimestresAssimiles,
    SalairePorteAuCompte,
    kMeasureCount
};
constexpr std::array<std::string_view, kMeasureCount> kMeasureNames{
    "alive_start",           // vivants au 1er janvier de l'année
    "births",                // nés dans l'année
    "deaths",                // décédés dans l'année
    "alive_end",             // vivants au 1er janvier suivant
    "departures",            // pensions liquidées avec effet dans l'année
    "pensions_in_service",   // pensions en service au 1er janvier suivant (titulaire vivant)
    "pension_monthly_sum",   // somme de leurs montants mensuels au 1er janvier suivant, centimes courants
    "droits_rows",           // lignes de droits RG de l'année (personnes ayant un bilan)
    "trimestres_cotises",    // somme des trimestres cotisés de l'année
    "trimestres_assimiles",  // somme des trimestres assimilés de l'année
    "salaire_porte_au_compte",  // somme des salaires portés au compte, centimes courants
};

constexpr std::size_t kDiplomas = 3;

}  // namespace

YearlyTables::YearlyTables(RunKeys keys, bool pensions_annual)
    : keys_{std::move(keys)}, with_pensions_annual_{pensions_annual} {
    add_keys(aggregates_, keys_);
    aggregates_.columns.push_back(int32_col("year"));
    aggregates_.columns.push_back(dict_col<Sex>("sex"));
    aggregates_.columns.push_back(int32_col("generation"));
    aggregates_.columns.push_back(dict_col<Diploma>("diploma"));
    for (const auto name : kMeasureNames) {
        aggregates_.columns.push_back(int64_col(std::string{name}));
    }

    add_keys(states_, keys_);
    states_.columns.push_back(int32_col("year"));
    states_.columns.push_back(dict_col<Sex>("sex"));
    states_.columns.push_back(int32_col("generation"));
    states_.columns.push_back(dict_col<Diploma>("diploma"));
    states_.columns.push_back(dict_col<EpisodeState>("state"));
    states_.columns.push_back(int64_col("persons"));

    if (with_pensions_annual_) {
        add_keys(pensions_annual_, keys_);
        pensions_annual_.columns.push_back(int32_col("year"));
        pensions_annual_.columns.push_back(int64_col("pension_id"));
        pensions_annual_.columns.push_back(int64_col("person_id"));
        pensions_annual_.columns.push_back(int64_col("monthly_amount"));
    }
}

void YearlyTables::update_states(const Population& pop) {
    last_state_.resize(pop.size<Persons>(), 0);
    const auto person = pop.get<episodes::Person>();
    const auto state = pop.get<episodes::State>();
    for (std::size_t r = episodes_seen_; r < pop.size<Episodes>(); ++r) {
        const EpisodeId id{static_cast<EpisodeId::rep>(r)};
        last_state_[person[id].value()] = static_cast<std::uint8_t>(state[id]);
    }
    episodes_seen_ = pop.size<Episodes>();
}

void YearlyTables::add_year(const Population& pop, Year y) {
    update_states(pop);
    const Date start = first_day_of(y);
    const Date end = first_day_of(y + std::chrono::years{1});
    const std::size_t n = pop.size<Persons>();
    const auto birth = pop.get<persons::BirthDate>();
    const auto death = pop.get<persons::DeathDate>();
    const auto sex = pop.get<persons::Sex>();
    const auto diploma = pop.get<persons::Diploma>();

    int gmin = static_cast<int>(y);
    for (std::size_t i = 0; i < n; ++i) {
        gmin = std::min(gmin, static_cast<int>(year_of(birth[PersonId{static_cast<PersonId::rep>(i)}])));
    }
    const auto generations = static_cast<std::size_t>(static_cast<int>(y) - gmin + 1);
    const std::size_t cells = 2 * generations * kDiplomas;
    auto cell_of = [&](PersonId p) {
        const std::size_t s = sex[p] == Sex::Male ? 0U : 1U;
        const auto g = static_cast<std::size_t>(static_cast<int>(year_of(birth[p])) - gmin);
        return (s * generations + g) * kDiplomas + static_cast<std::size_t>(diploma[p]);
    };

    std::vector<std::array<std::int64_t, kMeasureCount>> m(cells, std::array<std::int64_t, kMeasureCount>{});
    std::vector<std::array<std::int64_t, kEpisodeStateCount>> st(cells, std::array<std::int64_t, kEpisodeStateCount>{});
    std::vector<std::uint8_t> alive_end(n, 0);
    for (std::size_t i = 0; i < n; ++i) {
        const PersonId p{static_cast<PersonId::rep>(i)};
        const bool a0 = alive_on(birth[p], death[p], start);
        const bool born = birth[p] >= start && birth[p] < end;
        const bool a1 = alive_on(birth[p], death[p], end);
        if (!a0 && !born) {
            continue;
        }
        auto& c = m[cell_of(p)];
        c[AliveStart] += a0 ? 1 : 0;
        c[Births] += born ? 1 : 0;
        c[AliveEnd] += a1 ? 1 : 0;
        c[Deaths] += a1 ? 0 : 1;
        alive_end[i] = a1 ? 1 : 0;
        if (a1 && last_state_[i] != 0) {
            ++st[cell_of(p)][last_state_[i] - 1U];
        }
    }

    const auto pension_person = pop.get<pensions::Person>();
    const auto pension_start = pop.get<pensions::Start>();
    const auto amount = pop.get<pensions::MonthlyAmount>();
    for (std::size_t r = 0; r < pop.size<Pensions>(); ++r) {
        const PensionId id{static_cast<PensionId::rep>(r)};
        const PersonId p = pension_person[id];
        auto& c = m[cell_of(p)];
        if (pension_start[id] >= start && pension_start[id] < end) {
            ++c[Departures];
        }
        if (alive_end[p.value()] != 0) {
            ++c[PensionsInService];
            c[PensionMonthlySum] += amount[id].value();
            if (with_pensions_annual_) {
                push_keys(pensions_annual_, keys_);
                i32(pensions_annual_.columns[2]).push_back(static_cast<std::int32_t>(static_cast<int>(y)));
                i64(pensions_annual_.columns[3]).push_back(static_cast<std::int64_t>(r));
                i64(pensions_annual_.columns[4]).push_back(static_cast<std::int64_t>(p.value()));
                i64(pensions_annual_.columns[5]).push_back(amount[id].value());
            }
        }
    }

    const auto dr_person = pop.get<droits_rg::Person>();
    const auto dr_year = pop.get<droits_rg::Year>();
    const auto dr_cot = pop.get<droits_rg::TrimestresCotises>();
    const auto dr_ass = pop.get<droits_rg::TrimestresAssimiles>();
    const auto dr_spc = pop.get<droits_rg::SalairePorteAuCompte>();
    for (std::size_t r = 0; r < pop.size<DroitsRg>(); ++r) {
        const DroitsRgId id{static_cast<DroitsRgId::rep>(r)};
        if (dr_year[id] != y) {
            continue;
        }
        auto& c = m[cell_of(dr_person[id])];
        ++c[DroitsRows];
        c[TrimestresCotises] += dr_cot[id].value();
        c[TrimestresAssimiles] += dr_ass[id].value();
        c[SalairePorteAuCompte] += dr_spc[id].value();
    }

    const auto year32 = static_cast<std::int32_t>(static_cast<int>(y));
    for (std::size_t s = 0; s < 2; ++s) {
        for (std::size_t g = 0; g < generations; ++g) {
            for (std::size_t d = 0; d < kDiplomas; ++d) {
                const std::size_t k = (s * generations + g) * kDiplomas + d;
                const auto gen = static_cast<std::int32_t>(gmin + static_cast<int>(g));
                const std::int8_t sex_code = static_cast<std::int8_t>(s);
                const std::int8_t dip_code = code(static_cast<Diploma>(d));
                if (m[k][AliveStart] + m[k][Births] > 0) {
                    push_keys(aggregates_, keys_);
                    i32(aggregates_.columns[2]).push_back(year32);
                    codes(aggregates_.columns[3]).push_back(sex_code);
                    i32(aggregates_.columns[4]).push_back(gen);
                    codes(aggregates_.columns[5]).push_back(dip_code);
                    for (std::size_t j = 0; j < kMeasureCount; ++j) {
                        i64(aggregates_.columns[6 + j]).push_back(m[k][j]);
                    }
                }
                for (std::size_t e = 0; e < kEpisodeStateCount; ++e) {
                    if (st[k][e] == 0) {
                        continue;
                    }
                    push_keys(states_, keys_);
                    i32(states_.columns[2]).push_back(year32);
                    codes(states_.columns[3]).push_back(sex_code);
                    i32(states_.columns[4]).push_back(gen);
                    codes(states_.columns[5]).push_back(dip_code);
                    codes(states_.columns[6]).push_back(code(static_cast<EpisodeState>(e + 1)));
                    i64(states_.columns[7]).push_back(st[k][e]);
                }
            }
        }
    }
}

// --- Journal d'alignement ----------------------------------------------------------

namespace {

/// Nom de colonne d'un champ du schéma, pour les tables écrites telles quelles.
/// Pas de définition générale : une colonne sans nom ne compile pas.
template <class C>
inline constexpr std::string_view column_name = C::undefined_column_name;

template <> inline constexpr std::string_view column_name<persons::Sex> = "sex";
template <> inline constexpr std::string_view column_name<persons::Diploma> = "diploma";
template <> inline constexpr std::string_view column_name<persons::BirthDate> = "birth_date";
template <> inline constexpr std::string_view column_name<persons::DeathDate> = "death_date";
template <> inline constexpr std::string_view column_name<persons::Household> = "household_id";
template <> inline constexpr std::string_view column_name<persons::PlannedRetirement> = "planned_retirement";
template <> inline constexpr std::string_view column_name<unions::PartnerA> = "partner_a";
template <> inline constexpr std::string_view column_name<unions::PartnerB> = "partner_b";
template <> inline constexpr std::string_view column_name<unions::Start> = "start";
template <> inline constexpr std::string_view column_name<unions::End> = "end";
template <> inline constexpr std::string_view column_name<unions::EndReason> = "end_reason";
template <> inline constexpr std::string_view column_name<unions::MarriageDate> = "marriage_date";
template <> inline constexpr std::string_view column_name<filiations::Parent> = "parent";
template <> inline constexpr std::string_view column_name<filiations::Child> = "child";
template <> inline constexpr std::string_view column_name<filiations::Upbringing> = "upbringing";
template <> inline constexpr std::string_view column_name<episodes::Person> = "person_id";
template <> inline constexpr std::string_view column_name<episodes::Start> = "start";
template <> inline constexpr std::string_view column_name<episodes::End> = "end";
template <> inline constexpr std::string_view column_name<episodes::State> = "state";
template <> inline constexpr std::string_view column_name<episodes::Wage> = "wage";
template <> inline constexpr std::string_view column_name<droits_rg::Person> = "person_id";
template <> inline constexpr std::string_view column_name<droits_rg::Year> = "year";
template <> inline constexpr std::string_view column_name<droits_rg::SalairePorteAuCompte> = "salaire_porte_au_compte";
template <> inline constexpr std::string_view column_name<droits_rg::TrimestresCotises> = "trimestres_cotises";
template <> inline constexpr std::string_view column_name<droits_rg::TrimestresAssimiles> = "trimestres_assimiles";
template <> inline constexpr std::string_view column_name<pensions::Person> = "person_id";
template <> inline constexpr std::string_view column_name<pensions::Regime> = "regime";
template <> inline constexpr std::string_view column_name<pensions::Kind> = "kind";
template <> inline constexpr std::string_view column_name<pensions::Start> = "start";
template <> inline constexpr std::string_view column_name<pensions::MonthlyAmount> = "monthly_amount";
template <> inline constexpr std::string_view column_name<alignment_log::Year> = "year";
template <> inline constexpr std::string_view column_name<alignment_log::Event> = "event";
template <> inline constexpr std::string_view column_name<alignment_log::Sex> = "sex";
template <> inline constexpr std::string_view column_name<alignment_log::AgeMin> = "age_min";
template <> inline constexpr std::string_view column_name<alignment_log::AgeMax> = "age_max";
template <> inline constexpr std::string_view column_name<alignment_log::Exposed> = "exposed";
template <> inline constexpr std::string_view column_name<alignment_log::Target> = "target";
template <> inline constexpr std::string_view column_name<alignment_log::Realized> = "realized";
template <> inline constexpr std::string_view column_name<alignment_log::Theta> = "theta";
template <> inline constexpr std::string_view column_name<alignment_log::Status> = "status";

template <class T>
inline constexpr bool kIsId = false;
template <class Tag, class Rep>
inline constexpr bool kIsId<Id<Tag, Rep>> = true;

/// Colonne de sortie d'une colonne du schéma, selon le type de ses valeurs.
template <class C>
ColumnData convert_column(const Population& pop) {
    using V = typename C::value_type;
    const auto view = pop.get<C>();
    ColumnData out{std::string{column_name<C>}, Int32Data{}, {}};
    if constexpr (std::is_same_v<V, Date>) {
        Date32Data d;
        for (const Date x : view) {
            d.v.push_back(date32(x));
        }
        out.values = std::move(d);
    } else if constexpr (std::is_same_v<V, std::optional<Date>>) {
        Date32Data d;
        for (const auto& x : view) {
            d.v.push_back(x ? date32(*x) : 0);
            out.valid.push_back(x ? 1 : 0);
        }
        out.values = std::move(d);
    } else if constexpr (kIsId<V>) {
        Int64Data d;
        for (const V x : view) {
            d.v.push_back(x.is_valid() ? static_cast<std::int64_t>(x.value()) : -1);
        }
        out.values = std::move(d);
    } else if constexpr (std::is_same_v<V, Cents> || std::is_same_v<V, Count>) {
        Int64Data d;
        for (const V x : view) {
            d.v.push_back(x.value());
        }
        out.values = std::move(d);
    } else if constexpr (std::is_same_v<V, Trimestres>) {
        Int32Data d;
        for (const V x : view) {
            d.v.push_back(x.value());
        }
        out.values = std::move(d);
    } else if constexpr (std::is_same_v<V, Year>) {
        Int32Data d;
        for (const V x : view) {
            d.v.push_back(static_cast<int>(x));
        }
        out.values = std::move(d);
    } else if constexpr (std::is_same_v<V, int>) {
        Int32Data d;
        d.v.assign(view.begin(), view.end());
        out.values = std::move(d);
    } else if constexpr (std::is_same_v<V, double>) {
        Float64Data d;
        d.v.assign(view.begin(), view.end());
        out.values = std::move(d);
    } else if constexpr (std::is_enum_v<V>) {
        DictData d{{}, dictionary<V>()};
        for (const V x : view) {
            d.codes.push_back(code(x));
        }
        out.values = std::move(d);
    } else {
        static_assert(sizeof(V) == 0, "type de colonne sans conversion de sortie");
    }
    return out;
}

/// Table du schéma, toutes colonnes : scenario, replication, id, puis les colonnes.
template <class TableT>
TableData dump_table(const Population& pop, const RunKeys& keys) {
    using Tag = typename TableT::tag;
    TableData t;
    add_keys(t, keys);
    const std::size_t rows = pop.size<Tag>();
    t.columns.push_back(int64_col("id"));
    for (std::size_t r = 0; r < rows; ++r) {
        push_keys(t, keys);
        i64(t.columns[2]).push_back(static_cast<std::int64_t>(r));
    }
    [&]<class... Cs>(TypeList<Cs...>) { (t.columns.push_back(convert_column<Cs>(pop)), ...); }(
        typename TableT::columns{});
    return t;
}

}  // namespace

TableData alignment_table(const Population& pop, const RunKeys& keys) {
    return dump_table<AlignmentLogTable>(pop, keys);
}

std::string_view panel_table_name(scenario::PanelTable t) noexcept {
    switch (t) {
        case scenario::PanelTable::Persons: return "persons";
        case scenario::PanelTable::Unions: return "unions";
        case scenario::PanelTable::Filiations: return "filiations";
        case scenario::PanelTable::Episodes: return "episodes";
        case scenario::PanelTable::DroitsRg: return "droits_rg";
        case scenario::PanelTable::Pensions: return "pensions";
    }
    return "?";
}

TableData panel_table(const Population& pop, scenario::PanelTable t, const RunKeys& keys) {
    switch (t) {
        case scenario::PanelTable::Persons: return dump_table<PersonsTable>(pop, keys);
        case scenario::PanelTable::Unions: return dump_table<UnionsTable>(pop, keys);
        case scenario::PanelTable::Filiations: return dump_table<FiliationsTable>(pop, keys);
        case scenario::PanelTable::Episodes: return dump_table<EpisodesTable>(pop, keys);
        case scenario::PanelTable::DroitsRg: return dump_table<DroitsRgTable>(pop, keys);
        case scenario::PanelTable::Pensions: return dump_table<PensionsTable>(pop, keys);
    }
    return {};
}

}  // namespace microsim::output
