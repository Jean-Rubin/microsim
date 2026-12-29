#include "microsim/legislation/baremes_transitions.hpp"

#include "baremes_csv.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>

namespace microsim::legislation {
namespace {

using namespace baremes_csv;
using std::chrono::hours;
using std::chrono::months;

constexpr Taux kUn{100'000};

std::optional<DebutAvant> parse_debut(std::string_view s) {
    constexpr std::array<std::pair<std::string_view, DebutAvant>, 5> kAges{{{"16", DebutAvant::Ans16},
                                                                            {"17", DebutAvant::Ans17},
                                                                            {"18", DebutAvant::Ans18},
                                                                            {"20", DebutAvant::Ans20},
                                                                            {"21", DebutAvant::Ans21}}};
    const auto it = std::ranges::find(kAges, s, &std::pair<std::string_view, DebutAvant>::first);
    return it == kAges.end() ? std::nullopt : std::optional{it->second};
}

std::expected<std::vector<LigneCarriereLongue>, BaremeLoadError> charger_ages(
    const std::filesystem::path& fichier) {
    std::vector<LigneCarriereLongue> out;
    // effet_debut;debut_avant_age;ne_a_partir_du;age_mois;trimestres_en_plus;trimestres_valides_en_plus;source
    const auto lu = parcourir(fichier, 7, [&out](const Champs& c) -> std::string {
        const auto effet = parse_date(c[0]);
        const auto debut = parse_debut(c[1]);
        const auto naissance = parse_date(c[2]);
        const bool fermee = c[3].empty();  // plus de voie à partir de cette génération
        const auto age = fermee ? std::optional{0} : parse_int<int>(c[3]);
        const auto en_plus = parse_int<Trimestres::rep>(c[4]);
        const auto valides = parse_int<Trimestres::rep>(c[5]);
        if (!effet || !debut || !naissance || !age || !en_plus || !valides || (*age <= 0 && !fermee) || *en_plus < 0 ||
            *valides < 0) {
            return "valeur invalide";
        }
        const LigneCarriereLongue ligne{*effet, *debut, *naissance,
                                        RegleCarriereLongue{months{*age}, Trimestres{*en_plus}, Trimestres{*valides}}};
        const auto cle = [](const LigneCarriereLongue& l) {
            return std::tuple{l.effet_debut, l.debut, l.regle.trimestres_en_plus, l.regle.trimestres_valides_en_plus,
                              l.ne_a_partir_du};
        };
        if (!out.empty() && cle(ligne) <= cle(out.back())) {
            return "lignes non croissantes (date d'effet, début d'activité, trimestres en plus, naissance)";
        }
        out.push_back(ligne);
        return {};
    });
    if (!lu) {
        return std::unexpected(lu.error());
    }
    return out;
}

std::expected<std::vector<DureeRequise>, BaremeLoadError> charger_durees(const std::filesystem::path& fichier) {
    std::vector<DureeRequise> out;
    // ne_a_partir_du;duree_trimestres;source
    const auto lu = parcourir(fichier, 3, [&out](const Champs& c) -> std::string {
        const auto naissance = parse_date(c[0]);
        const auto duree = parse_int<Trimestres::rep>(c[1]);
        if (!naissance || !duree || *duree <= 0) {
            return "valeur invalide";
        }
        if (!out.empty() && *naissance <= out.back().ne_a_partir_du) {
            return "naissances non croissantes";
        }
        out.push_back(DureeRequise{*naissance, Trimestres{*duree}});
        return {};
    });
    if (!lu) {
        return std::unexpected(lu.error());
    }
    return out;
}

/// Un paramètre attendu dans un fichier parametre;valeur;unite;source : son nom, et la variable
/// qui le reçoit. Le type de la variable fixe l'unité.
struct Attendu {
    std::string_view nom;
    std::variant<Date*, Cents*, Taux*, hours*, months*, Trimestres*> cible;
    bool lu = false;
};

/// Lit `valeur` dans `cible` ; faux si elle est mal formée, négative ou nulle, ou, pour un taux,
/// hors de `unite`.
struct Affecter {
    std::string_view valeur;
    std::string_view unite;

    bool operator()(Date* d) const {
        const auto v = parse_date(valeur);
        return unite == "date" && v && (*d = *v, true);
    }
    bool operator()(Cents* m) const { return unite == "centimes" && entier(m); }
    bool operator()(Taux* t) const { return unite == "taux" && entier(t); }
    bool operator()(Trimestres* t) const { return unite == "trimestres" && entier(t); }
    bool operator()(hours* h) const { return unite == "heures" && entier(h); }
    bool operator()(months* m) const { return unite == "mois" && entier(m); }

private:
    template <class Grandeur>
    bool entier(Grandeur* g) const {
        const auto v = parse_int<typename Grandeur::rep>(valeur);
        return v && *v > 0 && (*g = Grandeur{*v}, true);
    }
};

/// Lit un fichier de paramètres : chacun des `attendus` une fois, et rien d'autre.
std::expected<void, BaremeLoadError> charger_parametres(const std::filesystem::path& fichier,
                                                        std::span<Attendu> attendus) {
    auto lu = parcourir(fichier, 4, [&attendus](const Champs& c) -> std::string {
        const auto it = std::ranges::find(attendus, c[0], &Attendu::nom);
        if (it == attendus.end()) {
            return "paramètre inconnu : " + std::string{c[0]};
        }
        if (it->lu) {
            return "paramètre déjà lu : " + std::string{c[0]};
        }
        it->lu = true;
        return std::visit(Affecter{c[1], c[2]}, it->cible) ? "" : "valeur ou unité invalide";
    });
    if (!lu) {
        return lu;
    }
    if (const auto it = std::ranges::find(attendus, false, &Attendu::lu); it != attendus.end()) {
        return std::unexpected(BaremeLoadError{fichier, 0, "paramètre absent : " + std::string{it->nom}});
    }
    return {};
}

}  // namespace

std::expected<ParametresRetraiteProgressive, BaremeLoadError> charger_progressive(
    const std::filesystem::path& fichier) {
    ParametresRetraiteProgressive p{};
    std::array attendus{
        Attendu{"age_minimum", &p.age_minimum},           Attendu{"age_minimum_debut", &p.age_minimum_debut},
        Attendu{"duree_minimale", &p.duree_minimale},     Attendu{"quotite_minimale", &p.quotite_minimale},
        Attendu{"quotite_maximale", &p.quotite_maximale}, Attendu{"minoration_maximale", &p.minoration_maximale}};
    if (const auto lu = charger_parametres(fichier, attendus); !lu) {
        return std::unexpected(lu.error());
    }
    if (p.quotite_minimale > p.quotite_maximale || p.quotite_maximale >= kUn || p.minoration_maximale >= kUn) {
        return std::unexpected(BaremeLoadError{fichier, 0, "quotités ou minoration incohérentes"});
    }
    return p;
}

std::expected<ParametresCumul, BaremeLoadError> charger_cumul(const std::filesystem::path& fichier) {
    ParametresCumul p{};
    std::array attendus{Attendu{"nouvelles_regles_debut", &p.nouvelles_regles_debut},
                        Attendu{"seuil_annuel", &p.seuil_annuel},
                        Attendu{"part_avant_age_legal", &p.part_avant_age_legal},
                        Attendu{"part_apres_age_legal", &p.part_apres_age_legal},
                        Attendu{"plafond_smic", &p.plafond_smic},
                        Attendu{"plafond_smic_heures", &p.plafond_smic_heures},
                        Attendu{"part_revenu_csg", &p.part_revenu_csg},
                        Attendu{"droits_nouveaux_debut", &p.droits_nouveaux_debut},
                        Attendu{"seconde_pension_debut", &p.seconde_pension_debut},
                        Attendu{"seconde_pension_plafond", &p.seconde_pension_plafond},
                        Attendu{"seconde_pension_plafond_abrogation", &p.seconde_pension_plafond_abrogation}};
    if (const auto lu = charger_parametres(fichier, attendus); !lu) {
        return std::unexpected(lu.error());
    }
    // Au-delà de 100 %, une réduction dépasserait le revenu.
    if (std::max({p.part_avant_age_legal, p.part_apres_age_legal, p.part_revenu_csg}) > kUn) {
        return std::unexpected(BaremeLoadError{fichier, 0, "part supérieure à 100 %"});
    }
    if (p.seconde_pension_debut < p.droits_nouveaux_debut ||
        p.seconde_pension_plafond_abrogation < p.seconde_pension_debut) {
        return std::unexpected(BaremeLoadError{fichier, 0, "dates de la seconde pension non croissantes"});
    }
    return p;
}

std::expected<BaremesCarriereLongue, BaremeLoadError> charger_carrieres_longues(
    const std::filesystem::path& ages, const std::filesystem::path& durees_avant_2023) {
    auto lignes = charger_ages(ages);
    if (!lignes) {
        return std::unexpected(lignes.error());
    }
    auto durees = charger_durees(durees_avant_2023);
    if (!durees) {
        return std::unexpected(durees.error());
    }
    return BaremesCarriereLongue{std::move(*lignes), std::move(*durees)};
}

std::expected<BaremesTransitions, BaremeLoadError> charger_baremes_transitions(const std::filesystem::path& dossier) {
    auto carrieres_longues =
        charger_carrieres_longues(dossier / "carriere_longue.csv", dossier / "duree_requise_avant_2023.csv");
    if (!carrieres_longues) {
        return std::unexpected(carrieres_longues.error());
    }
    const auto cumul = charger_cumul(dossier / "cumul_emploi_retraite.csv");
    if (!cumul) {
        return std::unexpected(cumul.error());
    }
    const auto progressive = charger_progressive(dossier / "retraite_progressive.csv");
    if (!progressive) {
        return std::unexpected(progressive.error());
    }
    return BaremesTransitions{std::move(*carrieres_longues), *cumul, *progressive};
}

void brancher_carrieres_longues(BaremesRg& baremes, const BaremesCarriereLongue& carrieres_longues) {
    baremes.carriere_longue = carrieres_longues.carriere_longue;
    baremes.duree_avant_2023 = carrieres_longues.duree_avant_2023;
}

std::expected<std::vector<MontantDateRg>, BaremeLoadError> projeter_seuil_cumul(Cents seuil_annuel,
                                                                                const macro::IndicesMacro& indices,
                                                                                Year premiere, Year derniere) {
    premiere = std::max(premiere, kReferenceSeuilCumul);
    std::vector<MontantDateRg> serie;
    if (derniere < premiere) {
        return serie;
    }
    if (!indices.couvre(kReferenceSeuilCumul) || !indices.couvre(derniere)) {
        return std::unexpected(BaremeLoadError{{}, 0, "indices macro trop courts pour le seuil de cumul"});
    }
    for (Year y = premiere; y <= derniere; y += std::chrono::years{1}) {
        const double evolution = indices.salaire(y) / indices.salaire(kReferenceSeuilCumul);
        serie.push_back(MontantDateRg{Date{std::chrono::sys_days{y / std::chrono::January / 1}},
                                      macro::en_euros_courants(seuil_annuel, evolution)});
    }
    return serie;
}

}  // namespace microsim::legislation
