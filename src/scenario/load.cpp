// Chargement des scénarios (tâche 10) : chaîne `extends`, fusion, --set, décodage
// par les descripteurs (scenario/describe.hpp), contrôles, forme canonique.
// Sémantique : docs/scenarios.md. Seul fichier, avec output/, où toml++ apparaît.

#include "microsim/scenario/load.hpp"

#include "microsim/calibration/poids.hpp"
#include "microsim/io/sha256.hpp"
#include "microsim/scenario/describe.hpp"
#include "microsim/scenario/toml_text.hpp"

#include <toml++/toml.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <map>
#include <optional>
#include <ratio>
#include <set>
#include <sstream>
#include <string>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

namespace microsim::scenario {

namespace fs = std::filesystem;

// Chaque membre de chaque structure est décrit (scenario/describe.hpp).
static_assert(fully_described<DayRange>() && fully_described<YearRange>() && fully_described<CentsRange>());
static_assert(fully_described<SyntheticParams::UnionLaw>() && fully_described<SyntheticParams::PastFertility>());
static_assert(fully_described<SyntheticParams::ArriveesTardives>());
static_assert(fully_described<SyntheticParams::EdgeCases>() && fully_described<DepartsPassesParams>());
static_assert(fully_described<SyntheticParams>());
static_assert(fully_described<InaptitudeParams>() && fully_described<InaptitudeParams::Loi>());
static_assert(fully_described<MortalityParams>() && fully_described<LabourParams>() &&
              fully_described<SortiesSeniorsParams>() && fully_described<SalaireParams>());
static_assert(fully_described<FertilityParams>() && fully_described<DepartureParams>());
static_assert(fully_described<HasardCaleParams>() && fully_described<ValeurOptionParams>());
static_assert(fully_described<ImmigrationParams>());
static_assert(fully_described<QuotiteRange>() && fully_described<CumulEmploiParams>());
static_assert(fully_described<ThetaBounds>() && fully_described<EngineParams>());
static_assert(fully_described<legislation::ReformeRg>() && fully_described<legislation::ReformeAgircArrco>() &&
              fully_described<legislation::ReformeAspa>() && fully_described<legislation::ReformeFp>() &&
              fully_described<legislation::ReformeCumul>() && fully_described<legislation::NonRecoursAspaParams>());
static_assert(fully_described<RunSection>());
static_assert(fully_described<LegislationSection>() && fully_described<AlignmentSection>() &&
              fully_described<ImmigrationSection>());
static_assert(fully_described<CalageParams>() && fully_described<CalageSection>());
static_assert(fully_described<ChecksSection>() && fully_described<OutputSection>());
static_assert(fully_described<Scenario>());

// --- Noms des énumérations ------------------------------------------------------

namespace {

template <class E>
struct EnumNames;

#define MICROSIM_ENUM_NAMES(E, ...)                                                    \
    template <>                                                                        \
    struct EnumNames<E> {                                                              \
        static constexpr std::array values = {__VA_ARGS__};                            \
    };

using NE = std::pair<DepartureModule, std::string_view>;
MICROSIM_ENUM_NAMES(DepartureModule, NE{DepartureModule::TauxPlein, "taux_plein"},
                    NE{DepartureModule::HasardCale, "hasard_cale"},
                    NE{DepartureModule::ValeurOption, "valeur_option"})
using NB = std::pair<BackendKind, std::string_view>;
MICROSIM_ENUM_NAMES(BackendKind, NB{BackendKind::Catala, "catala"}, NB{BackendKind::Native, "native"})
using NA = std::pair<AlignmentSource, std::string_view>;
MICROSIM_ENUM_NAMES(AlignmentSource, NA{AlignmentSource::None, "none"}, NA{AlignmentSource::Fictive, "fictive"},
                    NA{AlignmentSource::File, "file"})
using NM = std::pair<FamilleMarges, std::string_view>;
MICROSIM_ENUM_NAMES(FamilleMarges, NM{FamilleMarges::Population, "population"},
                    NM{FamilleMarges::SituationConjugale, "situation_conjugale"}, NM{FamilleMarges::Durees, "durees"},
                    NM{FamilleMarges::Pensions, "pensions"})
using NI = std::pair<ImmigrationSource, std::string_view>;
MICROSIM_ENUM_NAMES(ImmigrationSource, NI{ImmigrationSource::None, "none"}, NI{ImmigrationSource::File, "file"})
using NO = std::pair<legislation::AffiliationAvpf, std::string_view>;
MICROSIM_ENUM_NAMES(legislation::AffiliationAvpf, NO{legislation::AffiliationAvpf::Aucune, "aucune"},
                    NO{legislation::AffiliationAvpf::Imputee, "imputee"})
using NC = std::pair<AlignmentCheckMode, std::string_view>;
MICROSIM_ENUM_NAMES(AlignmentCheckMode, NC{AlignmentCheckMode::Report, "report"}, NC{AlignmentCheckMode::Fail, "fail"})
using NV = std::pair<ValidateMode, std::string_view>;
MICROSIM_ENUM_NAMES(ValidateMode, NV{ValidateMode::Auto, "auto"}, NV{ValidateMode::Yes, "yes"},
                    NV{ValidateMode::No, "no"})
using NU = std::pair<AuditMode, std::string_view>;
MICROSIM_ENUM_NAMES(AuditMode, NU{AuditMode::None, "none"}, NU{AuditMode::Yearly, "yearly"})
using NZ = std::pair<Compression, std::string_view>;
MICROSIM_ENUM_NAMES(Compression, NZ{Compression::Zstd, "zstd"}, NZ{Compression::None, "none"})
using NP = std::pair<PanelTable, std::string_view>;
MICROSIM_ENUM_NAMES(PanelTable, NP{PanelTable::Persons, "persons"}, NP{PanelTable::Unions, "unions"},
                    NP{PanelTable::Filiations, "filiations"}, NP{PanelTable::Episodes, "episodes"},
                    NP{PanelTable::DroitsRg, "droits_rg"}, NP{PanelTable::DroitsAgircArrco, "droits_agirc_arrco"},
                    NP{PanelTable::DroitsFp, "droits_fp"}, NP{PanelTable::Pensions, "pensions"},
                    NP{PanelTable::DroitsReversion, "droits_reversion"}, NP{PanelTable::Allocations, "allocations"},
                    NP{PanelTable::ReductionsCumul, "reductions_cumul"}, NP{PanelTable::DroitsCumul, "droits_cumul"})
using NR = std::pair<legislation::PlafondRessources, std::string_view>;
MICROSIM_ENUM_NAMES(legislation::PlafondRessources, NR{legislation::PlafondRessources::Applique, "applique"},
                    NR{legislation::PlafondRessources::Supprime, "supprime"})

#undef MICROSIM_ENUM_NAMES

template <class E>
concept NamedEnum = requires { EnumNames<E>::values; };

template <NamedEnum E>
std::string_view enum_to_name(E e) {
    for (const auto& [v, n] : EnumNames<E>::values) {
        if (v == e) {
            return n;
        }
    }
    return "?";
}

template <NamedEnum E>
std::string enum_choices() {
    std::string s = "chaîne parmi {";
    bool first = true;
    for (const auto& [v, n] : EnumNames<E>::values) {
        s += first ? "" : ", ";
        s += '"';
        s += n;
        s += '"';
        first = false;
    }
    return s + "}";
}

// --- Traits des feuilles --------------------------------------------------------

template <class T>
inline constexpr bool kIsStdArray = false;
template <class T, std::size_t N>
inline constexpr bool kIsStdArray<std::array<T, N>> = true;

template <class T>
inline constexpr bool kIsVector = false;
template <class T>
inline constexpr bool kIsVector<std::vector<T>> = true;

template <class T>
inline constexpr bool kIsDuration = false;
template <class R, class P>
inline constexpr bool kIsDuration<std::chrono::duration<R, P>> = true;

template <class T>
inline constexpr bool kIsQuantity = false;
template <class Tag, class Rep>
inline constexpr bool kIsQuantity<Quantity<Tag, Rep>> = true;

template <class D>
std::string_view duration_unit() {
    using P = typename D::period;
    if constexpr (std::is_same_v<P, std::chrono::years::period>) {
        return "années";
    } else if constexpr (std::is_same_v<P, std::chrono::months::period>) {
        return "mois";
    } else if constexpr (std::is_same_v<P, std::chrono::days::period>) {
        return "jours";
    } else if constexpr (std::is_same_v<P, std::chrono::hours::period>) {
        return "heures";
    } else {
        static_assert(sizeof(D) == 0, "unité de durée non prévue");
    }
}

template <class Q>
std::string_view quantity_unit() {
    if constexpr (std::is_same_v<Q, Cents>) {
        return "centimes";
    } else if constexpr (std::is_same_v<Q, Taux>) {
        return "cent-millièmes";
    } else if constexpr (std::is_same_v<Q, Jours>) {
        return "jours";
    } else if constexpr (std::is_same_v<Q, Trimestres>) {
        return "trimestres";
    } else if constexpr (std::is_same_v<Q, NombreEnfants>) {
        return "enfants";
    } else if constexpr (std::is_same_v<Q, Quotite>) {
        return "centièmes";
    } else {
        static_assert(sizeof(Q) == 0, "grandeur non prévue dans les scénarios");
    }
}

/// Type attendu, en clair, pour les messages d'erreur et le schéma.
template <class T>
std::string expected_type() {
    if constexpr (std::is_same_v<T, std::string>) {
        return "chaîne";
    } else if constexpr (std::is_same_v<T, InputFile>) {
        return "chemin de fichier (chaîne)";
    } else if constexpr (std::is_same_v<T, InputDir>) {
        return "chemin de dossier (chaîne)";
    } else if constexpr (std::is_same_v<T, double>) {
        return "flottant fini";
    } else if constexpr (std::is_same_v<T, Year>) {
        return "année (entier)";
    } else if constexpr (std::is_same_v<T, Date>) {
        return "date (AAAA-MM-JJ)";
    } else if constexpr (std::is_same_v<T, bool>) {
        return "booléen (true ou false)";
    } else if constexpr (std::is_integral_v<T>) {
        return "entier dans [" + std::to_string(std::numeric_limits<T>::min()) + ", " +
               std::to_string(std::numeric_limits<T>::max()) + "]";
    } else if constexpr (kIsDuration<T>) {
        return "entier (" + std::string{duration_unit<T>()} + ")";
    } else if constexpr (kIsQuantity<T>) {
        return "entier (" + std::string{quantity_unit<T>()} + ")";
    } else if constexpr (NamedEnum<T>) {
        return enum_choices<T>();
    } else if constexpr (kIsStdArray<T>) {
        return "tableau de " + std::to_string(std::tuple_size_v<T>) + " × " +
               expected_type<typename T::value_type>();
    } else if constexpr (kIsVector<T>) {
        return "tableau de " + expected_type<typename T::value_type>();
    } else if constexpr (detail::kIsOptional<T>) {
        return expected_type<typename T::value_type>() + " (facultatif)";
    } else if constexpr (Described<T>) {
        return "table";
    } else {
        static_assert(sizeof(T) == 0, "type de champ non prévu dans les scénarios");
    }
}

std::string_view node_type_name(const toml::node& n) {
    switch (n.type()) {
        case toml::node_type::none:
            return "rien";
        case toml::node_type::table:
            return "table";
        case toml::node_type::array:
            return "tableau";
        case toml::node_type::string:
            return "chaîne";
        case toml::node_type::integer:
            return "entier";
        case toml::node_type::floating_point:
            return "flottant";
        case toml::node_type::boolean:
            return "booléen";
        case toml::node_type::date:
            return "date";
        case toml::node_type::time:
            return "heure";
        case toml::node_type::date_time:
            return "date-heure";
    }
    return "?";
}

std::string node_text(const toml::node& n) {
    std::ostringstream os;
    if (n.is_table()) {
        os << "table";
    } else {
        os << node_type_name(n) << ' ';
        n.visit([&os](const auto& v) { os << v; });
    }
    std::string s = os.str();
    if (s.size() > 80) {
        s = s.substr(0, 77) + "...";
    }
    return s;
}

// --- Décodage -----------------------------------------------------------------

struct DecodeContext {
    ScenarioErrors& errors;
    std::string source;
    fs::path base_dir;  ///< dossier de référence des chemins relatifs
};

void add_error(DecodeContext& ctx, ScenarioErrorKind kind, const std::string& key, std::string expected,
               const toml::node* found) {
    ScenarioError e{kind, ctx.source, key, std::move(expected), found ? node_text(*found) : std::string{}};
    if (found != nullptr && found->source().begin.line != 0) {
        e.line = found->source().begin.line;
        e.column = found->source().begin.column;
    }
    ctx.errors.push_back(std::move(e));
}

std::string join_key(std::string_view prefix, std::string_view key) {
    return prefix.empty() ? std::string{key} : std::string{prefix} + "." + std::string{key};
}

template <class T>
void decode_value(toml::node& node, T& out, const std::string& key, DecodeContext& ctx);

class TableDecoder {
public:
    TableDecoder(toml::table& tbl, std::string prefix, DecodeContext& ctx) : tbl_{tbl}, prefix_{std::move(prefix)}, ctx_{ctx} {}

