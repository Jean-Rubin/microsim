#include "microsim/calibration/calage.hpp"

#include "microsim/calendar.hpp"
#include "microsim/calibration/poids.hpp"
#include "microsim/population/duplication.hpp"
#include "microsim/rng/streams.hpp"
#include "microsim/table/group_index.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <map>
#include <numeric>
#include <optional>
#include <sstream>
#include <string_view>
#include <tuple>
#include <utility>

namespace microsim {

namespace {

constexpr double kPourCentMille = 100'000.0;
/// Une génération publiée vaut pour huit : elle-même, les quatre d'avant et les trois d'après. Les générations
/// de l'EIC se suivent tous les huit ans : aucune n'est oubliée ni comptée deux fois.
constexpr int kGenerationsAvant = 4;
constexpr int kGenerationsApres = 3;

/// Valeur d'une cible en pour cent, en euros, en trimestres ou en personnes.
double valeur(const ValeurMoment& v) {
    struct Lire {
        double operator()(Taux t) const { return static_cast<double>(t.value()) / 1000.0; }
        double operator()(Cents c) const { return static_cast<double>(c.value()) / 100.0; }
        double operator()(CentiAnnees a) const { return static_cast<double>(a.value()) / 100.0; }
        double operator()(CentiTrimestres t) const { return static_cast<double>(t.value()) / 100.0; }
        double operator()(Count n) const { return static_cast<double>(n.value()); }
    };
    return std::visit(Lire{}, v);
}

/// Ce que les marges lisent des personnes, une ligne par personne vivante à T0.
struct Vivants {
    std::vector<FoyerId> foyer;
    std::vector<Sex> sexe;
    std::vector<int> age;  // révolu
    std::vector<int> generation;
    std::vector<unsigned char> marie;  // union célébrée en cours
    std::vector<unsigned char> veuf;   // dernière union célébrée close par un décès, sans union en cours
    std::vector<unsigned char> retraite;
    std::vector<Cents> droit_propre;
    std::vector<Cents> reversion;
    std::vector<PersonId> personne;

    [[nodiscard]] std::size_t size() const noexcept { return foyer.size(); }
};

struct Situations {
    std::vector<unsigned char> en_couple;
    std::vector<unsigned char> marie;
    std::vector<unsigned char> veuf;
};

Situations situations(const Population& pop) {
    const std::size_t n = pop.size<Persons>();
    Situations s{std::vector<unsigned char>(n), std::vector<unsigned char>(n), std::vector<unsigned char>(n)};
    std::vector<Date> derniere(n, Date::min());
    const auto fin = pop.get<unions::End>();
    const auto mariage = pop.get<unions::MarriageDate>();
    const auto motif = pop.get<unions::EndReason>();
    for (const UnionId u : pop.table<Unions>().row_ids()) {
        for (const PersonId p : {pop.get<unions::PartnerA>()[u], pop.get<unions::PartnerB>()[u]}) {
            const std::size_t i = p.value();
            if (!fin[u]) {
                s.en_couple[i] = 1;
                s.marie[i] = mariage[u] ? 1 : 0;
            } else if (mariage[u] && *fin[u] > derniere[i]) {
                derniere[i] = *fin[u];
                s.veuf[i] = motif[u] == UnionEndReason::Widowhood ? 1 : 0;
            }
        }
    }
    for (std::size_t i = 0; i < n; ++i) {
        s.veuf[i] = s.veuf[i] != 0 && s.en_couple[i] == 0 ? 1 : 0;
    }
    return s;
}

Vivants vivants(const Population& pop, const FoyersOrigine& foyers) {
    const std::size_t n = pop.size<Persons>();
    std::vector<Cents> propre(n), reversion(n);
    std::vector<unsigned char> retraite(n);
    const auto titulaire = pop.get<pensions::Person>();
    const auto type = pop.get<pensions::Kind>();
    const auto montant = pop.get<pensions::MonthlyAmount>();
    const auto capital = pop.get<pensions::Capital>();
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        const std::size_t i = titulaire[r].value();
        if (type[r] == PensionKind::Reversion || type[r] == PensionKind::ReversionNouvelle) {
            reversion[i] += montant[r];
        } else {
            propre[i] += montant[r];
            if (type[r] == PensionKind::DroitPropre && capital[r] == Cents{0}) {
                retraite[i] = 1;
            }
        }
    }
    const Situations s = situations(pop);
    const auto naissance = pop.get<persons::BirthDate>();
    const auto deces = pop.get<persons::DeathDate>();
    const auto sexe = pop.get<persons::Sex>();
    Vivants v;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const std::size_t i = p.value();
        if (deces[p]) {
            continue;
        }
        v.personne.push_back(p);
        v.foyer.push_back(foyers.de[i]);
        v.sexe.push_back(sexe[p]);
        v.age.push_back(age_on(naissance[p], pop.as_of()));
        v.generation.push_back(static_cast<int>(year_of(naissance[p])));
        v.marie.push_back(s.marie[i]);
        v.veuf.push_back(s.veuf[i]);
        v.retraite.push_back(retraite[i]);
        v.droit_propre.push_back(propre[i]);
        v.reversion.push_back(reversion[i]);
    }
    return v;
}

