#include "microsim/legislation/essai_c.hpp"

// <gmp.h> déclare des surcharges C++ quand __cplusplus est défini : il doit
// être inclus hors du bloc extern "C" (sa garde d'inclusion évite ensuite
// qu'il le soit une seconde fois depuis catala_runtime.h).
#include <gmp.h>

// Les en-têtes générés supposent catala_runtime.h déjà inclus (comme le font
// les .c générés) : l'ordre compte.
extern "C" {
#include <catala_runtime.h>
#include <Essai_c.h>
}

#include <climits>
#include <mutex>

namespace microsim::legislation {
namespace {

static_assert(sizeof(long) == sizeof(std::int64_t),
              "le runtime Catala construit les montants à partir d'un long");

// Position source attachée aux valeurs `contexte` fournies par l'adaptateur.
// Catala ne s'en sert que dans ses messages d'erreur.
const catala_code_position kAdapterPosition = {"src/legislation/essai_c.cpp", 0, 0, 0, 0};

// catala_do() prend une fonction sans argument : le lot en cours lui est passé
// par une variable propre au thread.
struct Batch {
    std::span<const Cents> sam;
    std::span<const Trimestres> trimestres;
    const EssaiContexte* contexte;
    std::span<Cents> pension;
    std::optional<LegislationError> error;
};

thread_local Batch* current_batch = nullptr;
thread_local LegislationError raised_error = LegislationError::Other;
int success_sentinel = 0;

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
}  // namespace microsim::legislation

// Fonctions appelées par le runtime C : liaison C. Elles ne doivent créer
// aucun objet C++ non trivialement destructible, car une erreur Catala les
// quitte par longjmp.
extern "C" {

static void* microsim_essai_on_error(const struct catala_error* error) {
    microsim::legislation::raised_error = microsim::legislation::to_error(error->code);
    return nullptr;
}

static void* microsim_essai_run_batch(void) {
    using namespace microsim::legislation;
    Batch& batch = *current_batch;
    const catala_option* duree_requise = CATALA_NONE;
    if (batch.contexte->duree_requise) {
        duree_requise = catala_some(catala_new_tuple(
            2, catala_new_int(static_cast<long>(batch.contexte->duree_requise->value())),
            &kAdapterPosition));
    }
    for (std::size_t i = 0; i < batch.sam.size(); ++i) {
        EssaiC__Proratisation_in in{};
        in.EssaiC__sam_in = catala_new_money(static_cast<long>(batch.sam[i].value()));
        in.EssaiC__trimestres_in = catala_new_int(static_cast<long>(batch.trimestres[i].value()));
        in.EssaiC__duree_requise_in = duree_requise;
        in.EssaiC__taux_in = CATALA_NONE;
        const EssaiC__Proratisation* out = EssaiC__proratisation(&in);
        if (mpz_fits_slong_p(out->EssaiC__pension) == 0) {
            batch.error = LegislationError::Overflow;
            break;
        }
        batch.pension[i] = microsim::Cents{static_cast<std::int64_t>(mpz_get_si(out->EssaiC__pension))};
    }
    return &success_sentinel;
}

// Défaut du runtime Catala 1.3.2 (catala_runtime.c, catala_init) : au premier
// appel, `zconst_100` est alloué par le malloc par défaut de GMP, avant que
// catala_init n'installe son propre allocateur ; chaque appel suivant le
// réinitialise et perd ce premier bloc (8 octets, une fois par processus).
// On ne peut pas corriger le code généré : on le signale à LeakSanitizer,
// uniquement pour cette fonction. Sans sanitizer, ce symbole n'est pas utilisé.
// Voir docs/mesures-catala-J1.md.
const char* __lsan_default_suppressions(void) { return "leak:catala_init\n"; }

}  // extern "C"

namespace microsim::legislation {

std::expected<void, LegislationError> essai_proratisation(
    std::span<const Cents> sam, std::span<const Trimestres> trimestres,
    const EssaiContexte& contexte, std::span<Cents> pension) noexcept {
    if (sam.size() != trimestres.size() || sam.size() != pension.size()) {
        return std::unexpected(LegislationError::SizeMismatch);
    }

    // Le gestionnaire d'erreurs du runtime est global : on l'installe une fois.
    // Il n'écrit que dans des variables propres au thread.
    static std::once_flag handler_installed;
    std::call_once(handler_installed, [] { register_error_handler(&microsim_essai_on_error); });

    Batch batch{sam, trimestres, &contexte, pension, std::nullopt};
    current_batch = &batch;
    void* result = catala_do(&microsim_essai_run_batch);
    current_batch = nullptr;
    // Tout ce que Catala a alloué pendant le lot (y compris via GMP) est libéré
    // d'un bloc ; les résultats ont déjà été copiés dans `pension`.
    catala_free_all();

    if (result == nullptr) {
        return std::unexpected(raised_error);
    }
    if (batch.error) {
        return std::unexpected(*batch.error);
    }
    return {};
}

}  // namespace microsim::legislation