    void allow(std::string_view key) { known_.emplace(key); }

    template <class T>
    void field(std::string_view key, T& ref, std::string_view /*doc*/) {
        known_.emplace(key);
        if (toml::node* n = tbl_.get(key)) {
            decode_value(*n, ref, join_key(prefix_, key), ctx_);
        }
    }
    template <class T>
    void flatten(T& ref) {
        describe(*this, ref);
    }
    template <class T>
    void omit(T& /*ref*/, std::string_view /*reason*/) {}

    void finish() {
        for (auto&& [k, v] : tbl_) {
            if (!known_.contains(std::string{k.str()})) {
                std::string choices = "une clé parmi {";
                bool first = true;
                for (const auto& kk : known_) {
                    choices += first ? "" : ", ";
                    choices += kk;
                    first = false;
                }
                choices += "}";
                ScenarioError e{ScenarioErrorKind::UnknownKey, ctx_.source, join_key(prefix_, k.str()),
                                std::move(choices), node_text(v)};
                if (k.source().begin.line != 0) {
                    e.line = k.source().begin.line;
                    e.column = k.source().begin.column;
                }
                ctx_.errors.push_back(std::move(e));
            }
        }
    }

private:
    toml::table& tbl_;
    std::string prefix_;
    DecodeContext& ctx_;
    std::set<std::string> known_;
};

template <class I>
bool decode_integer(toml::node& node, I& out, const std::string& key, DecodeContext& ctx, const std::string& expected) {
    const auto* v = node.as_integer();
    if (v == nullptr) {
        add_error(ctx, ScenarioErrorKind::WrongType, key, expected, &node);
        return false;
    }
    const std::int64_t x = v->get();
    if (!std::in_range<I>(x)) {
        add_error(ctx, ScenarioErrorKind::OutOfRange, key, expected, &node);
        return false;
    }
    out = static_cast<I>(x);
    return true;
}

std::string resolve_path(const std::string& written, const DecodeContext& ctx) {
    fs::path p{written};
    if (p.is_relative()) {
        p = ctx.base_dir / p;
    }
    return p.lexically_normal().string();
}

template <class T>
void decode_value(toml::node& node, T& out, const std::string& key, DecodeContext& ctx) {
    if constexpr (std::is_same_v<T, std::string>) {
        if (auto* s = node.as_string()) {
            out = s->get();
        } else {
            add_error(ctx, ScenarioErrorKind::WrongType, key, expected_type<T>(), &node);
        }
    } else if constexpr (std::is_same_v<T, InputFile> || std::is_same_v<T, InputDir>) {
        // Chemin relatif au fichier qui le déclare : réécrit en absolu dans le
        // document, pour que la fusion ne perde pas son origine.
        if (auto* s = node.as_string()) {
            if (!s->get().empty()) {
                s->get() = resolve_path(s->get(), ctx);
            }
            out.path = s->get();
        } else {
            add_error(ctx, ScenarioErrorKind::WrongType, key, expected_type<T>(), &node);
        }
    } else if constexpr (std::is_same_v<T, double>) {
        double x = 0.0;
        if (const auto* f = node.as_floating_point()) {
            x = f->get();
        } else if (const auto* i = node.as_integer()) {
            // Un entier est accepté pour un flottant s'il est représenté exactement.
            constexpr std::int64_t kExact = std::int64_t{1} << 53;
            if (i->get() > kExact || i->get() < -kExact) {
                add_error(ctx, ScenarioErrorKind::OutOfRange, key, "entier exact en flottant (|n| ≤ 2⁵³)", &node);
                return;
            }
            x = static_cast<double>(i->get());
        } else {
            add_error(ctx, ScenarioErrorKind::WrongType, key, expected_type<T>(), &node);
            return;
        }
        if (!std::isfinite(x)) {
            add_error(ctx, ScenarioErrorKind::OutOfRange, key, expected_type<T>(), &node);
            return;
        }
        out = x;
    } else if constexpr (std::is_same_v<T, Year>) {
        int y = 0;
        if (decode_integer(node, y, key, ctx, expected_type<T>())) {
            if (y < -32767 || y > 32767) {
                add_error(ctx, ScenarioErrorKind::OutOfRange, key, "année dans [-32767, 32767]", &node);
                return;
            }
            out = Year{y};
        }
    } else if constexpr (std::is_same_v<T, Date>) {
        // Date locale TOML seulement : ni chaîne, ni date avec heure.
        const auto* d = node.as_date();
        if (d == nullptr) {
            add_error(ctx, ScenarioErrorKind::WrongType, key, expected_type<T>(), &node);
            return;
        }
        const toml::date v = d->get();
        const std::chrono::year_month_day ymd{std::chrono::year{static_cast<int>(v.year)},
                                              std::chrono::month{static_cast<unsigned>(v.month)},
                                              std::chrono::day{static_cast<unsigned>(v.day)}};
        if (!ymd.ok()) {
            add_error(ctx, ScenarioErrorKind::OutOfRange, key, "date valide du calendrier", &node);
            return;
        }
        out = Date{ymd};
    } else if constexpr (std::is_same_v<T, bool>) {
        if (const auto* b = node.as_boolean()) {
            out = b->get();
        } else {
            add_error(ctx, ScenarioErrorKind::WrongType, key, expected_type<T>(), &node);
        }
    } else if constexpr (std::is_integral_v<T>) {
        decode_integer(node, out, key, ctx, expected_type<T>());
    } else if constexpr (kIsDuration<T> || kIsQuantity<T>) {
        using Rep = std::conditional_t<kIsDuration<T>, typename T::rep, typename T::rep>;
        Rep r{};
        if (decode_integer(node, r, key, ctx, expected_type<T>())) {
            out = T{r};
        }
    } else if constexpr (NamedEnum<T>) {
        const auto* s = node.as_string();
        if (s == nullptr) {
            add_error(ctx, ScenarioErrorKind::WrongType, key, expected_type<T>(), &node);
            return;
        }
        for (const auto& [v, n] : EnumNames<T>::values) {
            if (n == s->get()) {
                out = v;
                return;
            }
        }
        add_error(ctx, ScenarioErrorKind::InvalidValue, key, expected_type<T>(), &node);
    } else if constexpr (detail::kIsOptional<T>) {
        typename T::value_type v{};
        const std::size_t before = ctx.errors.size();
        decode_value(node, v, key, ctx);
        if (ctx.errors.size() == before) {
            out = v;
        }
    } else if constexpr (kIsStdArray<T> || kIsVector<T>) {
        auto* arr = node.as_array();
        if (arr == nullptr) {
            add_error(ctx, ScenarioErrorKind::WrongType, key, expected_type<T>(), &node);
            return;
        }
        if constexpr (kIsStdArray<T>) {
            if (arr->size() != std::tuple_size_v<T>) {
                add_error(ctx, ScenarioErrorKind::OutOfRange, key, expected_type<T>(), &node);
                return;
            }
        } else {
            out.assign(arr->size(), typename T::value_type{});
        }
        for (std::size_t i = 0; i < arr->size(); ++i) {
            decode_value((*arr)[i], out[i], key + "[" + std::to_string(i) + "]", ctx);
        }
    } else if constexpr (Described<T>) {
        auto* tbl = node.as_table();
        if (tbl == nullptr) {
            add_error(ctx, ScenarioErrorKind::WrongType, key, expected_type<T>(), &node);
            return;
        }
        TableDecoder d{*tbl, key, ctx};
        describe(d, out);
        d.finish();
    } else {
        static_assert(sizeof(T) == 0, "type de champ non prévu dans les scénarios");
    }
}

/// Décode un document entier (racine). `allow_extends` : fichier de scénario.
void decode_document(toml::table& root, Scenario& out, DecodeContext& ctx, bool allow_extends) {
    TableDecoder d{root, "", ctx};
    if (allow_extends) {
        d.allow("extends");
        if (toml::node* e = root.get("extends"); e != nullptr && !e->is_string()) {
            add_error(ctx, ScenarioErrorKind::WrongType, "extends", "chemin de fichier (chaîne)", e);
        }
    }
    describe(d, out);
    d.finish();
}

// --- Encodage -----------------------------------------------------------------

/// Forme d'encodage : canonique (chemins remplacés par les empreintes) ou
/// schéma (valeurs par défaut, champs absents signalés).
struct EncodeContext {
    bool canonical = true;
    ScenarioErrors* errors = nullptr;
    std::vector<InputDigest>* inputs = nullptr;
};

void input_error(EncodeContext& ctx, const std::string& key, const std::string& path, std::string_view what) {
    if (ctx.errors != nullptr) {
        ctx.errors->push_back(ScenarioError{ScenarioErrorKind::Io, "scénario résolu", key, std::string{what}, path});
    }
}

template <class T>
std::optional<toml_text::Value> encode_value(const T& v, const std::string& key, EncodeContext& ctx);

class TableEncoder {
public:
    TableEncoder(toml_text::Table& out, std::string prefix, EncodeContext& ctx)
        : out_{out}, prefix_{std::move(prefix)}, ctx_{ctx} {}