/// Trimestres validés, tous régimes, quatre par an au plus.
class DureesValidees {
public:
    explicit DureesValidees(const Population& pop)
        : pop_{&pop},
          rg_de_{group_by<droits_rg::Person>(pop.table<DroitsRg>(), pop.size<Persons>())},
          fp_de_{group_by<droits_fp::Person>(pop.table<DroitsFp>(), pop.size<Persons>())} {}

    /// Cumul jusqu'à l'année `derniere` comprise ; absent pour qui n'a aucun droit avant 2018, comme dans l'EIC 2017.
    [[nodiscard]] std::optional<Trimestres> jusqu_a(PersonId p, Year derniere) const {
        const auto rg_annee = pop_->get<droits_rg::Year>();
        const auto fp_annee = pop_->get<droits_fp::Year>();
        const auto rg = rg_de_[p];
        const auto fp = fp_de_[p];
        const Year limite{2018};
        if ((rg.empty() || rg_annee[rg.front()] >= limite) && (fp.empty() || fp_annee[fp.front()] >= limite)) {
            return std::nullopt;
        }
        // Les lignes de chaque table sont dans l'ordre des années.
        Trimestres total{0};
        std::size_t i = 0;
        std::size_t j = 0;
        while (i < rg.size() || j < fp.size()) {
            const Year a = i < rg.size() ? rg_annee[rg[i]] : Year::max();
            const Year b = j < fp.size() ? fp_annee[fp[j]] : Year::max();
            const Year y = std::min(a, b);
            if (y > derniere) {
                break;
            }
            Trimestres annee{0};
            if (a == y) {
                annee += pop_->get<droits_rg::TrimestresCotises>()[rg[i]];
                annee += pop_->get<droits_rg::TrimestresAssimiles>()[rg[i]];
                annee += pop_->get<droits_rg::TrimestresAvpf>()[rg[i]];
                ++i;
            }
            if (b == y) {
                annee += pop_->get<droits_fp::Trimestres>()[fp[j]];
                ++j;
            }
            total += std::min(annee, Trimestres{4});
        }
        return total;
    }

private:
    const Population* pop_;
    GroupIndex<PersonId, DroitsRgId> rg_de_;
    GroupIndex<PersonId, DroitsFpId> fp_de_;
};

/// Une marge vue par une personne : la marge est Σ w numérateur / Σ w dénominateur, ou la médiane des
/// numérateurs. Un montant entre ici dans une somme pondérée : il quitte Cents pour des euros.
struct Observation {
    FoyerId foyer;
    double numerateur;
    double denominateur;
};

std::vector<Observation> observer(const Marge& m, const Vivants& v, const DureesValidees& durees) {
    std::vector<Observation> out;
    const auto euros = [](Cents c) { return static_cast<double>(c.value()) / 100.0; };
    for (std::size_t i = 0; i < v.size(); ++i) {
        const bool du_sexe = v.sexe[i] == m.sexe;
        const bool de_l_age = v.age[i] >= m.de && v.age[i] <= m.a;
        switch (m.mesure) {
            case MesureMarge::Effectif:
                out.push_back({v.foyer[i], du_sexe && de_l_age ? kPourCentMille : 0.0, 1.0});
                break;
            case MesureMarge::Maries:
            case MesureMarge::Veufs:
                if (du_sexe && de_l_age) {
                    const auto oui = m.mesure == MesureMarge::Maries ? v.marie[i] : v.veuf[i];
                    out.push_back({v.foyer[i], oui != 0 ? 100.0 : 0.0, 1.0});
                }
                break;
            case MesureMarge::TrimestresValides:
                if (du_sexe && v.generation[i] >= m.de && v.generation[i] <= m.a) {
                    if (const auto t = durees.jusqu_a(v.personne[i], Year{v.generation[i] + m.jusqu_a})) {
                        out.push_back({v.foyer[i], static_cast<double>(t->value()), 1.0});
                    }
                }
                break;
            case MesureMarge::PensionMoyenne:
            case MesureMarge::PensionMediane:
                if (du_sexe && v.retraite[i] != 0) {
                    out.push_back({v.foyer[i], euros(v.droit_propre[i]), 1.0});
                }
                break;
            case MesureMarge::PartReversion:
                if (du_sexe && v.retraite[i] != 0) {
                    out.push_back({v.foyer[i], 100.0 * euros(v.reversion[i]), euros(v.droit_propre[i] + v.reversion[i])});
                }
                break;
        }
    }
    if (m.mesure == MesureMarge::PensionMediane) {
        std::ranges::stable_sort(out, {}, &Observation::numerateur);
    }
    return out;
}

