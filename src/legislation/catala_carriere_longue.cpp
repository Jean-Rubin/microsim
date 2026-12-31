// Backend Catala, carrières longues (legislation/regime_general/rg_carriere_longue.catala_fr ;
// J4 bis, tâche 2) : début d'activité, et dossier lu par les deux liquidations.

#include "catala_carriere_longue.hpp"

#include "microsim/legislation/catala_backend.hpp"

#include "batch_checks.hpp"
#include "catala_glue.hpp"
#include "regles_carriere_longue.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <new>
#include <optional>

namespace microsim::legislation {

// Fonctions appelées sous catala_do : aucun objet non trivialement destructible. Les valeurs
// Catala vivent dans son tas, libéré après la ligne.

namespace {

using detail::to_catala;
using detail::to_catala_int;

const RgCarriereLongue__AnneeCotisee* annee_cotisee(Year annee, CATALA_INT cotises, CATALA_INT assimiles,
                                                      CATALA_INT avpf) {
    auto* a = static_cast<RgCarriereLongue__AnneeCotisee*>(catala_malloc(sizeof(RgCarriereLongue__AnneeCotisee)));
    a->RgCarriereLongue__annee = to_catala_int(static_cast<int>(annee));
    a->RgCarriereLongue__trimestres_cotises = cotises;
    a->RgCarriereLongue__trimestres_assimiles = assimiles;
    a->RgCarriereLongue__trimestres_avpf = avpf;
    return a;
}

/// Voies ouvertes à cette génération dans la rédaction en vigueur à `redaction`.
const catala_array* voies(const BaremesRg& baremes, Date naissance, Date redaction) {
    auto* out = static_cast<catala_array*>(catala_malloc(sizeof(catala_array)));
    const std::size_t maximum = redaction_carriere_longue(baremes.carriere_longue, redaction).size();
    auto** elements = static_cast<const void**>(catala_malloc((maximum + 1) * sizeof(void*)));
    out->size = 0;
    pour_chaque_voie(baremes.carriere_longue, naissance, redaction, [&](DebutAvant d, const RegleCarriereLongue& regle) {
        auto* v = static_cast<RgCarriereLongue__VoieCarriereLongue*>(
            catala_malloc(sizeof(RgCarriereLongue__VoieCarriereLongue)));
        v->RgCarriereLongue__debut_avant = to_catala_int(static_cast<int>(d));
        v->RgCarriereLongue__age = to_catala(regle.age);
        v->RgCarriereLongue__trimestres_en_plus = to_catala(regle.trimestres_en_plus);
        v->RgCarriereLongue__trimestres_valides_en_plus = to_catala(regle.trimestres_valides_en_plus);
        elements[out->size++] = v;
    });
    out->elements = elements;
    return out;
}

const catala_array* aucune_voie() {
    auto* out = static_cast<catala_array*>(catala_malloc(sizeof(catala_array)));
    out->size = 0;
    out->elements = static_cast<const void**>(catala_malloc(sizeof(void*)));
    return out;
}

struct DebutBatch {
    const DebutActiviteIn* in;
    const DebutActiviteOut* out;
};

std::optional<LegislationError> debut_activite_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const DebutBatch*>(context);
    const CarriereRg& c = b.in->carriere;
    const std::size_t first = c.offsets[i];
    const std::size_t n = c.offsets[i + 1] - first;
    auto* carriere = static_cast<catala_array*>(catala_malloc(sizeof(catala_array)));
    auto** elements = static_cast<const void**>(catala_malloc(n * sizeof(void*)));
    for (std::size_t k = 0; k < n; ++k) {
        const std::size_t l = first + k;
        elements[k] = annee_cotisee(
            c.annee[l], to_catala_int(std::int64_t{c.trimestres_cotises[l].value()} + c.trimestres_autres_regimes[l].value()),
            to_catala(c.trimestres_assimiles[l]), to_catala(c.avpf(l)));
    }
    carriere->size = n;
    carriere->elements = elements;

    RgCarriereLongue__DebutActivite_in in{};
    in.RgCarriereLongue__date_naissance_in = to_catala(b.in->date_naissance[i]);
    in.RgCarriereLongue__carriere_in = carriere;
    in.RgCarriereLongue__trimestres_minimum_in = CATALA_NONE;
    in.RgCarriereLongue__trimestres_minimum_ne_en_fin_d_annee_in = CATALA_NONE;
    in.RgCarriereLongue__trimestres_max_par_annee_in = CATALA_NONE;
    const RgCarriereLongue__DebutActivite& r = *RgCarriereLongue__debut_activite(&in);

    std::optional<DebutAvant> debut;
    if (const std::optional<std::int64_t> age = detail::to_optional_int64(r.RgCarriereLongue__debut_avant)) {
        for (const DebutAvant d : detail::kDebutsActivite) {
            if (*age == static_cast<std::int64_t>(d)) {
                debut = d;
            }
        }
        if (!debut) {
            return LegislationError::NonRepresentable;
        }
    }
    b.out->debut_activite[i] = debut;
    return std::nullopt;
}

}  // namespace

namespace detail {

const RgCarriereLongue__DossierCarriereLongue* dossier_carriere_longue(const BaremesRg& baremes,
                                                                       const CarriereLongueIn& in, std::size_t i,
                                                                       Date naissance, Date effet) {
    const std::optional<DebutAvant>& debut = in.debut_activite[i];
    const std::optional<Trimestres> duree = duree_requise_avant_2023(baremes.duree_avant_2023, naissance);
    const std::optional<TrimestresAnnee>& a = in.annee_2023_avant_reforme[i];
    void* place = catala_malloc(sizeof(RgCarriereLongue__DossierCarriereLongue));
    return new (place) RgCarriereLongue__DossierCarriereLongue{
        debut ? catala_some(to_catala_int(static_cast<int>(*debut))) : CATALA_NONE,
        debut ? voies(baremes, naissance, effet) : aucune_voie(),
        debut ? voies(baremes, naissance, kReforme2023 - std::chrono::days{1}) : aucune_voie(),
        duree ? catala_some(to_catala(*duree)) : CATALA_NONE,
        a ? catala_some(annee_cotisee(kAnneeReforme2023, to_catala(a->cotises), to_catala(a->assimiles),
                                      to_catala(a->avpf)))
          : CATALA_NONE,
    };
}

}  // namespace detail

BatchResult CatalaBackend::debut_activite(const DebutActiviteIn& in, const DebutActiviteOut& out) const {
    if (!detail::debut_activite_valide(in, out)) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const DebutBatch batch{&in, &out};
    return detail::to_batch_result(detail::run_rows(in.person.size(), &debut_activite_row, &batch), in.person);
}

}  // namespace microsim::legislation