    template <class T>
    void field(std::string_view key, T& ref, std::string_view doc) {
        auto v = encode_value(ref, join_key(prefix_, key), ctx_);
        out_.entries.push_back(toml_text::Entry{std::string{key}, std::string{doc}, expected_type<T>(), std::move(v)});
    }
    template <class T>
    void flatten(T& ref) {
        describe(*this, ref);
    }
    template <class T>
    void omit(T& /*ref*/, std::string_view /*reason*/) {}

private:
    toml_text::Table& out_;
    std::string prefix_;
    EncodeContext& ctx_;
};

std::optional<toml_text::Value> encode_input_file(const std::string& path, const std::string& key, EncodeContext& ctx) {
    if (path.empty()) {
        return std::nullopt;
    }
    if (!ctx.canonical) {
        return toml_text::Value{path};
    }
    auto h = io::sha256_file(path);
    if (!h) {
        input_error(ctx, key, path, "fichier d'entrée lisible");
        return std::nullopt;
    }
    if (ctx.inputs != nullptr) {
        ctx.inputs->push_back(InputDigest{key, path, *h});
    }
    return toml_text::Value{"sha256:" + *h};
}

std::optional<toml_text::Value> encode_input_dir(const std::string& path, const std::string& key, EncodeContext& ctx) {
    if (path.empty()) {
        return std::nullopt;
    }
    if (!ctx.canonical) {
        return toml_text::Value{path};
    }
    std::error_code ec;
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator{path, ec}) {
        if (entry.is_regular_file()) {
            files.push_back(entry.path());
        }
    }
    if (ec) {
        input_error(ctx, key, path, "dossier d'entrée lisible");
        return std::nullopt;
    }
    std::ranges::sort(files);
    auto tbl = std::make_shared<toml_text::Table>();
    for (const auto& f : files) {
        const std::string name = f.filename().string();
        auto h = io::sha256_file(f);
        if (!h) {
            input_error(ctx, key + "/" + name, f.string(), "fichier d'entrée lisible");
            continue;
        }
        if (ctx.inputs != nullptr) {
            ctx.inputs->push_back(InputDigest{key + "/" + name, f.string(), *h});
        }
        tbl->entries.push_back(toml_text::Entry{name, "", "", toml_text::Value{"sha256:" + *h}});
    }
    return toml_text::Value{std::move(tbl)};
}

template <class T>
std::optional<toml_text::Value> encode_value(const T& v, const std::string& key, EncodeContext& ctx) {
    using toml_text::Value;
    if constexpr (std::is_same_v<T, std::string>) {
        return Value{v};
    } else if constexpr (std::is_same_v<T, InputFile>) {
        return encode_input_file(v.path, key, ctx);
    } else if constexpr (std::is_same_v<T, InputDir>) {
        return encode_input_dir(v.path, key, ctx);
    } else if constexpr (std::is_same_v<T, double>) {
        return Value{v};
    } else if constexpr (std::is_same_v<T, Year>) {
        return Value{std::int64_t{static_cast<int>(v)}};
    } else if constexpr (std::is_same_v<T, Date>) {
        const std::chrono::year_month_day ymd{v};
        return Value{toml_text::LocalDate{static_cast<int>(ymd.year()), static_cast<unsigned>(ymd.month()),
                                          static_cast<unsigned>(ymd.day())}};
    } else if constexpr (std::is_same_v<T, bool>) {
        return Value{v};
    } else if constexpr (std::is_integral_v<T>) {
        return Value{static_cast<std::int64_t>(v)};
    } else if constexpr (kIsDuration<T>) {
        return Value{static_cast<std::int64_t>(v.count())};
    } else if constexpr (kIsQuantity<T>) {
        return Value{static_cast<std::int64_t>(v.value())};
    } else if constexpr (NamedEnum<T>) {
        return Value{std::string{enum_to_name(v)}};
    } else if constexpr (detail::kIsOptional<T>) {
        if (!v.has_value()) {
            return std::nullopt;
        }
        return encode_value(*v, key, ctx);
    } else if constexpr (kIsStdArray<T> || kIsVector<T>) {
        toml_text::Array arr;
        for (std::size_t i = 0; i < v.size(); ++i) {
            auto e = encode_value(v[i], key + "[" + std::to_string(i) + "]", ctx);
            if (e) {
                arr.push_back(std::move(*e));
            }
        }
        return Value{std::make_shared<toml_text::Array>(std::move(arr))};
    } else if constexpr (Described<T>) {
        auto tbl = std::make_shared<toml_text::Table>();
        TableEncoder enc{*tbl, key, ctx};
        describe(enc, const_cast<T&>(v));  // les visiteurs d'encodage ne modifient rien
        return Value{std::move(tbl)};
    } else {
        static_assert(sizeof(T) == 0, "type de champ non prévu dans les scénarios");
    }
}

toml_text::Table encode_scenario(const Scenario& s, EncodeContext& ctx) {
    toml_text::Table root;
    TableEncoder enc{root, "", ctx};
    describe(enc, const_cast<Scenario&>(s));  // les visiteurs d'encodage ne modifient rien
    return root;
}

// --- Fusion -------------------------------------------------------------------

/// Fusionne `overlay` dans `base` : tables fusionnées en profondeur, tout le
/// reste (scalaires, tableaux, tableaux de tables) remplacé en entier.
void merge_into(toml::table& base, const toml::table& overlay, const std::string& prefix, DecodeContext& ctx) {
    for (auto&& [k, v] : overlay) {
        const std::string key = join_key(prefix, k.str());
        toml::node* existing = base.get(k.str());
        if (existing != nullptr && existing->is_table() && v.is_table()) {
            merge_into(*existing->as_table(), *v.as_table(), key, ctx);
        } else if (existing != nullptr && existing->is_table() != v.is_table()) {
            add_error(ctx, ScenarioErrorKind::WrongType, key,
                      existing->is_table() ? "table (comme dans la base)" : "valeur (comme dans la base)", &v);
        } else {
            base.insert_or_assign(k.str(), v);
        }
    }
}

// --- --set ----------------------------------------------------------------------

bool is_bare_key(std::string_view k) {
    return !k.empty() && std::ranges::all_of(k, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
    });
}