/// Valeur d'une marge, chaque foyer ayant son poids.
template <class Poids>
double mesurer(const Marge& m, const std::vector<Observation>& obs, const std::vector<Poids>& poids) {
    double num = 0.0;
    double den = 0.0;
    for (const Observation& o : obs) {
        const auto w = static_cast<double>(poids[o.foyer.value()]);
        num += w * o.numerateur;
        den += w * o.denominateur;
    }
    if (m.mesure != MesureMarge::PensionMediane) {
        return num / den;
    }
    double cumul = 0.0;
    for (const Observation& o : obs) {
        cumul += static_cast<double>(poids[o.foyer.value()]);
        if (cumul >= 0.5 * den) {
            return o.numerateur;
        }
    }
    return 0.0;  // aucune observation : den nul
}

/// Terme linéaire d'une observation : la marge est tenue quand leur somme pondérée est nulle.
double terme(const Marge& m, const Observation& o) {
    if (m.mesure == MesureMarge::PensionMediane) {
        return o.numerateur <= m.cible ? 0.5 : -0.5;
    }
    return o.numerateur - m.cible * o.denominateur;
}

/// Foyers dans l'ordre de l'arrondi : par sexe et âge du plus jeune adulte, puis du plus âgé des vivants.
/// Des foyers voisins ont des personnes des mêmes âges, et leurs arrondis se compensent.
std::vector<std::uint32_t> ordre_d_arrondi(const Vivants& v, std::size_t foyers) {
    struct Cle {
        int age_min = 1000;
        int age_max = -1;
        int hommes = 0;
        int femmes = 0;
    };
    std::vector<Cle> cles(foyers);
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v.age[i] < 18) {
            continue;
        }
        Cle& c = cles[v.foyer[i].value()];
        c.age_min = std::min(c.age_min, v.age[i]);
        c.age_max = std::max(c.age_max, v.age[i]);
        (v.sexe[i] == Sex::Male ? c.hommes : c.femmes) += 1;
    }
    std::vector<std::uint32_t> ordre(foyers);
    std::iota(ordre.begin(), ordre.end(), 0U);
    std::ranges::stable_sort(ordre, {}, [&](std::uint32_t f) {
        const Cle& c = cles[f];
        return std::tuple{c.hommes, c.femmes, c.age_max, c.age_min};
    });
    return ordre;
}

double efficaces(const auto& poids) {
    double s = 0.0;
    double s2 = 0.0;
    for (const auto w : poids) {
        const auto x = static_cast<double>(w);
        s += x;
        s2 += x * x;
    }
    return s2 > 0.0 ? s * s / s2 : 0.0;
}

}  // namespace

std::string Marge::nom() const {
    std::ostringstream os;
    switch (mesure) {
        case MesureMarge::Effectif: os << "population"; break;
        case MesureMarge::Maries: os << "part_maries"; break;
        case MesureMarge::Veufs: os << "part_veufs"; break;
        case MesureMarge::TrimestresValides: os << "trimestres_valides"; break;
        case MesureMarge::PensionMoyenne: os << "pension_moyenne"; break;
        case MesureMarge::PensionMediane: os << "pension_mediane"; break;
        case MesureMarge::PartReversion: os << "part_reversion_masse"; break;
    }
    os << (sexe == Sex::Male ? "_hommes" : "_femmes");
    if (mesure == MesureMarge::TrimestresValides) {
        os << "_nes_" << de << '_' << a << '_' << jusqu_a << "_ans";
    } else if (mesure == MesureMarge::Effectif || mesure == MesureMarge::Maries || mesure == MesureMarge::Veufs) {
        os << '_' << de << '_' << a << "_ans";
    }
    return os.str();
}

