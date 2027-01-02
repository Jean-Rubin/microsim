#pragma once

// Identifiants des flux aléatoires, un par module (SPEC.md § 9).
//
// Règles :
//   - valeurs explicites et figées : changer la valeur d'un flux change toutes
//     les simulations qui l'utilisent ;
//   - on ajoute un flux à la suite, sans jamais réutiliser une valeur retirée ;
//   - 0 est interdit, pour qu'un StreamId{} oublié ne passe pas inaperçu ;
//   - toute imputation de la couche d'adaptation légale a son propre flux
//     (SPEC.md § 6.2).
//
// Garde-fou à la compilation : stream_name() est un switch sans default.
//   - deux énumérateurs de même valeur donnent « duplicate case value »,
//     qui est une erreur dure ;
//   - un énumérateur absent du switch est rejeté par -Wswitch (-Werror).
// kAllStreams doit lister tous les énumérateurs : tests/test_rng.cpp le vérifie.

#include <array>
#include <cstdint>
#include <string_view>

namespace microsim::rng {

enum class StreamId : std::uint16_t {
    PopulationSynthetique = 1,  // tâche 5
    Mortalite = 2,              // tâche 6
    Naissances = 3,             // tâche 6
    MarcheTravail = 4,          // tâche 6
    Salaires = 5,               // tâche 6
    MarcheMatrimonial = 6,      // J2, tâche 3
    Appariement = 7,            // J2, tâche 4
    Menages = 8,                // J2, tâche 5
    Depart = 9,                 // J3, tâche 4
    VersantFp = 10,             // J4, tâche 3
    CumulEmploi = 11,           // J4 bis, tâche 5
    Progressive = 12,           // J4 bis, tâche 9
    Calage = 13,                // J5, tâche 9
    Immigration = 14,           // J5, tâche 10
    Avpf = 15,                  // J5, tâche 10 bis
    ValeurOption = 16,          // J5, tâche 11
    NonRecoursAspa = 17,        // J5, tâche 12
    Inaptitude = 18,            // J5, tâche 13 ter
};

/// Nom stable du flux (manifeste, journaux). Aussi garde-fou d'unicité (voir plus haut).
[[nodiscard]] constexpr std::string_view stream_name(StreamId s) noexcept {
    switch (s) {
        case StreamId::PopulationSynthetique: return "PopulationSynthetique";
        case StreamId::Mortalite: return "Mortalite";
        case StreamId::Naissances: return "Naissances";
        case StreamId::MarcheTravail: return "MarcheTravail";
        case StreamId::Salaires: return "Salaires";
        case StreamId::MarcheMatrimonial: return "MarcheMatrimonial";
        case StreamId::Appariement: return "Appariement";
        case StreamId::Menages: return "Menages";
        case StreamId::Depart: return "Depart";
        case StreamId::VersantFp: return "VersantFp";
        case StreamId::CumulEmploi: return "CumulEmploi";
        case StreamId::Progressive: return "Progressive";
        case StreamId::Calage: return "Calage";
        case StreamId::Immigration: return "Immigration";
        case StreamId::Avpf: return "Avpf";
        case StreamId::ValeurOption: return "ValeurOption";
        case StreamId::NonRecoursAspa: return "NonRecoursAspa";
        case StreamId::Inaptitude: return "Inaptitude";
    }
    return {};  // valeur hors énumération : nom vide
}

/// Liste exhaustive des flux, dans l'ordre des valeurs.
inline constexpr std::array kAllStreams{
    StreamId::PopulationSynthetique,
    StreamId::Mortalite,
    StreamId::Naissances,
    StreamId::MarcheTravail,
    StreamId::Salaires,
    StreamId::MarcheMatrimonial,
    StreamId::Appariement,
    StreamId::Menages,
    StreamId::Depart,
    StreamId::VersantFp,
    StreamId::CumulEmploi,
    StreamId::Progressive,
    StreamId::Calage,
    StreamId::Immigration,
    StreamId::Avpf,
    StreamId::ValeurOption,
    StreamId::NonRecoursAspa,
    StreamId::Inaptitude,
};

}  // namespace microsim::rng
