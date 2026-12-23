#pragma once

// Module PartnerMatching (étape b1 bis, SPEC.md § 2 et § 3.2) : entrée en
// recherche d'un partenaire, puis appariement de l'année [1er janvier t,
// 1er janvier t+1). Il tourne après MarcheMatrimonial (il lit les fins d'union de
// l'année) et avant Births (qui lit les unions).
//
// 1. Entrée en recherche : une horloge par personne et par an, risque selon
//    l'âge, le sexe et l'existence d'une union passée (MatchingParams). Exposés :
//    majeurs vivants, sans union en cours, qui ne cherchent pas ; à partir de la
//    fin de leur dernière union si elle tombe dans l'année. Le vivier (autre sexe
//    ou même sexe) est tiré dans la clé de l'année d'entrée : il se recalcule à
//    partir de SearchSince et ne change pas tant que la recherche dure.
// 2. Appariement : score symétrique par paire (écart d'âge, écart de diplôme,
//    bruit Philox propre à la paire et à l'année). Les paires admissibles sont
//    prises par score croissant, à égalité par (plus petit, plus grand)
//    PersonId. L'ordre des paires est strict : c'est l'unique appariement stable,
//    il ne dépend ni de l'ordre de parcours ni du nombre de threads.
// 3. L'union commence à la plus tardive des deux entrées en recherche, non
//    mariée. Si un partenaire meurt plus tard dans l'année, la ligne est ajoutée
//    déjà close, par veuvage : une union formée dans l'année n'est exposée à
//    MarcheMatrimonial qu'à partir du 1er janvier suivant.
// 4. Les autres restent en recherche l'année suivante ; un décès y met fin. Une
//    ligne de journal MatchingLog par (vivier, sexe).
//
// La date de l'union tombe toujours dans l'année : deux personnes admissibles l'une
// pour l'autre ne peuvent pas rester toutes deux sans partenaire, donc une paire
// compte au moins un nouvel entrant.
//
// Interdits : parent et enfant, frères et sœurs (un parent commun suffit),
// anciens partenaires. Autres empêchements au mariage : EAD-020.
//
// Nombres aléatoires communs : rien de ce que la législation peut changer n'est
// lu (ni état, ni salaire, ni pension). Une réforme de l'âge ne change aucune union.
//
// Hors du module : les ménages (J2, tâche 5). Les partenaires gardent le leur.

#include "microsim/engine/schedule.hpp"
#include "microsim/engine/transition_params.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/population/schema.hpp"
#include "microsim/population/validate.hpp"
#include "microsim/rng/philox.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace microsim {

struct PartnerMatching {
    using access = Access<Reads<persons::Sex, persons::Diploma, persons::BirthDate, persons::DeathDate,
                                unions::PartnerA, unions::PartnerB, unions::End, filiations::Parent,
                                filiations::Child>,
                          Writes<persons::SearchSince>, Appends<Unions, MatchingLog>>;

    /// `params` doit survivre au module ; check_params(params, bounds) doit réussir.
    explicit PartnerMatching(const EngineParams& params, const ValidationBounds& bounds = {}) noexcept
        : params_{&params}, bounds_{bounds} {}

    void run(View<access> v, const YearContext& ctx) const noexcept;

private:
    const EngineParams* params_;
    ValidationBounds bounds_;
};

// --- Noyau de l'appariement ----------------------------------------------------

namespace matching {

/// Personne en recherche. Un tableau de Seeker est trié par id, sans doublon.
struct Seeker {
    PersonId id;
    Sex sex;
    Diploma diploma;
    Date birth;
    Date since;
    std::optional<Date> death;  // décès dans l'année
    PartnerPool pool;
};

/// Listes de personnes par rang de Seeker (format CSR).
class PersonLists {
public:
    /// `links` : couples (rang, personne) ; `n` : nombre de rangs.
    PersonLists(std::size_t n, std::vector<std::pair<std::uint32_t, PersonId>> links);

    /// Personnes liées au rang i, par identifiant croissant.
    [[nodiscard]] std::span<const PersonId> operator[](std::size_t i) const noexcept {
        return std::span<const PersonId>{persons_}.subspan(offsets_[i], offsets_[i + 1] - offsets_[i]);
    }

private:
    std::vector<std::size_t> offsets_;
    std::vector<PersonId> persons_;
};

/// Liens qui interdisent une paire. `former` est symétrique : un ancien
/// partenaire figure dans la liste des deux.
struct Kinship {
    PersonLists parents;
    PersonLists former;
};

/// Rang d'une paire : ordre total strict sur les paires.
struct PairRank {
    double score;
    PersonId lo;
    PersonId hi;

    [[nodiscard]] friend bool operator<(const PairRank& a, const PairRank& b) noexcept {
        if (a.score < b.score || b.score < a.score) {
            return a.score < b.score;
        }
        return a.lo != b.lo ? a.lo < b.lo : a.hi < b.hi;
    }
};

/// Rang de la paire (a, b), symétrique au bit près.
[[nodiscard]] PairRank pair_rank(const MatchingParams& params, const rng::StreamKey& key, const Seeker& a,
                                 const Seeker& b) noexcept;

/// Les personnes de rangs i et j peuvent-elles former une union ? Symétrique :
/// vivier et sexes, fenêtre d'écart d'âge, tous deux vivants au début, liens.
[[nodiscard]] bool admissible(const MatchingParams& params, std::span<const Seeker> seekers, const Kinship& kin,
                              std::size_t i, std::size_t j) noexcept;

inline constexpr std::uint32_t kUnmatched = 0xFFFF'FFFFU;

/// Rang du partenaire de chacun, ou kUnmatched : résultat de « prendre les paires
/// admissibles par rang croissant ». Calcul par meilleurs choix réciproques : à
/// chaque tour, chacun cherche sa meilleure paire parmi les personnes libres, en
/// s'éloignant de sa date de naissance jusqu'à ce que l'écart d'âge seul dépasse
/// le meilleur score trouvé ; les choix réciproques sont appariés.
[[nodiscard]] std::vector<std::uint32_t> match_seekers(const MatchingParams& params, const rng::StreamKey& key,
                                                       std::span<const Seeker> seekers, const Kinship& kin);

}  // namespace matching

}  // namespace microsim
