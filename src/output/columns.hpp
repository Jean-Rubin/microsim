#pragma once

// Aides internes à la construction des tables de sortie (tâches 10 et 11) :
// dictionnaires des énumérations, colonnes typées, clés scenario et replication.
// En-tête privé de microsim_output, partagé par tables.cpp et paired.cpp.

#include "microsim/output/table_data.hpp"
#include "microsim/output/tables.hpp"
#include "microsim/population/enums.hpp"
#include "microsim/types.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace microsim::output::detail {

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
    static constexpr auto values = kRegimes;
    static constexpr std::string_view name(Regime v) {
        switch (v) {
            case Regime::Rg: return "rg";
            case Regime::AgircArrco: return "agirc_arrco";
            case Regime::Sre: return "sre";
            case Regime::Cnracl: return "cnracl";
            case Regime::Rafp: return "rafp";
        }
        return "?";
    }
};
template <>
struct Names<Inaptitude> {
    static constexpr std::array values{Inaptitude::Aucune, Inaptitude::Inapte, Inaptitude::ExInvalide};
    static constexpr std::string_view name(Inaptitude v) {
        switch (v) {
            case Inaptitude::Aucune: return "aucune";
            case Inaptitude::Inapte: return "inapte";
            case Inaptitude::ExInvalide: return "ex_invalide";
        }
        return "?";
    }
};
template <>
struct Names<VersantFp> {
    static constexpr std::array values{VersantFp::Etat, VersantFp::TerritorialHospitalier};
    static constexpr std::string_view name(VersantFp v) {
        switch (v) {
            case VersantFp::Etat: return "etat";
            case VersantFp::TerritorialHospitalier: return "territorial_hospitalier";
        }
        return "?";
    }
};
template <>
struct Names<DebutAvant> {
    static constexpr std::array values{DebutAvant::Ans16, DebutAvant::Ans17, DebutAvant::Ans18, DebutAvant::Ans20,
                                       DebutAvant::Ans21};
    static constexpr std::string_view name(DebutAvant v) {
        switch (v) {
            case DebutAvant::Ans16: return "avant_16_ans";
            case DebutAvant::Ans17: return "avant_17_ans";
            case DebutAvant::Ans18: return "avant_18_ans";
            case DebutAvant::Ans20: return "avant_20_ans";
            case DebutAvant::Ans21: return "avant_21_ans";
        }
        return "?";
    }
};
template <>
struct Names<DepartAnticipe> {
    static constexpr std::array values{DepartAnticipe::CarriereLongue};
    static constexpr std::string_view name(DepartAnticipe v) {
        switch (v) {
            case DepartAnticipe::CarriereLongue: return "carriere_longue";
        }
        return "?";
    }
};
template <>
struct Names<RegleCumul> {
    static constexpr std::array values{RegleCumul::Anciennes, RegleCumul::Nouvelles};
    static constexpr std::string_view name(RegleCumul v) {
        switch (v) {
            case RegleCumul::Anciennes: return "anciennes";
            case RegleCumul::Nouvelles: return "nouvelles";
        }
        return "?";
    }
};
template <>
struct Names<PensionKind> {
    static constexpr std::array values{PensionKind::DroitPropre, PensionKind::Reversion,
                                       PensionKind::NouvellePension, PensionKind::ReversionNouvelle,
                                       PensionKind::Progressive};
    static constexpr std::string_view name(PensionKind v) {
        switch (v) {
            case PensionKind::DroitPropre: return "droit_propre";
            case PensionKind::Reversion: return "reversion";
            case PensionKind::NouvellePension: return "nouvelle_pension";
            case PensionKind::ReversionNouvelle: return "reversion_nouvelle";
            case PensionKind::Progressive: return "retraite_progressive";
        }
        return "?";
    }
};
template <>
struct Names<EtatDroitReversion> {
    static constexpr std::array values{EtatDroitReversion::EnAttente, EtatDroitReversion::Revisable,
                                       EtatDroitReversion::DefinitiveEntiere, EtatDroitReversion::DefinitiveReduite,
                                       EtatDroitReversion::Eteinte, EtatDroitReversion::Suspendue};
    static constexpr std::string_view name(EtatDroitReversion v) {
        switch (v) {
            case EtatDroitReversion::EnAttente: return "en_attente";
            case EtatDroitReversion::Revisable: return "revisable";
            case EtatDroitReversion::DefinitiveEntiere: return "definitive_entiere";
            case EtatDroitReversion::DefinitiveReduite: return "definitive_reduite";
            case EtatDroitReversion::Eteinte: return "eteinte";
            case EtatDroitReversion::Suspendue: return "suspendue";
        }
        return "?";
    }
};
template <>
struct Names<PartnerPool> {
    static constexpr std::array values{PartnerPool::OtherSex, PartnerPool::SameSex};
    static constexpr std::string_view name(PartnerPool v) {
        switch (v) {
            case PartnerPool::OtherSex: return "other_sex";
            case PartnerPool::SameSex: return "same_sex";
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

inline ColumnData int32_col(std::string name) {
    return ColumnData{std::move(name), Int32Data{}, {}};
}
inline ColumnData int64_col(std::string name) {
    return ColumnData{std::move(name), Int64Data{}, {}};
}
template <class E>
ColumnData dict_col(std::string name) {
    return ColumnData{std::move(name), DictData{{}, dictionary<E>()}, {}};
}

inline std::vector<std::int32_t>& i32(ColumnData& c) {
    return std::get<Int32Data>(c.values).v;
}
inline std::vector<std::int64_t>& i64(ColumnData& c) {
    return std::get<Int64Data>(c.values).v;
}
inline std::vector<std::int8_t>& codes(ColumnData& c) {
    return std::get<DictData>(c.values).codes;
}

/// Colonnes scenario et replication en tête de table.
inline std::vector<std::string> scenario_dictionary(const RunKeys& keys) {
    return keys.scenarios.empty() ? std::vector<std::string>{keys.scenario} : keys.scenarios;
}
inline void add_keys(TableData& t, const RunKeys& keys) {
    t.columns.push_back(ColumnData{"scenario", DictData{{}, scenario_dictionary(keys)}, {}});
    t.columns.push_back(int32_col("replication"));
}
/// Code du scénario dans son dictionnaire, sans copie.
inline std::int8_t scenario_code(const RunKeys& keys) {
    if (keys.scenarios.empty()) {
        return 0;
    }
    const auto it = std::ranges::find(keys.scenarios, keys.scenario);
    assert(it != keys.scenarios.end());
    return static_cast<std::int8_t>(it - keys.scenarios.begin());
}
inline void push_keys(TableData& t, const RunKeys& keys) {
    codes(t.columns[0]).push_back(scenario_code(keys));
    i32(t.columns[1]).push_back(static_cast<std::int32_t>(keys.replication));
}

inline std::int32_t date32(Date d) {
    return static_cast<std::int32_t>(d.time_since_epoch().count());
}

}  // namespace microsim::output::detail
