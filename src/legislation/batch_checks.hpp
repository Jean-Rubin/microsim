#pragma once

// Contrôles de forme des lots, communs aux backends Catala et natif (en-tête
// privé de src/legislation/) : un lot mal formé échoue en entier, avec
// SizeMismatch, de la même façon quel que soit le backend.

#include "microsim/legislation/backend.hpp"

#include <algorithm>
#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace microsim::legislation::detail {

/// Offsets croissants, de 0 au nombre de lignes, et colonnes de même longueur.
[[nodiscard]] inline bool carriere_valide(const CarriereRg& c, std::size_t n) {
    const std::size_t lignes = c.annee.size();
    if (c.offsets.size() != n + 1 || c.offsets.front() != 0 || c.offsets.back() != lignes ||
        c.salaire_porte_au_compte.size() != lignes || c.trimestres_cotises.size() != lignes ||
        c.trimestres_assimiles.size() != lignes || c.trimestres_autres_regimes.size() != lignes ||
        (!c.trimestres_avpf.empty() && c.trimestres_avpf.size() != lignes)) {
        return false;
    }
    for (std::size_t i = 0; i < n; ++i) {
        if (c.offsets[i] > c.offsets[i + 1]) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] inline bool traitements_valides(const TraitementsFp& t, std::size_t n) {
    const std::size_t lignes = t.annee.size();
    return t.traitement.size() == lignes && t.jours.size() == lignes && t.offsets.size() == n + 1 &&
           t.offsets.front() == 0 && t.offsets.back() == lignes && std::ranges::is_sorted(t.offsets);
}

[[nodiscard]] inline bool mariages_valides(const MariagesRg& m, std::size_t n) {
    const std::size_t lignes = m.debut.size();
    return m.fin.size() == lignes && m.ayant_droit.size() == lignes && m.offsets.size() == n + 1 &&
           m.offsets.front() == 0 && m.offsets.back() == lignes && std::ranges::is_sorted(m.offsets);
}

[[nodiscard]] inline bool carriere_longue_valide(const CarriereLongueIn& c, std::size_t n) {
    return c.debut_activite.size() == n && c.annee_2023_avant_reforme.size() == n;
}

[[nodiscard]] inline bool debut_activite_valide(const DebutActiviteIn& in, const DebutActiviteOut& out) {
    const std::size_t n = in.person.size();
    return in.date_naissance.size() == n && carriere_valide(in.carriere, n) && out.debut_activite.size() == n;
}

/// Colonne facultative : vide, ou une valeur par ligne.
template <class T>
[[nodiscard]] bool facultative(std::span<T> colonne, std::size_t n) noexcept {
    return colonne.empty() || colonne.size() == n;
}

/// Valeur d'une telle colonne à la ligne i : absente si elle est vide.
template <class T>
[[nodiscard]] std::optional<T> valeur_facultative(std::span<const std::optional<T>> colonne, std::size_t i) noexcept {
    return colonne.empty() ? std::nullopt : colonne[i];
}

/// Entrée et sortie facultatives de l'AVPF : la sortie est obligatoire si le lot a une entrée.
template <class T>
[[nodiscard]] bool avpf_valide(std::span<const T> entree, std::span<Trimestres> sortie, std::size_t n) noexcept {
    return facultative(entree, n) && facultative(sortie, n) && (entree.empty() || !sortie.empty() || n == 0);
}

/// Ses `m` lignes à partir de la ligne i.
template <class T>
[[nodiscard]] std::span<T> lignes_facultatives(std::span<T> colonne, std::size_t i, std::size_t m) noexcept {
    return colonne.empty() ? colonne : colonne.subspan(i, m);
}

[[nodiscard]] inline bool liquidation_valide(const LiquidationRgIn& in, const LiquidationRgOut& out) {
    const std::size_t n = in.person.size();
    return in.date_naissance.size() == n && in.date_effet.size() == n && in.trimestres_enfants.size() == n &&
           in.nombre_enfants_majoration.size() == n && in.nombre_enfants_eus.size() == n &&
           in.majorations_enfants_autres_regimes.size() == n && in.date_deces.size() == n &&
           carriere_longue_valide(in.carriere_longue, n) && carriere_valide(in.carriere, n) &&
           out.statut.size() == n && out.date_ouverture_droits.size() == n && out.duree_requise.size() == n &&
           out.duree_assurance.size() == n && out.duree_tous_regimes.size() == n &&
           out.trimestres_cotises_tous_regimes.size() == n && out.sam.size() == n &&
           out.trimestres_decote.size() == n &&
           out.trimestres_surcote.size() == n && out.taux.size() == n && out.pension_mensuelle.size() == n &&
           out.pension_base.size() == n && out.montant_surcote.size() == n && out.pension_base_taux_plein.size() == n &&
           facultative(in.provisoire, n) && facultative(in.plancher, n) && facultative(in.inapte_ou_invalide, n) &&
           facultative(out.pension_sans_majoration, n) &&
           facultative(out.duree_proratisation, n);
}

[[nodiscard]] inline bool liquidation_fp_valide(const LiquidationFpIn& in, const LiquidationFpOut& out) {
    const std::size_t n = in.person.size();
    return in.date_naissance.size() == n && in.date_effet.size() == n && in.date_deces.size() == n &&
           in.date_cessation.size() == n &&
           in.jours_services.size() == n && in.jours_services_actifs.size() == n &&
           in.trimestres_bonification.size() == n && in.trimestres_majoration.size() == n &&
           in.trimestres_enfants_rg.size() == n && in.nombre_enfants_eleves.size() == n &&
           in.traitement_derniere_annee.size() == n && in.jours_derniere_annee.size() == n &&
           carriere_longue_valide(in.carriere_longue, n) &&
           carriere_valide(in.carriere, n) && traitements_valides(in.traitements, n) && out.statut.size() == n &&
           out.date_ouverture_droits.size() == n &&
           out.duree_requise.size() == n && out.trimestres_liquidables.size() == n &&
           out.duree_assurance.size() == n && out.trimestres_decote.size() == n &&
           out.trimestres_surcote.size() == n && out.pension_mensuelle.size() == n && out.pension_base.size() == n &&
           out.montant_surcote.size() == n && out.pension_base_sans_decote.size() == n &&
           out.complement_minimum_garanti.size() == n && out.traitement_mensuel.size() == n &&
           facultative(in.provisoire, n) && facultative(in.quinze_ans_actifs, n);
}

[[nodiscard]] inline bool cumul_valide(const CumulIn& in, const CumulOut& out) {
    const std::size_t n = in.person.size();
    const std::size_t emplois = in.emplois.debut.size();
    const auto de_taille_n = [n](const auto&... colonnes) { return ((colonnes.size() == n) && ...); };
    for (std::size_t p = 0; p < kPensionsPropres; ++p) {
        const PensionsCumul& x = in.pensions.valeurs[p];
        if (!de_taille_n(x.etat, x.effet, x.montant, out.reductions.valeurs[p], out.suspensions.valeurs[p])) {
            return false;
        }
    }
    return de_taille_n(in.date_naissance, in.date_deces, in.revenus, in.trimestres_manquants, in.dernier_salaire,
                       in.coefficient_dernier_salaire, in.effet_retraite_progressive, out.regle,
                       out.date_cumul_integral, out.mois_suspendus) &&
           in.emplois.fin.size() == emplois && in.emplois.offsets.size() == n + 1 && in.emplois.offsets.front() == 0 &&
           in.emplois.offsets.back() == emplois && std::ranges::is_sorted(in.emplois.offsets);
}

[[nodiscard]] inline bool reversion_valide(const ReversionRgIn& in, const ReversionRgOut& out) {
    const std::size_t n = in.person.size();
    const auto entrees = {
        in.naissance_defunt.size(), in.deces.size(), in.duree_assurance_defunt.size(), in.pension_base.size(),
        in.pension_base_taux_plein.size(), in.montant_surcote.size(), in.nature.size(), in.naissance.size(), in.date_effet.size(),
        in.date_calcul.size(), in.situation.size(), in.ressources_trimestre.activite_abattable.size(),
        in.ressources_trimestre.autres.size(), in.ressources_annee.activite_abattable.size(),
        in.ressources_annee.autres.size(), in.autres_reversions.size(), in.droits_personnels.size(),
        in.derniere_pension_personnelle.size(), in.nombre_enfants_eus.size(), in.etat.size(),
        in.montant_reduit.size(), in.pensions_trimestre.size(), in.reversions_majorables_trimestre.size()};
    const auto sorties = {out.statut.size(), out.date_effet_au_plus_tot.size(), out.plafond_ressources.size(),
                          out.maximum_annuel.size(), out.montant_avant_ressources.size(),
                          out.montant_apres_ressources.size(), out.montant.size(), out.majoration_enfants.size(),
                          out.majoration_reversion.size(), out.pension_mensuelle.size(), out.date_definitive.size()};
    const auto longueur_n = [n](std::size_t taille) { return taille == n; };
    return std::ranges::all_of(entrees, longueur_n) && std::ranges::all_of(sorties, longueur_n) &&
           mariages_valides(in.mariages, n);
}

[[nodiscard]] inline bool nouvelle_pension_valide(const NouvellePensionRgIn& in, const NouvellePensionRgOut& out) {
    const std::size_t n = in.person.size();
    const CarriereCumul& c = in.carriere;
    const std::size_t lignes = c.annee.size();
    const auto de_taille = [](std::size_t t, const auto&... colonnes) { return ((colonnes.size() == t) && ...); };
    return de_taille(n, in.date_naissance, in.date_effet, in.date_deces, in.effet_premiere_pension,
                     in.trimestres_premiere_pension, out.trimestres, out.salaire_annuel_moyen, out.pension_mensuelle) &&
           de_taille(lignes, c.salaire_porte_au_compte, c.trimestres, c.jours) && c.offsets.size() == n + 1 &&
           c.offsets.front() == 0 && c.offsets.back() == lignes && std::ranges::is_sorted(c.offsets);
}

/// Échec de tout le lot : SizeMismatch une seule fois (personne invalide), une
/// autre erreur pour chaque personne.
[[nodiscard]] inline BatchResult whole_batch_failure(LegislationError e, std::span<const PersonId> person) {
    std::vector<LegislationFailure> out;
    if (e == LegislationError::SizeMismatch) {
        out.push_back(LegislationFailure{PersonId::invalid(), e});
    } else {
        out.reserve(person.size());
        for (const PersonId p : person) {
            out.push_back(LegislationFailure{p, e});
        }
    }
    return std::unexpected(std::move(out));
}

/// Toutes les colonnes d'un lot MinimumRg ont la longueur de `person` ; la surcote est facultative.
[[nodiscard]] inline bool tailles_coherentes(const MinimumRgIn& in, const MinimumRgOut& out) noexcept {
    const std::size_t n = in.person.size();
    return in.date_effet.size() == n && in.pension_base.size() == n && in.pension_complementaire.size() == n &&
           in.pension_publique.size() == n && in.pension_publique_base.size() == n && in.surcote_publique.size() == n &&
           in.complement_minimum_garanti.size() == n && in.rente_additionnelle.size() == n &&
           in.trimestres_decote.size() == n && in.duree_assurance.size() == n && in.duree_tous_regimes.size() == n &&
           in.duree_proratisation.size() == n && in.trimestres_cotises.size() == n &&
           in.trimestres_cotises_tous_regimes.size() == n && in.nombre_enfants_eus.size() == n &&
           (in.surcote.empty() || in.surcote.size() == n) && out.complement.size() == n &&
           out.complement_servi.size() == n;
}

}  // namespace microsim::legislation::detail