std::expected<std::vector<Marge>, std::string> marges_de_calage(std::span<const Moment> cibles,
                                                                std::span<const FamilleMarges> familles, Year t0) {
    std::vector<Marge> out;
    const int annee = static_cast<int>(t0);
    // Cibles d'un moment, d'un usage permis et d'une année, pour les deux sexes ; au moins une par sexe demandé.
    const auto lire = [&](std::string_view nom, UsageMoment usage, std::optional<int> y, MesureMarge mesure,
                          bool femmes, auto&& ajuster) -> std::optional<std::string> {
        for (const Sex s : {Sex::Male, Sex::Female}) {
            if (s == Sex::Female && !femmes) {
                continue;
            }
            const std::size_t avant = out.size();
            for (const Moment& c : cibles) {
                if (c.nom == nom && c.usage == usage && c.sexe == s && (!y || static_cast<int>(c.annee) == *y)) {
                    Marge m{.mesure = mesure, .sexe = s, .de = c.age_min, .a = c.age_max,
                            .cible = valeur(c.valeur), .tolerance = valeur(c.tolerance)};
                    ajuster(m, c);
                    out.push_back(m);
                }
            }
            if (out.size() == avant) {
                return "calage : aucune cible « " + std::string{nom} + " » pour les " +
                       (s == Sex::Male ? "hommes" : "femmes") +
                       (y ? ", année " + std::to_string(*y) : std::string{});
            }
        }
        return std::nullopt;
    };
    const auto tel_quel = [](Marge&, const Moment&) {};
    for (const FamilleMarges f : familles) {
        std::optional<std::string> erreur;
        switch (f) {
            case FamilleMarges::Population: {
                const std::size_t debut = out.size();
                erreur = lire("population_1er_janvier", UsageMoment::Entree, annee, MesureMarge::Effectif, true,
                              tel_quel);
                // Parts d'une population totale : la taille visée est celle du scénario.
                double total = 0.0;
                for (std::size_t i = debut; i < out.size(); ++i) {
                    total += out[i].cible;
                }
                for (std::size_t i = debut; i < out.size(); ++i) {
                    out[i].cible *= kPourCentMille / total;
                    out[i].tolerance *= kPourCentMille / total;
                }
                break;
            }
            case FamilleMarges::SituationConjugale:
                // Au 31 décembre d'avant T0. L'âge atteint cette année-là est l'âge révolu à T0.
                erreur = lire("part_maries", UsageMoment::CalagePopulation, annee - 1, MesureMarge::Maries, true,
                              tel_quel);
                if (!erreur) {
                    erreur = lire("part_veufs", UsageMoment::CalagePopulation, annee - 1, MesureMarge::Veufs, true,
                                  tel_quel);
                }
                break;
            case FamilleMarges::Durees: {
                // Pour chaque sexe et chaque génération, le cumul le plus long qui soit publié.
                std::vector<Marge> lues;
                std::swap(lues, out);
                erreur = lire("trimestres_valides", UsageMoment::CalagePopulation, std::nullopt,
                              MesureMarge::TrimestresValides, true, [](Marge& m, const Moment& c) {
                                  m.jusqu_a = c.age_max;
                                  m.de = static_cast<int>(c.annee) - c.age_max;
                                  m.a = m.de;
                              });
                std::map<std::pair<Sex, int>, Marge> par_generation;
                for (const Marge& m : out) {
                    const auto [it, nouvelle] = par_generation.emplace(std::pair{m.sexe, m.de}, m);
                    if (!nouvelle && m.jusqu_a > it->second.jusqu_a) {
                        it->second = m;
                    }
                }
                std::swap(lues, out);
                for (auto& [cle, m] : par_generation) {
                    m.de = cle.second - kGenerationsAvant;
                    m.a = cle.second + kGenerationsApres;
                    out.push_back(m);
                }
                break;
            }
            case FamilleMarges::Pensions:
                for (const auto& [nom, mesure] :
                     {std::pair{"pension_moyenne_majorations_comprises", MesureMarge::PensionMoyenne},
                      std::pair{"pension_mediane", MesureMarge::PensionMediane},
                      std::pair{"part_reversion_masse", MesureMarge::PartReversion}}) {
                    if (!erreur) {
                        // Médiane des hommes seulement : tenir celle des femmes par les poids retirerait 13 % des
                        // retraités de la fonction publique (docs/sources-J5.md, § 12).
                        erreur = lire(nom, UsageMoment::CalagePopulation, annee, mesure,
                                      mesure != MesureMarge::PensionMediane, tel_quel);
                    }
                }
                break;
        }
        if (erreur) {
            return std::unexpected(*std::move(erreur));
        }
    }
    return out;
}

std::size_t RapportCalage::copies() const noexcept {
    std::size_t n = 0;
    for (std::size_t k = 0; k < foyers_par_copies.size(); ++k) {
        n += k * foyers_par_copies[k];
    }
    return n;
}