std::optional<toml::table> parse_set(const std::string& text, DecodeContext& ctx) {
    const auto eq = text.find('=');
    auto bad = [&](std::string expected) {
        ctx.errors.push_back(ScenarioError{ScenarioErrorKind::BadSet, ctx.source, "", std::move(expected), text});
        return std::nullopt;
    };
    if (eq == std::string::npos) {
        return bad("clé=valeur");
    }
    std::string key = text.substr(0, eq);
    const std::string value = text.substr(eq + 1);
    std::vector<std::string> parts;
    for (std::size_t start = 0;;) {
        const auto dot = key.find('.', start);
        parts.push_back(key.substr(start, dot == std::string::npos ? std::string::npos : dot - start));
        if (dot == std::string::npos) {
            break;
        }
        start = dot + 1;
    }
    if (!std::ranges::all_of(parts, is_bare_key)) {
        return bad("clé de la forme a.b.c ([A-Za-z0-9_-] par segment)");
    }
    if (parts.front() == "extends") {
        return bad("pas de --set extends : les surcouches s'écrivent dans des fichiers");
    }
    toml::parse_result parsed = toml::parse("v = " + value, ctx.source);
    if (!parsed) {
        return bad("valeur TOML (une chaîne s'écrit entre guillemets : --set 'name=\"x\"')");
    }
    toml::table& t = parsed.table();
    toml::node* v = t.get("v");
    if (v == nullptr || t.size() != 1) {
        return bad("une seule valeur TOML");
    }
    toml::table leaf;
    leaf.insert_or_assign(parts.back(), *v);
    for (auto it = parts.rbegin() + 1; it != parts.rend(); ++it) {
        toml::table outer;
        outer.insert_or_assign(*it, std::move(leaf));
        leaf = std::move(outer);
    }
    return leaf;
}

