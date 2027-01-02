// Réversion native du régime général (J5, tâche 8 bis, SPEC.md § 7.3) : mêmes sorties et mêmes
// échecs que Catala, au bit près (politique de tolérance Q7 : aucun écart).
//
// Lignes, leviers et barèmes aléatoires. Beaucoup de valeurs sont tirées exprès au bord d'un seuil
// (âges, plafonds, dépassement nul) ou d'un demi-centime. Une ligne sur dix sort du domaine
// ordinaire ou est refusée par la règle : elle passe par le repli. Les compteurs montrent que
// chaque branche de la règle est atteinte, dans les 100 tirages du réglage courant. Les cas types passent aussi par les deux backends
// (test_reversion.cpp), et la simulation complète (test_native_backend.cpp).

#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/native_backend.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <ranges>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using namespace std::chrono;

__extension__ using Large = __int128;  // extension de GCC et Clang (-Wpedantic)

constexpr Date date(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

/// Même jour, `n` mois plus tard ou plus tôt ; dernier jour du mois s'il n'existe pas.
Date decaler(Date d, int n) {
    const year_month_day ymd{d};
    const year_month ym = ymd.year() / ymd.month() + months{n};
    return sys_days{ym / std::min(ymd.day(), year_month_day_last{ym / last}.day())};
}

/// Barèmes de 1995 à 2066, autour des valeurs publiées, au centime quelconque : un PASS et un SMIC
/// par année, sauf 1998 et 2041. Une année sur quatre, le PASS vaut 200 modulo 400 centimes, une autre
/// 50 modulo 100 : le maximum, mensuel ou annuel, tombe au demi-centime. Minimum à compter de 1996, plafond de la majoration de 1997.
const BaremesRg& baremes() {
    static const BaremesRg b = [] {
        BaremesRg r;
        for (int y = 1995; y <= 2066; ++y) {
            if (y != 1998 && y != 2041) {
                const int pass = 2'400'000 + (y * 7'919) % 2'600'000;
                r.annuel.push_back(ValeursAnnuellesRg{Year{y},
                                                      Cents{y % 4 == 0   ? pass / 400 * 400 + 200
                                                            : y % 4 == 1 ? pass / 100 * 100 + 50
                                                                         : pass},
                                                      Cents{600 + (y * 104'729) % 700}});
            }
            if (y >= 1996) {
                r.reversion_minimum.push_back(MontantDateRg{date(y, 1, 1), Cents{250'000 + (y * 15'485) % 200'000}});
            }
            if (y >= 1997) {
                r.reversion_plafond_majoration.push_back(
                    MontantDateRg{date(y, 4, 1), Cents{230'000 + (y * 32'452) % 90'000}});
            }
        }
        return r;
    }();
    return b;
}

struct Lot {
    std::vector<PersonId> person;
    std::vector<Date> naissance_defunt, deces;
    std::vector<Trimestres> duree;
    std::vector<Cents> base, base_taux_plein, surcote;
    std::vector<PensionKind> nature;
    std::vector<std::uint32_t> offsets{0};
    std::vector<Date> debut, fin;
    std::vector<AyantDroit> ayant_droit;
    std::vector<Date> naissance, effet, calcul;
    std::vector<SituationFamiliale> situation;
    std::vector<Cents> t_activite, t_autres, a_activite, a_autres, autres_reversions;
    std::vector<DroitsPersonnels> droits;
    std::vector<std::optional<Date>> derniere;
    std::vector<NombreEnfants> enfants;
    std::vector<EtatReversion> etat;
    std::vector<Cents> montant_reduit, pensions, majorables;

    [[nodiscard]] ReversionRgIn in() const {
        return {person, naissance_defunt, deces, duree, base, base_taux_plein, surcote, nature,
                MariagesRg{offsets, debut, fin, ayant_droit}, naissance, effet, calcul, situation,
                RessourcesRg{t_activite, t_autres}, RessourcesRg{a_activite, a_autres}, autres_reversions, droits,
                derniere, enfants, etat, montant_reduit, pensions, majorables};
    }
};

struct Sorties {
    explicit Sorties(std::size_t n)
        : statut(n), au_plus_tot(n), plafond(n), maximum(n), avant(n), apres(n), montant(n), maj_enfants(n),
          majoration(n), pension(n), definitive(n) {}
    std::vector<StatutReversion> statut;
    std::vector<Date> au_plus_tot;
    std::vector<Cents> plafond, maximum, avant, apres, montant, maj_enfants, majoration, pension;
    std::vector<std::optional<Date>> definitive;
    std::vector<LegislationFailure> echecs;

    [[nodiscard]] ReversionRgOut out() {
        return {statut, au_plus_tot, plafond, maximum, avant, apres, montant, maj_enfants, majoration, pension,
                definitive};
    }
    [[nodiscard]] bool echoue(PersonId p) const {
        return std::ranges::contains(echecs, p, &LegislationFailure::person);
    }
    /// Une ligne, telle qu'on l'affiche.
    [[nodiscard]] std::string ligne(std::size_t i) const {
        std::ostringstream os;
        os << static_cast<int>(statut[i]) << ' ' << au_plus_tot[i] << ' ' << plafond[i].value() << ' '
           << maximum[i].value() << ' ' << avant[i].value() << ' ' << apres[i].value() << ' ' << montant[i].value()
           << ' ' << maj_enfants[i].value() << ' ' << majoration[i].value() << ' ' << pension[i].value() << ' ';
        if (definitive[i]) {
            os << *definitive[i];
        } else {
            os << '-';
        }
        return os.str();
    }
};

template <class B>
Sorties reverser(const B& backend, const Lot& lot) {
    Sorties s{lot.person.size()};
    if (const BatchResult r = backend.reversion_rg(lot.in(), s.out()); !r) {
        s.echecs = r.error();
    }
    return s;
}

/// Vide si les deux backends donnent les mêmes échecs et les mêmes sorties. Une ligne en échec
/// n'a pas de sortie.
std::string compare(const Lot& lot, const Sorties& c, const Sorties& n) {
    std::ostringstream os;
    if (c.echecs != n.echecs) {
        os << "échecs différents : Catala " << c.echecs.size() << ", natif " << n.echecs.size() << '\n';
        return os.str();
    }
    for (std::size_t i = 0; i < lot.person.size(); ++i) {
        if (!c.echoue(lot.person[i]) && c.ligne(i) != n.ligne(i)) {
            os << "ligne " << i << " (né " << lot.naissance[i] << ", effet " << lot.effet[i] << ", calcul "
               << lot.calcul[i] << ") : Catala " << c.ligne(i) << " ; natif " << n.ligne(i) << '\n';
        }
    }
    return os.str();
}

// --- Tirages -----------------------------------------------------------------------

/// Uniforme de min à max compris. Taille imposée : aux petites tailles, inRange réduit l'intervalle,
/// et les premiers tirages ne verraient que ses plus petites valeurs.
template <class T>
T entre(T min, T max) {
    return *rc::gen::resize(rc::kNominalSize, rc::gen::inRange<T>(min, max + 1));
}
int entier(int min, int max) { return entre<int>(min, max); }
bool une_fois_sur(int n) { return entier(1, n) == 1; }
template <class T, class... U>
T parmi(T premier, U... autres) {
    const std::array<T, 1 + sizeof...(U)> valeurs{premier, static_cast<T>(autres)...};
    return valeurs[static_cast<std::size_t>(entier(0, static_cast<int>(sizeof...(U))))];
}

template <class T>
void parfois(std::optional<T>& levier, int min, int max) {
    if (une_fois_sur(4)) {
        levier = T{static_cast<std::int32_t>(entier(min, max))};
    }
}

Date date_quelconque(int y_min, int y_max) {
    const int y = entier(y_min, y_max);
    const auto m = static_cast<unsigned>(entier(1, 12));
    const auto dernier = static_cast<unsigned>(year_month_day_last{year{y} / month{m} / last}.day());
    const unsigned d = une_fois_sur(4) ? dernier : static_cast<unsigned>(entier(1, 28));
    return date(y, m, d);
}

ReformeRg leviers_quelconques() {
    ReformeRg r;
    if (une_fois_sur(3)) {
        return r;  // droit en vigueur
    }
    parfois(r.taux_reversion, 0, 100'000);
    parfois(r.age_reversion, 50 * 12, 66 * 12);
    if (une_fois_sur(4)) {
        r.heures_smic_plafond_reversion = hours{entier(0, 4'000)};
    }
    parfois(r.coefficient_menage_reversion, 100'000, 200'000);
    if (une_fois_sur(4)) {  // plafond au demi-centime une fois sur quatre
        r.heures_smic_plafond_reversion = hours{2 * entier(500, 1'500) + 1};
        r.coefficient_menage_reversion = Taux{150'000};
    }
    parfois(r.abattement_activite_reversion, 0, 100'000);
    parfois(r.taux_majoration_reversion, 0, 30'000);
    if (une_fois_sur(4)) {
        r.plafond_ressources_reversion = une_fois_sur(3) ? PlafondRessources::Applique : PlafondRessources::Supprime;
    }
    if (une_fois_sur(2)) {
        const Date des = date_quelconque(2000, 2050);
        const year_month_day ymd{des};
        r.reversion_effet_a_partir_du = une_fois_sur(3) ? des : sys_days{ymd.year() / ymd.month() / day{1}};
    }
    parfois(r.age_annulation_decote, 60 * 12, 70 * 12);
    parfois(r.decalage_age_ouverture_droits, -36, 36);
    if (une_fois_sur(3)) {
        r.decalage_aod_nes_a_partir_du = date_quelconque(1940, 1980);
        r.decalage_aod_effet_a_partir_du = date_quelconque(2005, 2045);
    }
    parfois(r.taux_maximum_pension, 0, 80'000);
    parfois(r.nombre_enfants_majoration_pension, 0, 4);
    parfois(r.taux_majoration_enfants, 0, 30'000);
    if (une_fois_sur(8)) {  // hors du domaine : tout le lot revient à Catala
        switch (entier(1, 6)) {
            case 1: r.taux_reversion = Taux{-5'000}; break;
            case 2: r.abattement_activite_reversion = Taux{150'000}; break;
            case 3: r.coefficient_menage_reversion = Taux{2'000'000}; break;
            case 4: r.decalage_age_ouverture_droits = months{3'000}; break;
            case 5: r.taux_majoration_enfants = Taux{-10'000}; break;
            default: r.reversion_effet_a_partir_du = date(1700, 5, 3); break;
        }
    }
    return r;
}

bool hors_domaine(const ReformeRg& r) {
    const auto hors = [](const std::optional<Taux>& t, std::int32_t max) {
        return t && (*t < Taux{0} || *t > Taux{max});
    };
    return hors(r.taux_reversion, 1'000'000) || hors(r.abattement_activite_reversion, 100'000) ||
           hors(r.coefficient_menage_reversion, 1'000'000) || hors(r.taux_majoration_enfants, 1'000'000) ||
           r.decalage_age_ouverture_droits.value_or(months{0}) > months{2'400} ||
           r.reversion_effet_a_partir_du.value_or(date(1800, 1, 1)) < date(1800, 1, 1);
}

/// Plafond annuel de ressources de la ligne, en centimes : num / 100 000.
Large plafond_exact(const ReformeRg& r, Date effet, Date calcul, bool menage) {
    const ValeursAnnuellesRg* v = baremes().valeurs(year_month_day{calcul}.year());
    if (v == nullptr) {
        return 0;
    }
    const bool vise = !r.reversion_effet_a_partir_du || effet >= *r.reversion_effet_a_partir_du;
    const std::int64_t heures = vise ? r.heures_smic_plafond_reversion.value_or(hours{2'080}).count() : 2'080;
    const std::int64_t menages = vise ? r.coefficient_menage_reversion.value_or(Taux{160'000}).value() : 160'000;
    return Large{v->smic_horaire_1er_janvier.value()} * heures * (menage ? menages : 100'000);
}

std::int64_t taux_applique(const ReformeRg& r, Date effet) {
    const bool vise = !r.reversion_effet_a_partir_du || effet >= *r.reversion_effet_a_partir_du;
    return vise ? r.taux_reversion.value_or(Taux{54'000}).value() : 54'000;
}

/// Ajoute une ligne hors du domaine ordinaire, ou refusée : change une valeur de la dernière.
void sortir_du_domaine(Lot& lot) {
    const auto montant = [] { return Cents{parmi(std::int64_t{-1}, -70'000, 90'000'000'000'000)}; };
    switch (entier(1, 20)) {
        case 1: lot.effet.back() += days{entier(1, 20)}; break;
        case 2: lot.calcul.back() += days{entier(1, 20)}; break;
        case 3: lot.calcul.back() = decaler(lot.effet.back(), -entier(1, 12)); break;
        case 4: lot.nature.back() = PensionKind::DroitPropre; break;
        case 5: std::ranges::fill(lot.ayant_droit.begin() + lot.offsets[lot.person.size() - 1], lot.ayant_droit.end(),
                                  AyantDroit::Autre); break;
        case 6: lot.debut.resize(lot.offsets[lot.person.size() - 1]);  // aucun mariage
                lot.fin.resize(lot.debut.size());
                lot.ayant_droit.resize(lot.debut.size(), AyantDroit::Autre);
                break;
        case 7: std::swap(lot.debut.back(), lot.fin.back()); break;  // durée négative
        case 8: lot.debut.back() = decaler(lot.fin.back(), -12'000); break;
        case 9: lot.base.back() = lot.base_taux_plein.back() = montant(); break;
        case 10: lot.surcote.back() = montant(); break;
        case 11: lot.duree.back() = Trimestres{-entier(1, 80)}; break;
        case 12: lot.t_activite.back() = montant(); break;
        case 13: lot.t_autres.back() = montant(); break;
        case 14: lot.a_activite.back() = montant(); break;
        case 15: lot.a_autres.back() = montant(); break;
        case 16: lot.autres_reversions.back() = montant(); break;
        case 17: lot.pensions.back() = montant(); break;
        case 18: lot.majorables.back() = montant(); break;
        case 19: lot.etat.back() = EtatReversion::DefinitiveReduite;
                 lot.montant_reduit.back() = montant();
                 break;
        default: lot.naissance_defunt.back() = date(1750, 2, 28); break;
    }
}

Lot lot_quelconque(const ReformeRg& r) {
    Lot lot;
    const auto n = entre<std::size_t>(40, 80);
    for (std::size_t i = 0; i < n; ++i) {
        // Dates. L'effet suit de peu le décès ou l'âge, un jour avant ou après la limite.
        const bool reviser = une_fois_sur(2);
        // Une ligne sur six prend effet le jour où la réforme entre en vigueur, si c'est un 1er du mois.
        const Date tire = date(une_fois_sur(20) ? entier(1994, 2000) : entier(2001, 2050),
                               static_cast<unsigned>(entier(1, 12)), 1);
        const Date reforme_des = r.reversion_effet_a_partir_du.value_or(tire);
        const bool au_jour_de_la_reforme = une_fois_sur(6) && reforme_des >= date(2000, 1, 1) &&
                                           year_month_day{reforme_des}.day() == day{1};
        const Date effet = au_jour_de_la_reforme ? reforme_des : tire;
        const Date calcul = reviser ? decaler(effet, une_fois_sur(3) ? 12 * entier(1, 15) : entier(1, 120)) : effet;
        const Date deces = effet - days{parmi(1, 1, 5, 28, 31, 200, 3'000, une_fois_sur(4) ? -3 : 0)};
        const int age_reversion = static_cast<int>(r.age_reversion.value_or(months{660}).count());
        const int bord = parmi(-31, -1, 0, 0, 1, 20);
        const int cas_age = entier(1, 8);
        const Date naissance =
            cas_age == 1   ? decaler(effet, -660) + days{bord}
            : cas_age == 2 ? decaler(effet, -age_reversion) + days{bord}
            : cas_age <= 4 ? decaler(calcul, -parmi(60, 62, 62, 64, 65, 67, 67) * 12) + days{bord}
                           : decaler(effet, -entier(56 * 12, 90 * 12)) + days{entier(0, 27)};
        const Date naissance_defunt = une_fois_sur(3) ? decaler(deces, -parmi(65, 67) * 12) + days{bord}
                                                      : decaler(deces, -entier(45 * 12, 95 * 12)) + days{entier(0, 27)};
        lot.person.push_back(PersonId{static_cast<PersonId::rep>(i)});
        lot.effet.push_back(effet);
        lot.calcul.push_back(calcul);
        lot.deces.push_back(deces);
        lot.naissance.push_back(naissance);
        lot.naissance_defunt.push_back(naissance_defunt);

        // Pension du défunt : souvent sous le minimum, parfois au-dessus du maximum. 25 modulo 50 centimes :
        // 54 % tombe au demi-centime.
        const auto pension = [] {
            const int v = entier(0, parmi(30'000, 90'000, 200'000, 200'000, 600'000));
            return Cents{une_fois_sur(3) ? v / 50 * 50 + 25 : v};
        };
        lot.base.push_back(pension());
        lot.base_taux_plein.push_back(une_fois_sur(2) ? lot.base.back() : pension());
        lot.surcote.push_back(Cents{une_fois_sur(3) ? entier(1, 50'000) : 0});
        lot.duree.push_back(Trimestres{parmi(0, 1, 30, 59, 60, 61, 120, 160)});
        lot.nature.push_back(une_fois_sur(8) ? PensionKind::ReversionNouvelle : PensionKind::Reversion);

        // Un à quatre mariages, dont un au moins du bénéficiaire. Parfois tous de moins d'un mois.
        const int mariages = parmi(1, 1, 1, 2, 2, 3, 4);
        const bool courts = une_fois_sur(6);
        const int a_lui = entier(1, mariages);
        for (int k = 1; k <= mariages; ++k) {
            const Date fin = k == mariages ? deces : decaler(deces, -entier(0, 300));
            const Date debut = courts ? fin - days{entier(0, 27)}
                                      : decaler(fin, -parmi(0, 1, 12, entier(0, 700))) + days{parmi(-1, 0, 0, 1, -13)};
            lot.debut.push_back(std::min(debut, fin));
            lot.fin.push_back(fin);
            lot.ayant_droit.push_back(k == a_lui || une_fois_sur(3) ? AyantDroit::Beneficiaire : AyantDroit::Autre);
        }

        // État, et montant réduit définitif : lu seulement dans ce cas, quelconque sinon. 500 modulo
        // 1 000 : 11,1 % tombe au demi-centime.
        const EtatReversion etat = parmi(EtatReversion::Revisable, EtatReversion::Revisable, EtatReversion::Revisable,
                                         EtatReversion::Revisable, EtatReversion::DefinitiveEntiere,
                                         EtatReversion::DefinitiveReduite);
        const int reduit = entier(0, 90) * 1'000 + (une_fois_sur(2) ? 500 : entier(0, 999));
        lot.etat.push_back(etat);
        lot.montant_reduit.push_back(Cents{etat != EtatReversion::DefinitiveReduite && une_fois_sur(3) ? -reduit
                                                                                                       : reduit});
        lot.autres_reversions.push_back(Cents{une_fois_sur(3) ? entier(1, 100'000) : 0});

        // Ressources : autour du plafond, du dépassement nul, ou quelconques.
        const bool menage = une_fois_sur(3);
        lot.situation.push_back(menage ? SituationFamiliale::EnMenage : SituationFamiliale::Seul);
        const auto plafond = static_cast<std::int64_t>((plafond_exact(r, effet, calcul, menage) + 50'000) / 100'000);
        const std::int64_t taux = taux_applique(r, effet);
        const auto quelconque = [](std::int64_t max) {
            return entre<std::int64_t>(0, std::max<std::int64_t>(max, 0));
        };
        std::int64_t trimestre = 0;
        switch (entier(1, 7)) {
            case 1: trimestre = plafond / 4 + entier(-1, 1); break;
            case 2:  // dépassement nul, à quelques centimes près : m + a + r = P / 12
                trimestre = plafond / 4 - 3 * (lot.base.back().value() + lot.surcote.back().value()) * taux / 100'000 -
                            3 * lot.autres_reversions.back().value() + entier(-3, 3);
                break;
            case 3: trimestre = quelconque(plafond / 2); break;
            case 4: trimestre = 0; break;
            case 5: trimestre = (plafond - 6) / 4 - 3 * entier(0, 3'000); break;  // marge au demi-centime
            default: trimestre = quelconque(plafond / 4); break;
        }
        trimestre = std::max<std::int64_t>(trimestre, 0);
        const std::int64_t annee =
            une_fois_sur(2) ? std::max<std::int64_t>(0, plafond + entier(-1, 1)) : quelconque(plafond + plafond / 5);
        const bool actif = une_fois_sur(3);
        lot.t_activite.push_back(Cents{actif ? quelconque(trimestre) : 0});
        lot.t_autres.push_back(Cents{actif ? trimestre - lot.t_activite.back().value() * 7 / 10 : trimestre});
        lot.a_activite.push_back(Cents{actif ? quelconque(annee) : 0});
        lot.a_autres.push_back(Cents{actif ? annee - lot.a_activite.back().value() * 7 / 10 : annee});

        // Majorations. Pensions du trimestre : loin du plafond, ou de quoi le dépasser d'une partie de la
        // majoration.
        lot.enfants.push_back(NombreEnfants{entier(0, 5)});
        lot.majorables.push_back(Cents{une_fois_sur(3) ? entier(1, 150'000) : 0});
        const std::int64_t reversion =
            etat == EtatReversion::DefinitiveReduite
                ? reduit
                : (lot.base.back().value() + lot.surcote.back().value()) * taux / 100'000;
        const std::int64_t plafond_onze =
            montant_en_vigueur(baremes().reversion_plafond_majoration, calcul).value_or(Cents{0}).value();
        const std::int64_t proche =
            plafond_onze - 3 * reversion * entier(100, 114) / 100 - lot.majorables.back().value() * 12 / 100;
        lot.pensions.push_back(Cents{une_fois_sur(2) ? std::max<std::int64_t>(proche, lot.majorables.back().value())
                                                     : parmi(0, entier(0, 330'000), 400'000) +
                                                           lot.majorables.back().value()});

        lot.droits.push_back(une_fois_sur(4) ? DroitsPersonnels::EnAttente : DroitsPersonnels::Demandes);
        lot.derniere.push_back(une_fois_sur(2) ? std::optional{decaler(effet, -3) + days{parmi(-400, -1, 0, 1, 30, 900)}}
                                               : std::nullopt);
        lot.offsets.push_back(static_cast<std::uint32_t>(lot.debut.size()));
        if (une_fois_sur(10)) {
            sortir_du_domaine(lot);
            lot.offsets.back() = static_cast<std::uint32_t>(lot.debut.size());
        }
    }
    return lot;
}

// --- Couverture --------------------------------------------------------------------

/// Branches de la règle ; un compteur par nom, dans l'ordre.
enum Branche : std::size_t {
    // Ouverture.
    TropTotDeces, TropTotAge, EffetALaLimite, DefuntAvantAnnulation, DefuntApresAnnulation,
    // Partage.
    Partage, PartsEgales,
    // Minimum.
    AuMinimum, AuMinimumReduit,
    // Ressources.
    AdmiseParAnnee, ExactementAuPlafond, TropElevees, Suspendue, ReduiteSeule, ReduiteAvecAutres, RameneeAZero,
    SansPlafond, DefinitiveAuDessus, MontantReduit,
    // Maximum.
    AuMaximum, AuMaximumSurcote,
    // Majorations.
    Nouvelle, EnfantsTaux, EnfantsMinimum, Onze, OnzeReduite, OnzeNulle, OnzeAvecAutres,
    // Dernière révision.
    EnAttente, DefinitiveParPension, DefinitiveParAge, DefinitiveALEffet, DefinitiveDecalee,
    // Réforme.
    ReformeVisee, ReformeNonVisee, ReformeAuJour, PremiereDateEnVigueur, PremiereDateReforme,
    // Demi-centimes.
    DemiPlafond, DemiMaximum, DemiAvant, DemiApres, DemiMensuel, DemiEnfants, DemiOnze,
    // Échecs, et lignes calculées par Catala seul.
    BaremeManquant, Assertion, NatureRefusee, HorsDomaine, LeviersHorsDomaine,
    NombreDeBranches,
};
constexpr std::array<const char*, NombreDeBranches> kNoms{
    "effet avant le décès", "effet avant l'âge", "effet à la première date", "défunt avant l'annulation",
    "défunt après l'annulation", "partage", "parts égales", "minimum", "minimum en soixantièmes", "admise par l'année",
    "ressources égales au plafond", "ressources trop élevées", "suspendue à une révision", "réduite, seule",
    "réduite, avec d'autres", "ramenée à zéro", "plafond supprimé", "définitive au-dessus du plafond",
    "montant réduit définitif", "maximum", "maximum avec surcote", "nouvelle pension", "enfants, au taux",
    "enfants, au minimum", "11,1 % entière", "11,1 % réduite", "11,1 % nulle", "11,1 % partagée", "droits en attente",
    "définitive par la pension", "définitive par l'âge", "définitive à l'effet", "définitive décalée", "réforme visée",
    "réforme non visée", "effet au jour de la réforme", "première date en vigueur", "première date de la réforme", "demi-centime du plafond",
    "demi-centime du maximum annuel", "demi-centime avant ressources", "demi-centime après ressources",
    "demi-centime du maximum mensuel", "demi-centime des enfants", "demi-centime des 11,1 %", "barème manquant",
    "assertion", "nature refusée", "hors domaine, calculée", "leviers hors domaine"};
using Couverture = std::array<std::size_t, NombreDeBranches>;

/// num / den est un nombre impair de demis.
bool demi(Large num, Large den) { return num > 0 && 2 * num % den == 0 && 2 * num / den % 2 != 0; }

/// Valeurs hors du domaine ordinaire, encore calculables par Catala.
bool hors_domaine(const Lot& lot, std::size_t i) {
    const auto hors = [](Cents c) { return c < Cents{0} || c > Cents{10'000'000'000}; };
    return hors(lot.base[i]) || hors(lot.base_taux_plein[i]) || hors(lot.surcote[i]) || hors(lot.t_activite[i]) ||
           hors(lot.t_autres[i]) || hors(lot.a_activite[i]) || hors(lot.a_autres[i]) ||
           hors(lot.autres_reversions[i]) || hors(lot.pensions[i]) || hors(lot.majorables[i]) ||
           (lot.etat[i] == EtatReversion::DefinitiveReduite && hors(lot.montant_reduit[i])) ||
           lot.duree[i] < Trimestres{0} || lot.naissance_defunt[i] < date(1800, 1, 1) ||
           lot.debut[lot.offsets[i + 1] - 1] > lot.fin[lot.offsets[i + 1] - 1] ||
           lot.debut[lot.offsets[i + 1] - 1] < date(1500, 1, 1);
}

/// Compte, sur les sorties de Catala, les branches que la ligne i a prises.
void compter(const Lot& lot, const ReformeRg& r, const Sorties& c, std::size_t i, Couverture& k) {
    const auto voir = [&k](Branche b, bool atteinte) { k[b] += atteinte ? 1U : 0U; };
    const auto echec = std::ranges::find(c.echecs, lot.person[i], &LegislationFailure::person);
    if (echec != c.echecs.end()) {
        voir(BaremeManquant, echec->error == LegislationError::MissingBareme);
        voir(Assertion, echec->error == LegislationError::AssertionFailed);
        voir(NatureRefusee, echec->error == LegislationError::InvalidInput && lot.nature[i] == PensionKind::DroitPropre);
        return;
    }
    if (hors_domaine(lot, i)) {
        ++k[HorsDomaine];
        return;
    }
    const Date effet = lot.effet[i];
    const Date calcul = lot.calcul[i];
    const bool vise = !r.reversion_effet_a_partir_du || effet >= *r.reversion_effet_a_partir_du;
    const bool leviers_propres = r.taux_reversion || r.age_reversion || r.heures_smic_plafond_reversion ||
                                 r.coefficient_menage_reversion || r.abattement_activite_reversion ||
                                 r.taux_majoration_reversion || r.plafond_ressources_reversion;
    voir(ReformeVisee, leviers_propres && vise);
    voir(ReformeNonVisee, leviers_propres && !vise);
    voir(ReformeAuJour, leviers_propres && effet == r.reversion_effet_a_partir_du);
    if (r.reversion_effet_a_partir_du) {
        const bool avant = c.au_plus_tot[i] < *r.reversion_effet_a_partir_du;
        voir(PremiereDateEnVigueur, avant);
        voir(PremiereDateReforme, !avant);
    }

    const bool attente = lot.droits[i] == DroitsPersonnels::EnAttente;
    voir(EnAttente, attente && !c.definitive[i]);
    voir(DefinitiveALEffet, !attente && c.definitive[i] == effet);
    voir(DefinitiveParPension, !attente && lot.derniere[i] && c.definitive[i] > effet);
    voir(DefinitiveParAge, !attente && !lot.derniere[i] && c.definitive[i] > effet);
    voir(DefinitiveDecalee, !attente && !lot.derniere[i] && c.definitive[i] > effet &&
                                r.decalage_age_ouverture_droits.value_or(months{0}) != months{0} &&
                                (!r.decalage_aod_nes_a_partir_du ||
                                 (lot.naissance[i] >= *r.decalage_aod_nes_a_partir_du &&
                                  calcul >= *r.decalage_aod_effet_a_partir_du)));

    const ValeursAnnuellesRg& v = *baremes().valeurs(year_month_day{calcul}.year());
    const std::int64_t taux = taux_applique(r, effet);
    const std::int64_t taux_max = r.taux_maximum_pension.value_or(Taux{50'000}).value();
    const Large surcote = lot.surcote[i].value();
    const bool menage = lot.situation[i] == SituationFamiliale::EnMenage;
    voir(DemiPlafond, demi(plafond_exact(r, effet, calcul, menage), 100'000));
    voir(DemiMaximum, demi(Large{v.plafond_annuel.value()} * taux_max * taux, Large{100'000} * 100'000));

    if (c.statut[i] == StatutReversion::EffetTropTot) {
        const bool deces = effet <= lot.deces[i];
        voir(TropTotDeces, deces);
        voir(TropTotAge, !deces);
        return;
    }
    voir(EffetALaLimite, effet == c.au_plus_tot[i]);
    if (lot.base[i] != lot.base_taux_plein[i] && !r.age_annulation_decote && lot.naissance_defunt[i] >= date(1955, 1, 1)) {
        const bool jeune = lot.deces[i] < decaler(lot.naissance_defunt[i], 67 * 12);
        voir(DefuntAvantAnnulation, jeune);
        voir(DefuntApresAnnulation, !jeune);
    }

    const auto premier = lot.offsets[i];
    const bool tous_courts = std::ranges::all_of(std::views::iota(premier, lot.offsets[i + 1]), [&](std::uint32_t j) {
        return lot.fin[j] - lot.debut[j] < days{28};
    });
    const bool autrui = std::ranges::contains(lot.ayant_droit.begin() + premier,
                                              lot.ayant_droit.begin() + lot.offsets[i + 1], AyantDroit::Autre);
    voir(Partage, autrui && !tous_courts);
    voir(PartsEgales, autrui && tous_courts);

    const bool reduit = lot.etat[i] == EtatReversion::DefinitiveReduite;
    const bool nouvelle = lot.nature[i] == PensionKind::ReversionNouvelle;
    // Bénéficiaire seul ayant droit : sa part est entière.
    const bool minimum = !autrui && !reduit && !nouvelle &&
                         Large{std::max(lot.base[i], lot.base_taux_plein[i]).value() + surcote} * taux <
                             Large{c.avant[i].value() - 1} * 100'000;
    voir(AuMinimum, minimum);
    voir(AuMinimumReduit, minimum && lot.duree[i] < Trimestres{60});
    voir(DemiAvant, !autrui && !reduit && !minimum && lot.base[i] == lot.base_taux_plein[i] &&
                        demi((lot.base[i].value() + surcote) * taux, 100'000));

    // Ressources du trimestre, sans revenu d'activité : quatre fois leur montant contre le plafond.
    const bool simples = lot.t_activite[i] == Cents{0} && lot.a_activite[i] == Cents{0};
    const std::int64_t plafond = c.plafond[i].value();
    const std::int64_t quatre_trimestres = 4 * lot.t_autres[i].value();
    const bool applique = !vise || r.plafond_ressources_reversion != PlafondRessources::Supprime;
    const bool revisable = lot.etat[i] == EtatReversion::Revisable;
    const bool admise = c.statut[i] != StatutReversion::RessourcesTropElevees;
    voir(AdmiseParAnnee, simples && applique && revisable && admise && quatre_trimestres > plafond);
    voir(ExactementAuPlafond, simples && applique && revisable && admise && quatre_trimestres == plafond);
    voir(TropElevees, !admise);
    voir(Suspendue, !admise && calcul > effet);
    voir(SansPlafond, simples && !applique && revisable && quatre_trimestres > plafond);
    voir(DefinitiveAuDessus, simples && !revisable && quatre_trimestres > plafond);
    if (!admise) {
        return;
    }
    voir(MontantReduit, reduit && c.montant[i] > Cents{0});
    const bool reduite = c.statut[i] == StatutReversion::Reduite && !reduit;
    const bool autres = lot.autres_reversions[i] > Cents{0};
    voir(ReduiteSeule, reduite && !autres && c.apres[i] > Cents{0});
    voir(ReduiteAvecAutres, reduite && autres && c.apres[i] > Cents{0});
    voir(RameneeAZero, reduite && c.apres[i] == Cents{0} && c.avant[i] > Cents{0});
    // Seule réversion : ce qui reste est la marge sous le plafond, (P − 4 T) / 12.
    voir(DemiApres, reduite && !autres && simples && c.avant[i] > Cents{0} && quatre_trimestres <= plafond &&
                        demi(plafond - quatre_trimestres, 12));

    voir(AuMaximum, c.montant[i] < c.apres[i]);
    voir(AuMaximumSurcote, c.montant[i] < c.apres[i] && surcote > 0 && c.montant[i] > Cents{0});
    voir(DemiMensuel, c.montant[i] < c.apres[i] && !autrui &&
                          demi((Large{v.plafond_annuel.value()} * taux_max + 1'200'000 * surcote) * taux,
                               Large{1'200'000} * 100'000));

    const std::int64_t taux_enfants = r.taux_majoration_enfants.value_or(Taux{10'000}).value();
    const NombreEnfants seuil = r.nombre_enfants_majoration_pension.value_or(NombreEnfants{3});
    voir(Nouvelle, nouvelle && c.montant[i] > Cents{0} && lot.enfants[i] >= seuil);
    if (c.maj_enfants[i] > Cents{0}) {
        const Large exact = Large{c.montant[i].value()} * taux_enfants;
        const bool au_minimum = Large{c.maj_enfants[i].value() - 1} * 100'000 >= exact;
        voir(EnfantsMinimum, au_minimum);
        voir(EnfantsTaux, !au_minimum);
        voir(DemiEnfants, !au_minimum && demi(exact, 100'000));
    }

    // Majoration de 11,1 % : due à coup sûr à 70 ans.
    const std::int64_t taux_11 = vise ? r.taux_majoration_reversion.value_or(Taux{11'100}).value() : 11'100;
    if (!attente && !nouvelle && calcul >= decaler(lot.naissance[i], 70 * 12) && c.montant[i] > Cents{1'000} &&
        taux_11 >= 1'000) {
        const Large exact = Large{c.montant[i].value()} * taux_11;
        const auto theorique = static_cast<std::int64_t>((exact + 50'000) / 100'000);
        const std::int64_t versee = c.majoration[i].value();
        voir(Onze, versee == theorique);
        voir(OnzeReduite, versee > 0 && versee < theorique);
        voir(OnzeNulle, versee == 0);
        voir(OnzeAvecAutres, versee > 0 && versee < theorique && lot.majorables[i] > Cents{0});
        voir(DemiOnze, versee == theorique && demi(exact, 100'000));
    }
}

}  // namespace

TEST_CASE("backend natif : réversion = Catala, entrées, leviers et barèmes aléatoires",
          "[fast][long][legislation][reversion]") {
    Couverture couverture{};
    std::size_t lignes = 0;
    const bool ok = rc::check("NativeBackend::reversion_rg = CatalaBackend::reversion_rg", [&] {
        const ReformeRg reforme = leviers_quelconques();
        const Lot lot = lot_quelconque(reforme);
        const Sorties c = reverser(CatalaBackend{baremes(), reforme}, lot);
        const std::string diff = compare(lot, c, reverser(NativeBackend{baremes(), reforme}, lot));
        if (!diff.empty()) {
            RC_FAIL(diff);
        }
        lignes += lot.person.size();
        if (hors_domaine(reforme)) {
            couverture[LeviersHorsDomaine] += lot.person.size();
            return;
        }
        for (std::size_t i = 0; i < lot.person.size(); ++i) {
            compter(lot, reforme, c, i, couverture);
        }
    });
    CHECK(ok);
    std::ostringstream os;
    os << lignes << " lignes";
    for (std::size_t b = 0; b < kNoms.size(); ++b) {
        os << " ; " << kNoms[b] << " : " << couverture[b];
    }
    INFO(os.str());
    for (std::size_t b = 0; b < kNoms.size(); ++b) {
        INFO("branche jamais atteinte : " << kNoms[b]);
        CHECK(couverture[b] > 0);
    }
}