std::expected<PopulationCalee, std::string> caler(PopulationPasseRejoue&& passe, std::span<const Marge> marges,
                                                  const CalageParams& params, rng::Seed seed,
                                                  rng::Replication replication) {
    const Population& pop = passe.population();
    const FoyersOrigine foyers = foyers_d_origine(pop);
    const Vivants v = vivants(pop, foyers);
    if (v.size() == 0) {
        return std::unexpected(std::string{"calage : aucune personne vivante"});
    }

    std::vector<std::vector<Observation>> observations;
    {
        const DureesValidees durees{pop};
        for (const Marge& m : marges) {
            observations.push_back(observer(m, v, durees));
        }
    }

    // Contributions : une marge par ligne, plus la taille de la population. Chacune est une somme nulle, sauf la
    // dernière, qui garde le nombre de personnes vivantes.
    const std::size_t n_marges = marges.size() + 1;
    std::vector<std::vector<TermeMarge>> par_foyer(foyers.nombre);
    const auto ajouter = [&](FoyerId f, std::size_t marge, double x) {
        auto& termes = par_foyer[f.value()];
        if (termes.empty() || termes.back().marge != marge) {
            termes.push_back({static_cast<std::uint32_t>(marge), 0.0});
        }
        termes.back().valeur += x;
    };
    for (std::size_t j = 0; j < marges.size(); ++j) {
        for (const Observation& o : observations[j]) {
            ajouter(o.foyer, j, terme(marges[j], o));
        }
    }
    for (const FoyerId f : v.foyer) {
        ajouter(f, marges.size(), 1.0);
    }
    Contributions z;
    for (const auto& termes : par_foyer) {
        for (const TermeMarge& t : termes) {
            z.ajouter(t.marge, t.valeur);
        }
        z.fermer_unite();
    }
    std::vector<double> cibles(n_marges, 0.0);
    cibles.back() = static_cast<double>(v.size());

    const auto rapports = caler_rapports(z, cibles, {params.rapport_min, params.rapport_max});
    if (!rapports) {
        const EchecPoids& e = rapports.error();
        std::ostringstream os;
        os << "calage : "
           << (e.kind == EchecPoidsKind::MargeImpossible ? "marges hors d'atteinte" : "marges incompatibles entre elles")
           << " avec des rapports de poids entre " << params.rapport_min << " et " << params.rapport_max << " ("
           << foyers.nombre << " foyers) :";
        for (const std::uint32_t j : e.marges) {
            os << ' ' << (j < marges.size() ? marges[j].nom() : std::string{"personnes"});
        }
        return std::unexpected(os.str());
    }

    const double depart =
        params.personnes == 0 ? 1.0 : static_cast<double>(params.personnes) / static_cast<double>(v.size());
    std::vector<double> poids = rapports->rapports;
    for (double& w : poids) {
        w *= depart;
    }
    const rng::StreamKey cle{seed, rng::StreamId::Calage, pop.first_unsimulated_year(), replication};
    const auto copies = arrondi_systematique(poids, ordre_d_arrondi(v, foyers.nombre),
                                             rng::uniform(cle, HouseholdId{0}, rng::EventRank{0}));

    RapportCalage r;
    r.foyers = foyers.nombre;
    r.personnes_avant = v.size();
    r.iterations = rapports->iterations;
    const auto [bas, haut] = std::ranges::minmax(rapports->rapports);
    r.rapport_min = bas;
    r.rapport_max = haut;
    r.foyers_efficaces = efficaces(poids);
    r.foyers_efficaces_copies = efficaces(copies);
    // n_eff = n / (1 + cv²).
    r.coefficient_variation = std::sqrt(std::max(0.0, static_cast<double>(foyers.nombre) / r.foyers_efficaces - 1.0));
    for (const std::uint32_t k : copies) {
        if (k >= r.foyers_par_copies.size()) {
            r.foyers_par_copies.resize(k + 1, 0);
        }
        ++r.foyers_par_copies[k];
    }
    for (const FoyerId f : v.foyer) {
        r.personnes_apres += copies[f.value()];
    }
    if (r.personnes_apres == 0) {
        return std::unexpected(std::string{"calage : la taille visée ne garde aucun foyer"});
    }
    const std::vector<double> uns(foyers.nombre, 1.0);
    for (std::size_t j = 0; j < marges.size(); ++j) {
        r.marges.push_back({marges[j], mesurer(marges[j], observations[j], uns),
                            mesurer(marges[j], observations[j], poids), mesurer(marges[j], observations[j], copies)});
    }
    return PopulationCalee{dupliquer(std::move(passe), foyers, copies), std::move(r)};
}

}  // namespace microsim
