#pragma once

// Retraite progressive : double natif de `OuvertureProgressive`
// (legislation/regime_general/rg_retraite_progressive.catala_fr), que partagent les liquidations
// natives du régime général et de la fonction publique. En-tête privé de src/legislation/. Les
// articles et les cas types sont dans le fichier Catala.

#include "microsim/legislation/baremes_progressive.hpp"

#include "arithmetique_native.hpp"

#include <cstdint>

namespace microsim::legislation::detail {

struct OuvertureProgressive {
    Date date_age;
    bool droit_ouvert;
};

/// `duree` : tous régimes de base, à la date d'effet. Une `Quotite` est un pourcentage entier :
/// l'arrondi de R. 161-19-6 est déjà fait.
[[nodiscard]] constexpr OuvertureProgressive ouverture_progressive(const ParametresRetraiteProgressive& p,
                                                                   Quotite quotite, Date naissance, Date effet,
                                                                   std::int64_t duree) noexcept {
    const Date date_age = ajoute_mois(naissance, p.age_minimum.count());
    const std::int64_t part = std::int64_t{quotite.value()} * 1'000;  // en 1e-5, comme Taux
    return {date_age, effet >= p.age_minimum_debut && effet >= date_age && duree >= p.duree_minimale.value() &&
                          part >= p.quotite_minimale.value() && part <= p.quotite_maximale.value()};
}

}  // namespace microsim::legislation::detail
