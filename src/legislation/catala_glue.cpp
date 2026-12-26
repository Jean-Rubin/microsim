#include "catala_glue.hpp"

#include <algorithm>
#include <limits>
#include <mutex>

namespace microsim::legislation::detail {

const catala_code_position kAdapterPosition = {"src/legislation (adaptateur C++)", 0, 0, 0, 0};

namespace {

// catala_do() prend une fonction sans argument : l'état du lot lui est passé par
// une variable propre au thread.
struct RunState {
    RowFunction row;
    const void* context;
    std::size_t next;
    std::size_t end;
    std::optional<LegislationError> adapter_error;
};

thread_local RunState* current_run = nullptr;
thread_local LegislationError raised_error = LegislationError::Other;
int rows_done_sentinel = 0;
int adapter_error_sentinel = 0;

// Verrou du runtime Catala : voir run_rows. Inutile avec le runtime corrigé
// (MICROSIM_CATALA_RUNTIME_PATCH, cmake/catala_runtime_patch.cmake), dont tout
// l'état modifié pendant un calcul est propre au thread.
#if !MICROSIM_CATALA_THREAD_SAFE_RUNTIME
std::mutex runtime_mutex;
#endif

LegislationError to_error(catala_error_code code) noexcept {
    switch (code) {
        case catala_assertion_failed: return LegislationError::AssertionFailed;
        case catala_no_value: return LegislationError::NoValue;
        case catala_conflict: return LegislationError::Conflict;
        case catala_division_by_zero: return LegislationError::DivisionByZero;
        default: return LegislationError::Other;
    }
}

}  // namespace
}  // namespace microsim::legislation::detail

// Fonctions appelées par le runtime C : liaison C. Elles ne doivent créer aucun
// objet C++ non trivialement destructible, car une erreur Catala les quitte par
// longjmp.
extern "C" {

static void* microsim_catala_on_error(const struct catala_error* error) {
    microsim::legislation::detail::raised_error = microsim::legislation::detail::to_error(error->code);
    return nullptr;
}

static void* microsim_catala_run_rows(void) {
    using namespace microsim::legislation::detail;
    RunState& run = *current_run;
    for (; run.next < run.end; ++run.next) {
        const auto e = run.row(run.context, run.next);
        if (e) {
            run.adapter_error = e;
            return &adapter_error_sentinel;
        }
    }
    return &rows_done_sentinel;
}

// Défaut du runtime Catala 1.3.2 (catala_runtime.c, catala_init) : au premier
// appel, `zconst_100` est alloué par le malloc par défaut de GMP, avant que
// catala_init n'installe son propre allocateur ; chaque appel suivant le
// réinitialise et perd ce premier bloc (8 octets, une fois par processus).
// On ne peut pas corriger le code généré : on le signale à LeakSanitizer,
// uniquement pour cette fonction. Sans sanitizer, ce symbole n'est pas utilisé.
// Défini une seule fois pour tout le processus. Voir docs/mesures-catala-J1.md.
const char* __lsan_default_suppressions(void) { return "leak:catala_init\n"; }

}  // extern "C"