// --- Chaîne de fichiers -----------------------------------------------------------

struct LoadedFile {
    fs::path path;
    toml::table table;
};

constexpr std::size_t kMaxChain = 16;

std::optional<std::vector<LoadedFile>> load_chain(const fs::path& leaf, ScenarioErrors& errors) {
    std::vector<LoadedFile> chain;  // de la feuille à la racine
    std::vector<fs::path> seen;
    fs::path next = fs::absolute(leaf).lexically_normal();
    std::string from = "ligne de commande";
    while (true) {
        std::error_code ec;
        const fs::path canon = fs::weakly_canonical(next, ec);
        const fs::path id = ec ? next : canon;
        if (std::ranges::find(seen, id) != seen.end()) {
            errors.push_back(ScenarioError{ScenarioErrorKind::Cycle, from, "extends", "chaîne sans cycle", next.string()});
            return std::nullopt;
        }
        if (seen.size() == kMaxChain) {
            errors.push_back(ScenarioError{ScenarioErrorKind::Cycle, from, "extends",
                                           "au plus " + std::to_string(kMaxChain) + " fichiers", next.string()});
            return std::nullopt;
        }
        seen.push_back(id);
        if (!fs::is_regular_file(next, ec)) {
            errors.push_back(ScenarioError{ScenarioErrorKind::Io, from, from == "ligne de commande" ? "" : "extends",
                                           "fichier de scénario lisible", next.string()});
            return std::nullopt;
        }
        toml::parse_result r = toml::parse_file(next.string());
        if (!r) {
            const auto& err = r.error();
            errors.push_back(ScenarioError{ScenarioErrorKind::Syntax, next.string(), "", "TOML valide",
                                           std::string{err.description()}, err.source().begin.line,
                                           err.source().begin.column});
            return std::nullopt;
        }
        chain.push_back(LoadedFile{next, std::move(r.table())});
        const toml::node* ext = chain.back().table.get("extends");
        if (ext == nullptr) {
            break;
        }
        const auto* s = ext->as_string();
        if (s == nullptr) {
            break;  // signalé au décodage du fichier
        }
        from = next.string();
        fs::path p{s->get()};
        next = (p.is_relative() ? next.parent_path() / p : p).lexically_normal();
    }
    std::ranges::reverse(chain);
    return chain;
}

// --- Contrôles du scénario résolu --------------------------------------------------

std::string date_text(Date d) {
    const std::chrono::year_month_day ymd{d};
    char buf[16];
    std::snprintf(buf, sizeof buf, "%04d-%02u-%02u", static_cast<int>(ymd.year()),
                  static_cast<unsigned>(ymd.month()), static_cast<unsigned>(ymd.day()));
    return buf;
}

