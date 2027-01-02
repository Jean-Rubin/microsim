#include "foyers.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace microsim::foyers {

namespace {

/// Âge vers lequel un couple se rompt, pour la probabilité que l'ex-conjoint soit mort depuis.
constexpr int kAgeRuptureMoyen = 45;
constexpr double kPartExFemmeMax = 0.5;
constexpr int kAgeExFemmeMin = 30;  // homme remis en couple

constexpr std::size_t rang(int age) noexcept { return static_cast<std::size_t>(age); }
constexpr int kDernier = static_cast<int>(kAges) - 1;

}  // namespace

double cloche(double x, double moyenne, double ecart_type) noexcept {
    const double z = (x - moyenne) / ecart_type;
    return std::exp(-0.5 * z * z);
}

double entre(const std::array<int, 2>& points, const std::array<double, 2>& valeurs, int x) noexcept {
    const double t = std::clamp(static_cast<double>(x - points[0]) / static_cast<double>(points[1] - points[0]), 0.0, 1.0);
    return valeurs[0] + t * (valeurs[1] - valeurs[0]);
}

Composition::Composition(const SyntheticParams& params, const EngineParams& engine) {
    const auto& loi = params.unions;
    const auto& situation = params.situation;
    const int t0 = static_cast<int>(params.t0);
    const int ecart_max = static_cast<int>(loi.max_age_gap.count());
    using ParAge = std::array<double, kAges>;

    // Écart d'âge homme − femme, en années révolues.
    const auto ecart = [&](int homme, int femme) {
        const int e = homme - femme;
        return std::abs(e) > ecart_max ? 0.0 : cloche(e, loi.age_gap_mean, loi.age_gap_sd);
    };
    // Répartition, selon l'âge de l'autre, de `poids` personnes : somme conservée si l'écart le permet.
    const auto reporter = [&](const ParAge& poids, bool vers_femmes, int age_min) {
        ParAge out{};
        for (int a = 0; a <= kDernier; ++a) {
            double somme = 0.0;
            for (int b = age_min; b <= kDernier; ++b) {
                somme += vers_femmes ? ecart(a, b) : ecart(b, a);
            }
            for (int b = age_min; b <= kDernier && somme > 0.0; ++b) {
                out[rang(b)] += poids[rang(a)] * (vers_femmes ? ecart(a, b) : ecart(b, a)) / somme;
            }
        }
        return out;
    };

    // Décès de l'ex-conjoint d'une personne divorcée : du même âge à l'écart moyen près.
    for (const Sex s : {Sex::Male, Sex::Female}) {
        const int decalage = static_cast<int>(std::lround(loi.age_gap_mean)) * (s == Sex::Male ? 1 : -1);
        for (int a = 0; a <= kDernier; ++a) {
            const Date naissance = first_day_of(Year{t0 - (a + decalage) - 1});
            double risque = 0.0;
            for (int age = kAgeRuptureMoyen; age <= a + decalage; ++age) {
                risque += engine.mortality.annual_rate(s, Diploma::Secondary, naissance,
                                                       first_day_of(Year{static_cast<int>(year_of(naissance)) + age}));
            }
            p_decede_[sex_index(s)][rang(a)] = -std::expm1(-risque);
        }
    }

    ParAge femmes{}, hommes{}, divorces{}, divorcees{}, veuves{}, veufs{}, celib_h{}, celib_f{};
    for (int a = 0; a <= kDernier; ++a) {
        const auto& h = situation.de(Sex::Male, a);
        const auto& f = situation.de(Sex::Female, a);
        if (a >= 18) {
            hommes[rang(a)] = h.en_couple();
            femmes[rang(a)] = f.en_couple();
        }
        if (a >= kAgeRupture) {
            divorces[rang(a)] = h.divorces;
            divorcees[rang(a)] = f.divorces;
            veufs[rang(a)] = h.veufs;
            veuves[rang(a)] = f.veufs;
        }
        if (a >= kAgeCelibataire) {
            celib_h[rang(a)] = h.celibataires;
            celib_f[rang(a)] = f.celibataires;
        }
    }

    // Couples de sexes différents : la loi de l'écart d'âge, ajustée aux âges des femmes et des hommes en
    // couple (proportions itérées). Les effectifs observés des deux sexes diffèrent un peu : ceux des femmes
    // donnent le nombre de couples.
    {
        double nf = 0.0, nh = 0.0;
        for (std::size_t a = 0; a < kAges; ++a) {
            nf += femmes[a];
            nh += hommes[a];
        }
        for (int f = 0; f <= kDernier; ++f) {
            for (int h = 0; h <= kDernier; ++h) {
                maris_[rang(f)][rang(h)] = femmes[rang(f)] > 0.0 && hommes[rang(h)] > 0.0 ? ecart(h, f) : 0.0;
            }
        }
        for (int tour = 0; tour < 50; ++tour) {
            for (std::size_t h = 0; h < kAges; ++h) {
                double somme = 0.0;
                for (std::size_t f = 0; f < kAges; ++f) {
                    somme += maris_[f][h];
                }
                for (std::size_t f = 0; f < kAges && somme > 0.0; ++f) {
                    maris_[f][h] *= hommes[h] * nf / (nh * somme);
                }
            }
            for (std::size_t f = 0; f < kAges; ++f) {
                double somme = 0.0;
                for (std::size_t h = 0; h < kAges; ++h) {
                    somme += maris_[f][h];
                }
                for (std::size_t h = 0; h < kAges && somme > 0.0; ++h) {
                    maris_[f][h] *= femmes[f] / somme;
                }
            }
        }
        for (auto& ligne : maris_) {
            double cumul = 0.0;
            for (double& x : ligne) {
                cumul += x;
                x = cumul;
            }
        }
    }

    // Femmes divorcées, moins les ex-femmes vivantes d'hommes divorcés : leur ex-mari est mort, ou remis en
    // couple. Dans ce dernier cas, elles viennent avec le foyer de l'ex-mari.
    ParAge avec_ex{};
    for (std::size_t a = 0; a < kAges; ++a) {
        avec_ex[a] = divorces[a] * (1.0 - p_decede_[sex_index(Sex::Female)][a]);
    }
    const ParAge ex_femmes = reporter(avec_ex, true, kAgeRupture);
    ParAge ex_decede{}, ex_en_couple{};
    for (std::size_t a = 0; a < kAges; ++a) {
        const double reste = std::max(0.0, divorcees[a] - ex_femmes[a]);
        ex_decede[a] = std::min(reste, divorcees[a] * p_decede_[sex_index(Sex::Male)][a]);
        ex_en_couple[a] = reste - ex_decede[a];
    }
    const ParAge remis = reporter(ex_en_couple, false, kAgeExFemmeMin);
    for (std::size_t a = 0; a < kAges; ++a) {
        p_ex_femme_[a] = hommes[a] > 0.0 && a >= rang(kAgeExFemmeMin) ? std::min(kPartExFemmeMax, remis[a] / hommes[a]) : 0.0;
    }

    // Femmes célibataires, moins les anciennes compagnes d'hommes célibataires.
    ParAge deja_en_couple{};
    for (int a = kAgeExFemmeMin; a <= kDernier; ++a) {
        deja_en_couple[rang(a)] = celib_h[rang(a)] * entre(loi.generations, loi.past_cohabitation, t0 - a - 1);
    }
    const ParAge compagnes = reporter(deja_en_couple, true, kAgeCelibataire);

    const double meme_sexe = loi.p_same_sex;
    for (int a = 18; a <= kDernier; ++a) {
        const std::size_t i = rang(a);
        ajouter(Type::Couple, a, femmes[i] * (1.0 - meme_sexe));
        ajouter(Type::CoupleFemmes, a, 0.5 * femmes[i] * meme_sexe);
        ajouter(Type::CoupleHommes, a, 0.5 * hommes[i] * meme_sexe);
        ajouter(Type::Veuve, a, veuves[i]);
        ajouter(Type::Veuf, a, veufs[i]);
        ajouter(Type::Divorce, a, divorces[i]);
        ajouter(Type::DivorceeExDecede, a, ex_decede[i]);
        ajouter(Type::CelibataireHomme, a, celib_h[i]);
        ajouter(Type::CelibataireFemme, a, std::max(0.0, celib_f[i] - compagnes[i]));
    }
    assert(!cumul_.empty());
}

void Composition::ajouter(Type t, int age, double poids) {
    if (poids > 0.0) {
        cumul_.push_back((cumul_.empty() ? 0.0 : cumul_.back()) + poids);
        cases_.push_back(Foyer{t, age, 0.0});
    }
}

Composition::Foyer Composition::foyer(double u) const noexcept {
    const double x = u * cumul_.back();
    const auto k = std::min(static_cast<std::size_t>(std::ranges::upper_bound(cumul_, x) - cumul_.begin()),
                            cumul_.size() - 1);
    const double bas = k == 0 ? 0.0 : cumul_[k - 1];
    Foyer f = cases_[k];
    f.rang = std::clamp((x - bas) / (cumul_[k] - bas), 0.0, 1.0);
    return f;
}

int Composition::age_mari(int age_femme, double u) const noexcept {
    const auto& ligne = maris_[rang(age_femme)];
    if (!(ligne.back() > 0.0)) {
        return age_femme;  // aucun homme en couple à un âge voisin
    }
    const auto k = std::ranges::upper_bound(ligne, u * ligne.back()) - ligne.begin();
    return std::min(static_cast<int>(k), kDernier);
}

}  // namespace microsim::foyers
