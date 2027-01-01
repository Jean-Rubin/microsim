#include "microsim/legislation/adaptation_rg.hpp"

#include "microsim/macro/hypotheses.hpp"

namespace microsim::legislation {

EntreeAcquisitionRg entree_acquisition_rg(const BilanAnnuel& b, double indice_salaire) noexcept {
    return EntreeAcquisitionRg{macro::en_euros_courants(b.salaire_de(Emploi::Prive), indice_salaire),
                               b.jours_en(EpisodeState::UnemploymentCompensated)};
}

Cents revenus_d_activite(const BilanAnnuel& b, double indice_salaire) noexcept {
    return macro::en_euros_courants(
        b.salaire_de(Emploi::Prive) + b.salaire_de(Emploi::FpSedentaire) + b.salaire_de(Emploi::FpActive),
        indice_salaire);
}

Fenetre fenetre_acquisition(Year annee, const std::optional<Date>& cloture,
                            const std::optional<Date>& depart) noexcept {
    Fenetre f = annee_civile(annee);
    if (cloture && year_of(*cloture) == annee) {
        f.fin = arret_du_compte(*cloture);
    }
    return avant_le_depart(f, depart);
}

EntreeEnfantRg FamillesRg::entree(FiliationId f) const noexcept {
    const PersonId p = cols_.parent[f];
    const PersonId c = cols_.child[f];
    // Autre parent, et première femme inscrite parmi les parents (celle qui a
    // accouché, EAD-021). Un enfant a au plus deux parents inscrits.
    PersonId autre = PersonId::invalid();
    PersonId mere = PersonId::invalid();
    for (const FiliationId g : par_enfant_[c]) {
        const PersonId q = cols_.parent[g];
        if (!mere.is_valid() && cols_.sex[q] == Sex::Female) {
            mere = q;
        }
        if (!autre.is_valid() && q != p) {
            autre = q;
        }
    }
    const bool meme_sexe = autre.is_valid() && cols_.sex[autre] == cols_.sex[p];
    const QualiteParent qualite = meme_sexe ? (p == mere ? QualiteParent::MereCoupleMemeSexe
                                                         : QualiteParent::AutreParentMemeSexe)
                                            : (p == mere ? QualiteParent::Mere : QualiteParent::Pere);
    return EntreeEnfantRg{cols_.birth[c], qualite, cols_.upbringing[f],
                          autre.is_valid() ? cols_.death[autre] : std::nullopt};
}

Trimestres trimestres_invalidite(const FamillesRg& familles, PersonId p, const EpisodeColumns& ep,
                                 std::span<const EpisodeId> eps, Fenetre f) noexcept {
    const FamillesColumns& cols = familles.colonnes();
    if (cols.inaptitude[p] != Inaptitude::ExInvalide || *cols.debut_inaptitude[p] > f.debut || f.fin <= f.debut) {
        return Trimestres{0};
    }
    const auto utiles = episodes_depuis(ep, eps, f.debut);
    if (!utiles.empty() && ep.start[utiles.front()] <= f.debut) {
        const EpisodeState s = ep.state[utiles.front()];
        if (is_employment(s) && s != EpisodeState::EmploymentPrivate) {
            return Trimestres{0};
        }
    }
    return Trimestres{4};
}

}  // namespace microsim::legislation