namespace microsim::legislation::detail {

std::vector<RowFailure> run_rows(std::size_t n, RowFunction row, const void* context, std::size_t rows_per_free) {
    std::vector<RowFailure> failures;
#if !MICROSIM_CATALA_THREAD_SAFE_RUNTIME
    const std::lock_guard lock(runtime_mutex);
#endif

    // Le gestionnaire d'erreurs du runtime est global : on l'installe une fois.
    // Il n'écrit que dans des variables propres au thread.
    static std::once_flag handler_installed;
    std::call_once(handler_installed, [] { register_error_handler(&microsim_catala_on_error); });

    RunState run{row, context, 0, 0, std::nullopt};
    current_run = &run;
    rows_per_free = std::max<std::size_t>(rows_per_free, 1);
    for (std::size_t chunk = 0; chunk < n; chunk += rows_per_free) {
        run.next = chunk;
        run.end = std::min(n, chunk + rows_per_free);
        while (run.next < run.end) {
            // catala_do réinitialise le runtime puis pose son point de reprise :
            // après une erreur, on repart de la ligne suivante.
            void* result = catala_do(&microsim_catala_run_rows);
            if (result == &rows_done_sentinel) {
                break;
            }
            const LegislationError e = result == &adapter_error_sentinel ? *run.adapter_error : raised_error;
            failures.push_back(RowFailure{run.next, e});
            run.adapter_error.reset();
            ++run.next;
            // Défaut du runtime Catala 1.3.2 : catala_malloc est un allocateur par
            // incrément qui n'aligne pas, et le chemin d'erreur (catala_print d'une
            // assertion) y alloue des chaînes de longueur quelconque. La suite du
            // tas serait désalignée (UBSan : « misaligned address »). On repart
            // d'un tas neuf : les lignes déjà calculées ont été copiées.
            catala_free_all();
        }
        // Tout ce que Catala a alloué (y compris via GMP) est libéré d'un bloc ;
        // les résultats ont déjà été copiés dans les colonnes de sortie.
        catala_free_all();
    }
    current_run = nullptr;
    return failures;
}

BatchResult to_batch_result(const std::vector<RowFailure>& failures, std::span<const PersonId> person) {
    if (failures.empty()) {
        return {};
    }
    std::vector<LegislationFailure> out;
    out.reserve(failures.size());
    for (const RowFailure& f : failures) {
        out.push_back(LegislationFailure{f.row < person.size() ? person[f.row] : PersonId::invalid(), f.error});
    }
    return std::unexpected(std::move(out));
}

CATALA_DATE to_catala(Date d) {
    const std::chrono::year_month_day ymd{d};
    return catala_new_date(static_cast<long>(static_cast<int>(ymd.year())),
                           static_cast<unsigned long>(static_cast<unsigned>(ymd.month())),
                           static_cast<unsigned long>(static_cast<unsigned>(ymd.day())));
}

std::optional<std::int64_t> to_int64(CATALA_INT v) {
    if (mpz_fits_slong_p(v) == 0) {
        return std::nullopt;
    }
    return static_cast<std::int64_t>(mpz_get_si(v));
}

std::optional<std::int64_t> to_optional_int64(const CATALA_OPTION(CATALA_INT) v) {
    return v->code == catala_option_none ? std::nullopt : to_int64(static_cast<CATALA_INT>(v->payload));
}

std::optional<Trimestres> to_trimestres(CATALA_INT v) {
    const auto i = to_int64(v);
    if (!i || *i < std::numeric_limits<std::int32_t>::min() || *i > std::numeric_limits<std::int32_t>::max()) {
        return std::nullopt;
    }
    return Trimestres{static_cast<std::int32_t>(*i)};
}

std::optional<Cents> to_cents(CATALA_MONEY v) {
    const auto i = to_int64(v);
    if (!i) {
        return std::nullopt;
    }
    return Cents{*i};
}

Date to_date(CATALA_DATE d) {
    const std::chrono::year_month_day ymd{std::chrono::year{static_cast<int>(dc_date_year(d))},
                                          std::chrono::month{static_cast<unsigned>(dc_date_month(d))},
                                          std::chrono::day{static_cast<unsigned>(dc_date_day(d))}};
    return std::chrono::sys_days{ymd};
}

std::optional<Date> to_optional_date(const CATALA_OPTION(CATALA_DATE) d) {
    return d->code == catala_option_none ? std::nullopt
                                         : std::optional<Date>{to_date(static_cast<CATALA_DATE>(d->payload))};
}

namespace {

/// v × `echelle`, si c'est un entier exact qui tient sur 64 bits.
std::optional<std::int64_t> multiple_exact(CATALA_DEC v, unsigned long echelle) {
    // Les mpz_t sont des structures C : rien à détruire si une erreur Catala
    // survenait (aucune ne peut survenir ici). Leur mémoire vient du tas Catala.
    mpz_t scaled;
    mpz_init(scaled);
    mpz_mul_ui(scaled, mpq_numref(v), echelle);
    if (mpz_divisible_p(scaled, mpq_denref(v)) == 0) {
        return std::nullopt;
    }
    mpz_divexact(scaled, scaled, mpq_denref(v));
    return to_int64(scaled);
}

}  // namespace

std::optional<Taux> to_taux(CATALA_DEC v) {
    const auto i = multiple_exact(v, 100'000UL);
    if (!i || *i < std::numeric_limits<std::int32_t>::min() || *i > std::numeric_limits<std::int32_t>::max()) {
        return std::nullopt;
    }
    return Taux{static_cast<std::int32_t>(*i)};
}

std::optional<CentiPoints> to_centipoints(CATALA_DEC v) {
    const auto i = multiple_exact(v, 100UL);
    return i ? std::optional<CentiPoints>{CentiPoints{*i}} : std::nullopt;
}

std::optional<ValeurPoint> to_valeur_point(CATALA_DEC v) {
    const auto i = multiple_exact(v, 10'000UL);
    if (!i || *i < std::numeric_limits<ValeurPoint::rep>::min() || *i > std::numeric_limits<ValeurPoint::rep>::max()) {
        return std::nullopt;
    }
    return ValeurPoint{static_cast<ValeurPoint::rep>(*i)};
}

}  // namespace microsim::legislation::detail
