#include "microsim/population/demographie.hpp"

#include "../core/semicolon_csv.hpp"
#include "microsim/engine/hazard.hpp"
#include "microsim/engine/transition_params.hpp"

#include <cmath>
#include <optional>
#include <utility>

namespace microsim {

namespace {

/// Avant 18 ans, aucun écart entre diplômes ; la source commence à 30 ans.
constexpr int kAgeSansEcart = 18;
constexpr int kAgeDiplomeMin = 30;
constexpr int kAgeDiplomeMax = 100;
/// Quotient le plus grand d'un diplôme : la certitude n'existe qu'à l'âge ω.
constexpr double kQuotientMax = 0.95;

}  // namespace

TauxMortalite::TauxMortalite(int premiere_annee, const Quotients& quotients, const ParDiplome& par_diplome,
                             const DiplomeParams& diplomes)
    : premiere_{premiere_annee}, n_annees_{static_cast<int>(quotients[0].size())} {
    assert(n_annees_ > 0 && quotients[1].size() == quotients[0].size());
    risques_.assign(2 * 3 * static_cast<std::size_t>(n_annees_) * kAges, 0.0);
    for (const Sex s : {Sex::Male, Sex::Female}) {
        const std::size_t is = sex_index(s);
        for (int g = premiere_ - kAgeMax; g < premiere_ + n_annees_; ++g) {
            std::array<double, 3> part = diplomes.de(s, g);
            const double somme = part[0] + part[1] + part[2];
            for (double& x : part) {
                x /= somme;
            }
            for (int y = std::max(premiere_, g); y < premiere_ + n_annees_ && y - g <= kAgeMax; ++y) {
                const auto a = static_cast<std::size_t>(y - g);
                const auto iy = static_cast<std::size_t>(y - premiere_);
                const double q = quotients[is][iy][a];
                double moyenne = 0.0;
                for (std::size_t d = 0; d < 3; ++d) {
                    moyenne += part[d] * par_diplome[is][a][d];
                }
                std::array<double, 3> survie{};
                double survivants = 0.0;
                for (std::size_t d = 0; d < 3; ++d) {
                    const double qd = std::min(kQuotientMax, q * par_diplome[is][a][d] / moyenne);
                    risques_[indice(is, d, iy, a)] = -std::log1p(-qd);
                    survie[d] = part[d] * (1.0 - qd);
                    survivants += survie[d];
                }
                if (y >= kAnneeDiplomes) {
                    for (std::size_t d = 0; d < 3; ++d) {
                        part[d] = survie[d] / survivants;
                    }
                }
            }
        }
    }
}

TauxFecondite::TauxFecondite(int premiere_annee, const std::vector<ParAge>& naissances, const ParAge& part_en_couple,
                             const Repartition& r)
    : premiere_{premiere_annee}, base_(naissances.size()) {
    const int n = static_cast<int>(naissances.size());
    // Générations qui ont un âge fécond dans le fichier. La plus ancienne a vécu ses années d'avant le
    // fichier aux taux de sa première année.
    for (int g = premiere_ - kAgeMax; g + kAgeMin < premiere_ + n; ++g) {
        std::array<double, kRangs> part{1.0, 0.0, 0.0, 0.0};
        for (std::size_t a = 0; a < kAges; ++a) {
            const int y = g + kAgeMin + static_cast<int>(a) - premiere_;
            if (y >= n) {
                break;
            }
            const double accouchements = naissances[static_cast<std::size_t>(std::max(y, 0))][a] / (1.0 + r.jumeaux);
            const double couple = r.en_couple * part_en_couple[a] + r.hors_couple * (1.0 - part_en_couple[a]);
            double rang = 0.0;
            for (std::size_t k = 0; k < kRangs; ++k) {
                rang += part[k] * r.rang[k];
            }
            if (y >= 0) {
                // Une mère n'est pas exposée pendant le délai qui suit un accouchement.
                const double exposees = 1.0 - r.delai_annees * accouchements;
                base_[static_cast<std::size_t>(y)][a] = accouchements / (couple * rang * exposees);
            }
            for (std::size_t k = kRangs - 1; k > 0; --k) {
                part[k] += part[k - 1] * r.rang[k - 1] * accouchements / rang;
                part[k - 1] -= part[k - 1] * r.rang[k - 1] * accouchements / rang;
            }
        }
    }
}

TauxFecondite::ParAge Demographie::part_en_couple() const noexcept {
    TauxFecondite::ParAge out{};
    for (std::size_t a = 0; a < TauxFecondite::kAges; ++a) {
        // Pendant l'année, de l'âge révolu au 1er janvier (âge atteint − 1) au suivant.
        const int atteint = TauxFecondite::kAgeMin + static_cast<int>(a);
        const auto part = [&](int age) {
            const auto& e = situation.de(Sex::Female, age);
            return e.en_couple() / e.total();
        };
        out[a] = 0.5 * (part(atteint - 1) + part(atteint));
    }
    return out;
}

namespace {

using Erreur = std::unexpected<DemographieError>;

/// Lignes d'un fichier, une par clé (sexe, rang) attendue ; `lire` rend un message en cas d'erreur.
template <class Lire>
[[nodiscard]] std::expected<void, DemographieError> pour_chaque_ligne(const std::filesystem::path& fichier,
                                                                      std::size_t colonnes, Lire&& lire) {
    const auto texte = csv::lire(fichier);
    if (!texte) {
        return Erreur{DemographieError{fichier, 0, texte.error().message}};
    }
    const auto lignes = csv::lignes(*texte, {colonnes});
    if (!lignes) {
        return Erreur{DemographieError{fichier, lignes.error().ligne, lignes.error().message}};
    }
    for (const csv::Ligne& l : *lignes) {
        if (std::string m = lire(l.champs); !m.empty()) {
            return Erreur{DemographieError{fichier, l.numero, std::move(m)}};
        }
    }
    return {};
}

[[nodiscard]] std::optional<std::size_t> sexe(std::string_view s) noexcept {
    return s == "homme" ? std::optional{sex_index(Sex::Male)}
                        : s == "femme" ? std::optional{sex_index(Sex::Female)} : std::nullopt;
}

/// Entiers de [bas, haut] ; faux si l'un d'eux ne s'y lit pas.
template <class Champs, std::size_t N>
[[nodiscard]] bool entiers(const Champs& c, std::size_t premier, std::int64_t bas, std::int64_t haut, double unite,
                           std::array<double, N>& out) {
    for (std::size_t k = 0; k < N; ++k) {
        const auto v = csv::parse_int<std::int64_t>(c[premier + k]);
        if (!v || *v < bas || *v > haut) {
            return false;
        }
        out[k] = static_cast<double>(*v) / unite;
    }
    return true;
}

}  // namespace

std::expected<Demographie, DemographieError> charger_demographie(const std::filesystem::path& dossier) {
    Demographie d;
    const auto incomplet = [](std::filesystem::path f, std::string m) {
        return Erreur{DemographieError{std::move(f), 0, std::move(m)}};
    };

    // Quotients : sexe ; année ; 111 quotients en dix-millionièmes ; source. Années consécutives.
    std::array<int, 2> premiere{};
    const auto f_mort = dossier / "mortalite.csv";
    auto ok = pour_chaque_ligne(f_mort, TauxMortalite::kAges + 3, [&](const auto& c) -> std::string {
        const auto s = sexe(c[0]);
        const auto annee = csv::parse_int<int>(c[1]);
        if (!s || !annee) {
            return "sexe ou année invalide";
        }
        auto& lignes = d.quotients[*s];
        if (lignes.empty()) {
            premiere[*s] = *annee;
        }
        if (*annee != premiere[*s] + static_cast<int>(lignes.size())) {
            return "années non consécutives";
        }
        return entiers(c, 2, 1, 9'500'000, 1e7, lignes.emplace_back()) ? "" : "quotient hors de ]0 ; 0,95]";
    });
    if (!ok) {
        return std::unexpected(ok.error());
    }
    if (d.quotients[0].empty() || d.quotients[0].size() != d.quotients[1].size() || premiere[0] != premiere[1]) {
        return incomplet(f_mort, "années différentes selon le sexe, ou fichier vide");
    }
    d.premiere_annee = premiere[0];

    // Rapports entre diplômes : sexe ; âge ; trois quotients ; source. Âges consécutifs, de 30 à 100 ans.
    std::array<int, 2> age_suivant{kAgeDiplomeMin, kAgeDiplomeMin};
    const auto f_dip = dossier / "mortalite_diplome.csv";
    ok = pour_chaque_ligne(f_dip, 6, [&](const auto& c) -> std::string {
        const auto s = sexe(c[0]);
        const auto age = csv::parse_int<int>(c[1]);
        if (!s || !age || *age != age_suivant[*s] || *age > kAgeDiplomeMax) {
            return "sexe invalide, ou âges non consécutifs à partir de 30 ans";
        }
        ++age_suivant[*s];
        return entiers(c, 2, 1, 9'500'000, 1e7, d.par_diplome[*s][static_cast<std::size_t>(*age)])
                   ? ""
                   : "quotient hors de ]0 ; 0,95]";
    });
    if (!ok) {
        return std::unexpected(ok.error());
    }
    for (std::size_t s = 0; s < 2; ++s) {
        if (age_suivant[s] != kAgeDiplomeMax + 1) {
            return incomplet(f_dip, "âges de 30 à 100 ans attendus pour chaque sexe");
        }
        auto& t = d.par_diplome[s];
        const auto trente = t[static_cast<std::size_t>(kAgeDiplomeMin)];
        for (int a = 0; a < kAgeDiplomeMin; ++a) {
            const double x = std::max(0.0, static_cast<double>(a - kAgeSansEcart) / (kAgeDiplomeMin - kAgeSansEcart));
            for (std::size_t k = 0; k < 3; ++k) {
                t[static_cast<std::size_t>(a)][k] = 1.0 + x * (trente[k] / trente[1] - 1.0);
            }
        }
        for (int a = kAgeDiplomeMax + 1; a <= TauxMortalite::kAgeMax; ++a) {
            t[static_cast<std::size_t>(a)] = t[static_cast<std::size_t>(kAgeDiplomeMax)];
        }
    }

    // Fécondité : année ; naissances pour 100 000 femmes de 15 à 50 ans ; source. Mêmes années.
    const auto f_fec = dossier / "fecondite.csv";
    ok = pour_chaque_ligne(f_fec, TauxFecondite::kAges + 2, [&](const auto& c) -> std::string {
        const auto annee = csv::parse_int<int>(c[0]);
        if (!annee || *annee != d.premiere_annee + static_cast<int>(d.naissances.size())) {
            return "années non consécutives, ou autre première année que la mortalité";
        }
        return entiers(c, 1, 0, 50'000, 1e5, d.naissances.emplace_back()) ? "" : "taux hors de [0 ; 0,5]";
    });
    if (!ok) {
        return std::unexpected(ok.error());
    }
    if (d.naissances.size() != d.quotients[0].size()) {
        return incomplet(f_fec, "autres années que la mortalité");
    }

    // Situation conjugale : sexe ; âge ; mariés ; pacsés ; union libre ; veufs ; divorcés ; célibataires ; source.
    std::array<int, 2> n_ages{};
    const auto f_sit = dossier / "situation_conjugale.csv";
    ok = pour_chaque_ligne(f_sit, 9, [&](const auto& c) -> std::string {
        const auto s = sexe(c[0]);
        const auto age = csv::parse_int<int>(c[1]);
        std::array<double, 6> v{};
        if (!s || !age || *age != n_ages[*s] || *age > SituationConjugale::kAgeMax) {
            return "sexe invalide, ou âges non consécutifs à partir de 0";
        }
        if (!entiers(c, 2, 0, 10'000'000, 1.0, v) || v[0] + v[1] + v[2] + v[3] + v[4] + v[5] <= 0.0) {
            return "effectif négatif ou illisible, ou âge sans personne";
        }
        ++n_ages[*s];
        d.situation.par_sexe[*s][static_cast<std::size_t>(*age)] = {
            .maries = v[0] + v[1], .union_libre = v[2], .veufs = v[3], .divorces = v[4], .celibataires = v[5]};
        return "";
    });
    if (!ok) {
        return std::unexpected(ok.error());
    }
    if (n_ages[0] != SituationConjugale::kAgeMax + 1 || n_ages[1] != n_ages[0]) {
        return incomplet(f_sit, "âges de 0 à 105 ans attendus pour chaque sexe");
    }
    return d;
}

Maternites maternites(const Demographie& d, const EngineParams& p) {
    return {.premiere_annee = d.premiere_annee,
            .naissances = d.naissances,
            .rang = p.fertility.rang_multiplier,
            .jumeaux = p.fertility.p_twins};
}

void brancher_demographie(EngineParams& p, const Demographie& d) {
    p.mortality.table = TauxMortalite{d.premiere_annee, d.quotients, d.par_diplome, p.diplomes};
    p.immigration.situation = d.situation;
    const FertilityParams& f = p.fertility;
    p.fertility.table = TauxFecondite{
        d.premiere_annee, d.naissances, d.part_en_couple(),
        {.en_couple = f.in_union_multiplier,
         .hors_couple = f.single_multiplier,
         .rang = f.rang_multiplier,
         .jumeaux = f.p_twins,
         .delai_annees = static_cast<double>(f.min_gap.count()) / hazard::kDaysPerYear}};
}

}  // namespace microsim