void check_scenario(const Scenario& s, ScenarioErrors& errors) {
    auto err = [&](ScenarioErrorKind kind, std::string key, std::string expected, std::string found = {}) {
        errors.push_back(ScenarioError{kind, "scénario résolu", std::move(key), std::move(expected), std::move(found)});
    };
    if (s.name.empty()) {
        err(ScenarioErrorKind::MissingKey, "name", "nom du scénario");
    } else if (s.name.size() > 64 || !std::ranges::all_of(s.name, [](char c) {
                   return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
               })) {
        err(ScenarioErrorKind::InvalidValue, "name", "1 à 64 caractères [a-z0-9_-]", s.name);
    }
    if (s.run.households == 0) {
        err(ScenarioErrorKind::InvalidValue, "run.households", "au moins 1", "0");
    }
    if (s.run.replications == 0 || s.run.replications > kMaxReplications) {
        err(ScenarioErrorKind::InvalidValue, "run.replications", "dans [1, 2²⁴]", std::to_string(s.run.replications));
    }
    if (s.run.last_year < s.synthetic.t0) {
        err(ScenarioErrorKind::InvalidValue, "run.last_year", "au moins synthetic.t0",
            std::to_string(static_cast<int>(s.run.last_year)));
    }
    if (s.legislation.baremes.path.empty()) {
        err(ScenarioErrorKind::MissingKey, "legislation.baremes", "chemin du dossier des barèmes");
    }
    if (s.legislation.hypotheses_macro.path.empty()) {
        err(ScenarioErrorKind::MissingKey, "legislation.hypotheses_macro", "chemin du fichier des hypothèses");
    }
    if (s.legislation.fonction_publique.path.empty()) {
        err(ScenarioErrorKind::MissingKey, "legislation.fonction_publique",
            "chemin du fichier des parts de la fonction publique");
    }
    if (s.legislation.carriere_longue.path.empty()) {
        err(ScenarioErrorKind::MissingKey, "legislation.carriere_longue",
            "chemin du fichier des âges de carrière longue");
    }
    if (s.legislation.duree_requise_avant_2023.path.empty()) {
        err(ScenarioErrorKind::MissingKey, "legislation.duree_requise_avant_2023",
            "chemin du fichier des durées requises d'avant septembre 2023");
    }
    if (s.legislation.cumul_emploi_retraite.path.empty()) {
        err(ScenarioErrorKind::MissingKey, "legislation.cumul_emploi_retraite",
            "chemin du fichier des seuils du cumul d'un emploi et d'une retraite");
    }
    if (s.legislation.retraite_progressive.path.empty()) {
        err(ScenarioErrorKind::MissingKey, "legislation.retraite_progressive",
            "chemin du fichier des conditions de la retraite progressive");
    }
    if (s.legislation.demographie.path.empty()) {
        err(ScenarioErrorKind::MissingKey, "legislation.demographie", "chemin du dossier démographique (params/demographie)");
    }
    if (s.legislation.taux_emploi.path.empty()) {
        err(ScenarioErrorKind::MissingKey, "legislation.taux_emploi", "chemin du fichier des taux d'emploi observés");
    }
    if (s.alignment.source == AlignmentSource::File && s.alignment.file.path.empty()) {
        err(ScenarioErrorKind::MissingKey, "alignment.file", "fichier des cibles (source = \"file\")");
    }
    if (s.immigration.source == ImmigrationSource::File && s.immigration.file.path.empty()) {
        err(ScenarioErrorKind::MissingKey, "immigration.file", "population et solde migratoire de l'Insee (source = \"file\")");
    }
    const legislation::AvpfParams& avpf = s.legislation.avpf;
    for (const Taux part : {avpf.part_meres_avant_1978, avpf.part_jeune_enfant, avpf.part_famille_nombreuse, avpf.part_peres}) {
        if (part < Taux{0} || part > Taux{100'000}) {
            err(ScenarioErrorKind::InvalidValue, "legislation.avpf", "une part va de 0 à 100000 (cent-millièmes)");
        }
    }
    const legislation::NonRecoursAspaParams& nr = s.legislation.non_recours_aspa;
    constexpr double kUn = 100'000.0;
    if (nr.coefficient < Taux{0}) {
        err(ScenarioErrorKind::InvalidValue, "legislation.non_recours_aspa.coefficient", "un coefficient positif ou nul");
    }
    for (const auto& [cle, taux] : {std::pair{"personnes_seules", nr.personnes_seules}, std::pair{"couples", nr.couples}}) {
        for (const Taux t : taux) {
            const double effectif = static_cast<double>(nr.coefficient.value()) * static_cast<double>(t.value()) / kUn;
            if (t < Taux{0} || t > Taux{100'000} || effectif > kUn) {
                err(ScenarioErrorKind::InvalidValue, join_key("legislation.non_recours_aspa", cle),
                    "chaque taux, et son produit par le coefficient, va de 0 à 100000 (cent-millièmes)");
            }
        }
    }
    if (auto reason = check_alignment(AlignmentParams{s.alignment.theta, {}})) {
        err(ScenarioErrorKind::InvalidValue, "alignment.theta", std::string{*reason});
    }
    if (const CalageSection& c = s.calage; !c.params.marges.empty()) {
        for (std::size_t i = 0; i < c.params.marges.size(); ++i) {
            if (std::ranges::count(c.params.marges, c.params.marges[i]) > 1) {
                err(ScenarioErrorKind::InvalidValue, "calage.marges", "chaque famille une seule fois",
                    std::string{enum_to_name(c.params.marges[i])});
                break;
            }
        }
        if (!bornes_valides({c.params.rapport_min, c.params.rapport_max})) {
            err(ScenarioErrorKind::InvalidValue, "calage.rapport_min",
                "0 <= rapport_min < 1 < rapport_max",
                std::to_string(c.params.rapport_min) + " et " + std::to_string(c.params.rapport_max));
        }
        if (c.population.path.empty()) {
            err(ScenarioErrorKind::MissingKey, "calage.population", "chemin de la population de l'Insee");
        }
        if (c.moments.path.empty()) {
            err(ScenarioErrorKind::MissingKey, "calage.moments", "chemin des moments publiés");
        }
    }
    // Réforme de l'âge d'ouverture (tâche 11, SPEC.md § 7.5). La date d'effet est
    // obligatoire : un décalage sans date s'appliquerait dès T0, alors que le
    // rejeu a planifié les départs de T0 avec le droit en vigueur. Un 1er janvier,
    // pour que les leviers restent constants dans chaque année civile (propriété P
    // de TauxPlein, engine/departure.hpp).
    const legislation::ReformeRg& rf = s.legislation.reforme_rg;
    constexpr std::string_view kEffet = "legislation.reforme_rg.decalage_aod_effet_a_partir_du";
    if (rf.decalage_age_ouverture_droits && !rf.decalage_aod_effet_a_partir_du) {
        err(ScenarioErrorKind::MissingKey, std::string{kEffet},
            "date d'effet du décalage de l'âge d'ouverture (obligatoire avec decalage_age_ouverture_droits)");
    }
    const auto check_effet = [&](std::string_view key, const std::optional<Date>& effet, std::string_view motif) {
        if (!effet) {
            return;
        }
        const std::chrono::year_month_day e{*effet};
        if (e.month() != std::chrono::January || e.day() != std::chrono::day{1}) {
            err(ScenarioErrorKind::InvalidValue, std::string{key}, "un 1er janvier", date_text(*effet));
        } else if (e.year() <= s.synthetic.t0) {
            err(ScenarioErrorKind::InvalidValue, std::string{key},
                "au plus tôt le 1er janvier de synthetic.t0 + 1 (" + std::string{motif} + ")", date_text(*effet));
        }
    };
    check_effet(kEffet, rf.decalage_aod_effet_a_partir_du,
                "le rejeu planifie les départs de T0 avec le droit en vigueur");
    if ((rf.decalage_aod_nes_a_partir_du || rf.decalage_aod_effet_a_partir_du) && !rf.decalage_age_ouverture_droits) {
        err(ScenarioErrorKind::MissingKey, "legislation.reforme_rg.decalage_age_ouverture_droits",
            "décalage de l'âge d'ouverture (son champ d'application est donné sans lui)");
    }
    // Réforme de la durée requise : même règle. L'audit recalcule les pensions du rejeu avec la loi du
    // scénario ; la date garantit que le levier ne les vise pas.
    constexpr std::string_view kEffetDuree = "legislation.reforme_rg.decalage_duree_effet_a_partir_du";
    if (rf.decalage_duree_requise && !rf.decalage_duree_effet_a_partir_du) {
        err(ScenarioErrorKind::MissingKey, std::string{kEffetDuree},
            "date d'effet du décalage de la durée requise (obligatoire avec decalage_duree_requise)");
    }
    if (!rf.decalage_duree_requise && rf.decalage_duree_effet_a_partir_du) {
        err(ScenarioErrorKind::MissingKey, "legislation.reforme_rg.decalage_duree_requise",
            "décalage de la durée requise (sa date d'effet est donnée sans lui)");
    }
    check_effet(kEffetDuree, rf.decalage_duree_effet_a_partir_du,
                "le rejeu liquide les pensions de T0 avec le droit en vigueur");
    // Réforme de la réversion (J2, tâche 8) : mêmes règles, car le rejeu ouvre les
    // réversions des veuves et des veufs de T0 avec le droit en vigueur.
    constexpr std::string_view kEffetReversion = "legislation.reforme_rg.reversion_effet_a_partir_du";
    const bool leviers_reversion = rf.plafond_ressources_reversion || rf.taux_reversion || rf.age_reversion ||
                                   rf.heures_smic_plafond_reversion || rf.coefficient_menage_reversion ||
                                   rf.abattement_activite_reversion || rf.taux_majoration_reversion;
    if (leviers_reversion && !rf.reversion_effet_a_partir_du) {
        err(ScenarioErrorKind::MissingKey, std::string{kEffetReversion},
            "date d'effet de la réforme de la réversion (obligatoire avec un de ses leviers)");
    }
    if (!leviers_reversion && rf.reversion_effet_a_partir_du) {
        err(ScenarioErrorKind::MissingKey, "legislation.reforme_rg.plafond_ressources_reversion",
            "au moins un levier de la réversion (la date d'effet est donnée seule)");
    }
    check_effet(kEffetReversion, rf.reversion_effet_a_partir_du,
                "le rejeu ouvre les réversions de T0 avec le droit en vigueur");
    // Réforme du minimum contributif (J3, tâche 7) : même règle.
    constexpr std::string_view kEffetMinimum = "legislation.reforme_rg.minimum_effet_a_partir_du";
    const bool leviers_minimum = rf.coefficient_minimum_simple || rf.coefficient_minimum_majore ||
                                 rf.seuil_minimum_majore || rf.coefficient_plafond_minimum;
    if (leviers_minimum && !rf.minimum_effet_a_partir_du) {
        err(ScenarioErrorKind::MissingKey, std::string{kEffetMinimum},
            "date d'effet de la réforme du minimum contributif (obligatoire avec un de ses leviers)");
    }
    if (!leviers_minimum && rf.minimum_effet_a_partir_du) {
        err(ScenarioErrorKind::MissingKey, "legislation.reforme_rg.coefficient_minimum_majore",
            "au moins un levier du minimum contributif (la date d'effet est donnée seule)");
    }
    check_effet(kEffetMinimum, rf.minimum_effet_a_partir_du, "le rejeu liquide les pensions de T0 avec le droit en vigueur");
    // Réforme de l'Agirc-Arrco (J3, tâche 6) : même règle, une date pour tous ses leviers.
    const legislation::ReformeAgircArrco& aa = s.legislation.reforme_agirc_arrco;
    constexpr std::string_view kEffetAgircArrco = "legislation.reforme_agirc_arrco.effet_a_partir_du";
    legislation::ReformeAgircArrco sans_date = aa;
    sans_date.effet_a_partir_du.reset();
    const bool leviers_aa = sans_date != legislation::ReformeAgircArrco{};
    if (leviers_aa && !aa.effet_a_partir_du) {
        err(ScenarioErrorKind::MissingKey, std::string{kEffetAgircArrco},
            "date d'effet de la réforme de l'Agirc-Arrco (obligatoire avec un de ses leviers)");
    }
    if (!leviers_aa && aa.effet_a_partir_du) {
        err(ScenarioErrorKind::MissingKey, "legislation.reforme_agirc_arrco.coefficient_valeur_service",
            "au moins un levier de l'Agirc-Arrco (la date d'effet est donnée seule)");
    }
    check_effet(kEffetAgircArrco, aa.effet_a_partir_du, "le rejeu liquide les pensions de T0 avec le droit en vigueur");
    for (const auto& [cle, valeur] : {std::pair{"coefficient_valeur_achat", aa.coefficient_valeur_achat},
                                      std::pair{"coefficient_valeur_service", aa.coefficient_valeur_service}}) {
        if (valeur && *valeur <= Taux{0}) {
            err(ScenarioErrorKind::InvalidValue, join_key("legislation.reforme_agirc_arrco", cle), "plus de 0",
                std::to_string(valeur->value()));
        }
    }
    // Réforme de l'ASPA (J3, tâche 10) : même règle ; l'âge ne descend pas sous celui à partir
    // duquel le modèle examine les foyers.
    const legislation::ReformeAspa& as = s.legislation.reforme_aspa;
    constexpr std::string_view kEffetAspa = "legislation.reforme_aspa.effet_a_partir_du";
    const bool leviers_aspa = as.coefficient_montant_seul || as.coefficient_montant_couple || as.age ||
                              as.age_carriere_longue;
    if (leviers_aspa && !as.effet_a_partir_du) {
        err(ScenarioErrorKind::MissingKey, std::string{kEffetAspa},
            "date d'effet de la réforme de l'ASPA (obligatoire avec un de ses leviers)");
    }
    if (!leviers_aspa && as.effet_a_partir_du) {
        err(ScenarioErrorKind::MissingKey, "legislation.reforme_aspa.coefficient_montant_seul",
            "au moins un levier de l'ASPA (la date d'effet est donnée seule)");
    }
    check_effet(kEffetAspa, as.effet_a_partir_du, "le rejeu ouvre les allocations de T0 avec le droit en vigueur");
    for (const auto& [cle, age] :
         {std::pair{"age", as.age}, std::pair{"age_carriere_longue", as.age_carriere_longue}}) {
        if (age && *age < legislation::kAgeExamenAspa) {
            err(ScenarioErrorKind::InvalidValue, join_key("legislation.reforme_aspa", cle), "au moins 720 mois (60 ans)",
                std::to_string(age->count()));
        }
    }
    // Réforme de la pension publique (J4, tâche 11) : même règle.
    const legislation::ReformeFp& fp = s.legislation.reforme_fp;
    constexpr std::string_view kEffetFp = "legislation.reforme_fp.effet_a_partir_du";
    constexpr std::string_view kAnneesFp = "legislation.reforme_fp.annees_traitement_reference";
    if (fp.annees_traitement_reference && !fp.effet_a_partir_du) {
        err(ScenarioErrorKind::MissingKey, std::string{kEffetFp},
            "date d'effet de la réforme de la pension publique (obligatoire avec un de ses leviers)");
    }
    if (!fp.annees_traitement_reference && fp.effet_a_partir_du) {
        err(ScenarioErrorKind::MissingKey, std::string{kAnneesFp},
            "au moins un levier de la pension publique (la date d'effet est donnée seule)");
    }
    check_effet(kEffetFp, fp.effet_a_partir_du, "le rejeu liquide les pensions de T0 avec le droit en vigueur");
    if (const auto n = fp.annees_traitement_reference; n && (n->count() < 1 || n->count() > 100)) {
        err(ScenarioErrorKind::InvalidValue, std::string{kAnneesFp}, "de 1 à 100 années", std::to_string(n->count()));
    }
    // Réforme du cumul d'un emploi et d'une retraite (J4 bis, tâche 6). Ses leviers visent les
    // nouvelles règles : ils ne changent rien avant le 1er janvier 2027, date du premier seuil
    // publié. Le rejeu, qui suit le droit en vigueur, doit donc s'arrêter avant cette date.
    const legislation::ReformeCumul& cumul = s.legislation.reforme_cumul;
    constexpr std::string_view kCumul = "legislation.reforme_cumul";
    constexpr Year kNouvellesRegles{2027};
    if (cumul.date_application) {
        const std::chrono::year_month_day e{*cumul.date_application};
        if (e.month() != std::chrono::January || e.day() != std::chrono::day{1} || e.year() < kNouvellesRegles) {
            err(ScenarioErrorKind::InvalidValue, join_key(kCumul, "date_application"),
                "un 1er janvier, au plus tôt celui de 2027 (aucun seuil n'est publié avant)",
                date_text(*cumul.date_application));
        }
    }
    if (cumul != legislation::ReformeCumul{} && s.synthetic.t0 > kNouvellesRegles) {
        err(ScenarioErrorKind::InvalidValue, "synthetic.t0",
            "2027 au plus tard avec legislation.reforme_cumul (le rejeu applique le droit en vigueur)",
            std::to_string(static_cast<int>(s.synthetic.t0)));
    }
    if (cumul.coefficient_seuil && *cumul.coefficient_seuil < Taux{0}) {
        err(ScenarioErrorKind::InvalidValue, join_key(kCumul, "coefficient_seuil"), "au moins 0",
            std::to_string(cumul.coefficient_seuil->value()));
    }
    for (const auto& [cle, part] : {std::pair{"part_avant_age_legal", cumul.part_avant_age_legal},
                                    std::pair{"part_apres_age_legal", cumul.part_apres_age_legal}}) {
        if (part && (*part < Taux{0} || *part > Taux{100'000})) {
            err(ScenarioErrorKind::InvalidValue, join_key(kCumul, cle), "de 0 à 100000 (100 %)",
                std::to_string(part->value()));
        }
    }
    // Annonce des réformes (J5, tâche 11) : une réforme ne s'applique pas avant d'être annoncée.
    if (s.legislation.date_annonce) {
        for (const auto& [cle, effet] :
             {std::pair{kEffet, rf.decalage_aod_effet_a_partir_du}, std::pair{kEffetDuree, rf.decalage_duree_effet_a_partir_du},
              std::pair{kEffetReversion, rf.reversion_effet_a_partir_du}, std::pair{kEffetAspa, as.effet_a_partir_du},
              std::pair{kEffetFp, fp.effet_a_partir_du},
              std::pair{std::string_view{"legislation.reforme_rg.minimum_effet_a_partir_du"}, rf.minimum_effet_a_partir_du},
              std::pair{std::string_view{"legislation.reforme_agirc_arrco.effet_a_partir_du"},
                        s.legislation.reforme_agirc_arrco.effet_a_partir_du}}) {
            if (effet && *s.legislation.date_annonce > *effet) {
                err(ScenarioErrorKind::InvalidValue, "legislation.date_annonce",
                    "au plus tard " + std::string{cle} + " (" + date_text(*effet) + ")",
                    date_text(*s.legislation.date_annonce));
            }
        }
    }
    if (s.output.row_group_rows == 0) {
        err(ScenarioErrorKind::InvalidValue, "output.row_group_rows", "au moins 1", "0");
    }
    std::vector<PanelTable> panel = s.output.panel;
    std::ranges::sort(panel);
    if (std::ranges::adjacent_find(panel) != panel.end()) {
        err(ScenarioErrorKind::InvalidValue, "output.panel", "tables sans doublon");
    }
    SyntheticParams sp = s.synthetic;
    sp.households = s.run.households;
    if (auto r = check_params(sp); !r) {
        err(ScenarioErrorKind::InvalidValue, join_key("synthetic", r.error().field), std::string{r.error().reason});
    }
    if (auto r = check_params(engine_params(s)); !r) {
        const std::string field{r.error().field};
        err(ScenarioErrorKind::InvalidValue, field.starts_with("departure.") ? field : join_key("engine", field),
            std::string{r.error().reason});
    }
}

}  // namespace

// --- API ------------------------------------------------------------------------

std::string_view error_kind_name(ScenarioErrorKind k) noexcept {
    switch (k) {
        case ScenarioErrorKind::Io:
            return "lecture";
        case ScenarioErrorKind::Syntax:
            return "syntaxe";
        case ScenarioErrorKind::UnknownKey:
            return "clé inconnue";
        case ScenarioErrorKind::WrongType:
            return "type";
        case ScenarioErrorKind::OutOfRange:
            return "hors domaine";
        case ScenarioErrorKind::Cycle:
            return "chaîne extends";
        case ScenarioErrorKind::MissingKey:
            return "clé obligatoire absente";
        case ScenarioErrorKind::InvalidValue:
            return "valeur refusée";
        case ScenarioErrorKind::BadSet:
            return "--set";
    }
    return "?";
}

std::string describe(const ScenarioError& e) {
    std::string s = e.source;
    if (e.line != 0) {
        s += ":" + std::to_string(e.line) + ":" + std::to_string(e.column);
    }
    s += " : ";
    s += error_kind_name(e.kind);
    if (!e.key.empty()) {
        s += " « " + e.key + " »";
    }
    if (!e.expected.empty()) {
        s += " ; attendu : " + e.expected;
    }
    if (!e.found.empty()) {
        s += " ; trouvé : " + e.found;
    }
    return s;
}

EngineParams engine_params(const Scenario& s) {
    EngineParams p = s.engine;
    p.departure = s.departure;
    p.alignment.theta = s.alignment.theta;
    return p;
}

std::expected<ResolvedScenario, ScenarioErrors> resolve_scenario(const fs::path& file,
                                                                 std::span<const std::string> sets) {
    ScenarioErrors errors;
    auto chain = load_chain(file, errors);
    if (!chain) {
        return std::unexpected(std::move(errors));
    }

    ResolvedScenario out;
    // 1. Chaque fichier est validé seul (clés, types), chemins rendus absolus.
    for (LoadedFile& f : *chain) {
        DecodeContext ctx{errors, f.path.string(), f.path.parent_path()};
        Scenario scratch;
        decode_document(f.table, scratch, ctx, /*allow_extends=*/true);
        f.table.erase("extends");
        auto h = io::sha256_file(f.path);
        out.chain.push_back(SourceFile{f.path.string(), h ? *h : std::string{}});
    }
    // 2. Chaque --set est une surcouche d'une clé, validée seule.
    std::vector<toml::table> overlays;
    std::error_code ec;
    const fs::path cwd = fs::current_path(ec);
    for (std::size_t i = 0; i < sets.size(); ++i) {
        DecodeContext ctx{errors, "--set n°" + std::to_string(i + 1) + " (" + sets[i] + ")", cwd};
        if (auto t = parse_set(sets[i], ctx)) {
            Scenario scratch;
            decode_document(*t, scratch, ctx, /*allow_extends=*/false);
            overlays.push_back(std::move(*t));
        }
        out.sets.push_back(sets[i]);
    }
    if (!errors.empty()) {
        return std::unexpected(std::move(errors));
    }

    // 3. Fusion, de la racine vers la feuille, puis les --set dans l'ordre.
    DecodeContext merged_ctx{errors, "scénario résolu", fs::path{}};
    toml::table merged = std::move((*chain)[0].table);
    for (std::size_t i = 1; i < chain->size(); ++i) {
        merge_into(merged, (*chain)[i].table, "", merged_ctx);
    }
    for (const toml::table& o : overlays) {
        merge_into(merged, o, "", merged_ctx);
    }

    // 4. Décodage du document fusionné (chemins déjà absolus), contrôles.
    decode_document(merged, out.scenario, merged_ctx, /*allow_extends=*/false);
    if (!errors.empty()) {
        return std::unexpected(std::move(errors));
    }
    if (out.scenario.alignment.source != AlignmentSource::File) {
        out.scenario.alignment.file = {};  // hérité de la base, sans objet pour cette source
    }
    if (out.scenario.immigration.source != ImmigrationSource::File) {
        out.scenario.immigration.file = {};
    }
    if (out.scenario.calage.params.marges.empty()) {
        out.scenario.calage = {};  // sans marge, la section est sans objet
    }
    check_scenario(out.scenario, errors);
    if (!errors.empty()) {
        return std::unexpected(std::move(errors));
    }

    // 5. Forme canonique et hash.
    EncodeContext enc{true, &errors, &out.inputs};
    const toml_text::Table canonical = encode_scenario(out.scenario, enc);
    if (!errors.empty()) {
        return std::unexpected(std::move(errors));
    }
    out.canonical = toml_text::canonical(canonical);
    out.sha256 = io::sha256_hex(out.canonical);
    return out;
}

std::string schema_text() {
    EncodeContext enc{false, nullptr, nullptr};
    Scenario defaults;
    return toml_text::commented(encode_scenario(defaults, enc));
}

}  // namespace microsim::scenario
