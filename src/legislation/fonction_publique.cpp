#include "microsim/legislation/fonction_publique.hpp"

#include "microsim/legislation/rafp.hpp"
#include "microsim/macro/hypotheses.hpp"
#include "microsim/rng/streams.hpp"

#include "tranches.hpp"

#include <algorithm>
#include <chrono>
#include <optional>
#include <utility>

namespace microsim::legislation {

Jours jours_publics(const BilanAnnuel& b) noexcept {
    return b.jours_en(EpisodeState::EmploymentFpSedentaire) + b.jours_en(EpisodeState::EmploymentFpActive);
}

bool acquiert_fonction_publique(const BilanAnnuel& b) noexcept { return jours_publics(b) > Jours{0}; }

VersantFp tirer_versant(rng::Seed seed, rng::Replication replication, PersonId p, const PartsFp& parts) noexcept {
    // Un attribut de la personne, pas un événement d'une année : l'année de la clé est fixe.
    const rng::StreamKey key{seed, rng::StreamId::VersantFp, Year{0}, replication};
    const double u = rng::uniform(key, p, rng::EventRank{0});
    return u * 100'000.0 < static_cast<double>(parts.sre.value()) ? VersantFp::Etat : VersantFp::TerritorialHospitalier;
}

Taux part_des_primes(const PartsFp& parts, VersantFp versant) noexcept {
    switch (versant) {
        case VersantFp::Etat: return parts.primes_sre;
        case VersantFp::TerritorialHospitalier: return parts.primes_cnracl;
    }
    return parts.primes_cnracl;
}

void LotAcquisitionFp::commencer(const ContexteRg& ctx, Year annee) {
    annee_ = annee;
    couvert_ = ctx.indices->couvre(annee);
    indice_salaire_ = couvert_ ? ctx.indices->salaire(annee) : 1.0;
    parts_ = ctx.parts_fp;
    person_.clear();
    versant_.clear();
    traitement_.clear();
    traitement_temps_plein_.clear();
    liquidables_.clear();
    primes_.clear();
    sedentaires_.clear();
    actifs_.clear();
    ligne_.clear();
    ligne_des_jours_.assign(367, kAucune);  // de 0 à 366 jours
    premier_.clear();
    jours_.clear();
}

void LotAcquisitionFp::ajouter(PersonId p, VersantFp versant, const BilanAnnuel& b) {
    const Cents salaire = b.salaire_de(Emploi::FpSedentaire) + b.salaire_de(Emploi::FpActive);
    const Jours jours = jours_publics(b);
    person_.push_back(p);
    versant_.push_back(versant);
    const Cents courant = macro::en_euros_courants(salaire, indice_salaire_);
    const Taux primes = part_des_primes(parts_, versant);
    const Cents traitement = traitement_du_salaire(courant, primes);
    traitement_.push_back(traitement);
    traitement_temps_plein_.push_back(
        traitement_du_salaire(macro::en_euros_courants(b.salaire_public_temps_plein, indice_salaire_), primes));
    liquidables_.push_back(b.jours_publics_ponderes);
    primes_.push_back(courant - traitement);
    sedentaires_.push_back(b.jours_en(EpisodeState::EmploymentFpSedentaire));
    actifs_.push_back(b.jours_en(EpisodeState::EmploymentFpActive));
    std::uint32_t& ligne = ligne_des_jours_[static_cast<std::size_t>(jours.value())];
    if (ligne == kAucune) {
        ligne = static_cast<std::uint32_t>(jours_.size());
        premier_.push_back(p);
        jours_.push_back(jours);
    }
    ligne_.push_back(ligne);
}

BatchResult LotAcquisitionFp::executer(const ContexteRg& ctx) {
    trimestres_.assign(jours_.size(), Trimestres{0});
    points_.assign(person_.size(), CentiPoints{0});
    if (person_.empty()) {
        return {};
    }
    if (!couvert_) {
        return echec_du_lot(person_, LegislationError::MissingBareme);
    }
    std::vector<LegislationFailure> echecs;
    if (annee_ >= kPremiereAnneeRafp) {
        if (BatchResult r = ctx.backend.acquisition_rafp(annee_, AcquisitionRafpIn{person_, traitement_, primes_},
                                                         AcquisitionRafpOut{points_});
            !r) {
            echecs = std::move(r.error());
        }
    }
    const BatchResult r =
        ctx.backend.acquisition_fp(annee_, AcquisitionFpIn{premier_, jours_}, AcquisitionFpOut{trimestres_});
    if (!r) {
        // Une ligne en échec vaut pour toutes les personnes qui ont ce nombre de jours.
        std::vector<std::optional<LegislationError>> erreur(jours_.size());
        for (const LegislationFailure& f : r.error()) {
            if (!f.person.is_valid()) {
                return r;
            }
            erreur[static_cast<std::size_t>(std::ranges::find(premier_, f.person) - premier_.begin())] = f.error;
        }
        for (std::size_t i = 0; i < person_.size(); ++i) {
            const auto& e = erreur[ligne_[i]];
            // Une personne n'a qu'un échec, même si ses points ont échoué aussi.
            if (e && !std::ranges::contains(echecs, person_[i], &LegislationFailure::person)) {
                echecs.push_back({person_[i], *e});
            }
        }
    }
    return echecs.empty() ? BatchResult{} : std::unexpected(std::move(echecs));
}

}  // namespace microsim::legislation
