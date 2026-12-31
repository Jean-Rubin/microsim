#include "microsim/legislation/baremes_rg.hpp"

#include "microsim/legislation/baremes_fp.hpp"
#include "microsim/legislation/baremes_transitions.hpp"

#include "baremes_csv.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <span>
#include <string>

namespace microsim::legislation {
namespace {

using namespace baremes_csv;

/// Coefficient 1 pour les salaires absents de la fin d'une table, jusqu'à ceux de `derniere`.
void completer(TableCoefficientsRg& t, Year derniere) {
    const int n = static_cast<int>(derniere) - static_cast<int>(t.premiere_annee) + 1;
    if (n > static_cast<int>(t.coefficients.size())) {
        t.coefficients.resize(static_cast<std::size_t>(n), Coefficient{1000});
    }
}

/// Année qui précède la dernière date d'effet de la table : la règle n'en lit pas de plus récente.
Year derniere_annee_utile(const TableCoefficientsRg& t) {
    return std::chrono::year_month_day{t.effet_fin}.year() - std::chrono::years{1};
}

/// Après cette année, le salaire validant un trimestre vaut 150 heures de SMIC (R. 351-9) : il se
/// calcule dans rg_acquisition.catala_fr.
constexpr Year kDernierSalaireValidantPublie{2013};

std::expected<std::vector<ValeursAnnuellesRg>, BaremeLoadError> charger_annuel(
    const std::filesystem::path& fichier) {
    const auto texte = lire(fichier);
    if (!texte) {
        return std::unexpected(texte.error());
    }
    // annee;plafond_annuel_cents;smic_horaire_cents;salaire_trimestre_cents;source_plafond;source_smic
    const auto ls = lignes(fichier, *texte, 6);
    if (!ls) {
        return std::unexpected(ls.error());
    }
    std::vector<ValeursAnnuellesRg> out;
    for (const csv::Ligne& l : *ls) {
        const auto annee = parse_int<int>(l.champs[0]);
        const auto plafond = parse_int<std::int64_t>(l.champs[1]);
        // Pas de SMIC avant 1951 : vide, jamais au milieu de la série.
        const bool sans_smic = l.champs[2].empty() && (out.empty() || out.back().smic_horaire_1er_janvier == Cents{0});
        const auto smic = sans_smic ? std::optional<std::int64_t>{0} : parse_int<std::int64_t>(l.champs[2]);
        // Salaire validant un trimestre : publié jusqu'en 2013, vide ensuite.
        const bool sans_trimestre = l.champs[3].empty();
        const auto trimestre = parse_int<std::int64_t>(l.champs[3]);
        const bool trimestre_attendu = annee && Year{*annee} <= kDernierSalaireValidantPublie;
        if (trimestre_attendu == sans_trimestre || (!sans_trimestre && (!trimestre || *trimestre <= 0))) {
            return std::unexpected(BaremeLoadError{fichier, l.numero, "salaire validant un trimestre invalide"});
        }
        if (!annee || !plafond || !smic || *plafond <= 0 || (*smic <= 0 && !sans_smic) || l.champs[4].empty()) {
            return std::unexpected(BaremeLoadError{fichier, l.numero, "valeur invalide"});
        }
        const Year y{*annee};
        if (!out.empty() && y != out.back().annee + std::chrono::years{1}) {
            return std::unexpected(
                BaremeLoadError{fichier, l.numero, "années non consécutives ou non croissantes"});
        }
        out.push_back(ValeursAnnuellesRg{y, Cents{*plafond}, Cents{*smic},
                                         sans_trimestre ? std::nullopt : std::optional{Cents{*trimestre}}});
    }
    if (out.empty()) {
        return std::unexpected(BaremeLoadError{fichier, 0, "aucune ligne"});
    }
    return out;
}

/// Assiette mensuelle de l'AVPF, portée dans les valeurs annuelles. Années consécutives, jusqu'à la
/// dernière de `annuel`.
std::expected<void, BaremeLoadError> charger_avpf(const std::filesystem::path& fichier,
                                                  std::vector<ValeursAnnuellesRg>& annuel) {
    const auto texte = lire(fichier);
    if (!texte) {
        return std::unexpected(texte.error());
    }
    // annee;assiette_mensuelle_cents;smic_horaire;heures;source
    const auto ls = lignes(fichier, *texte, 5);
    if (!ls) {
        return std::unexpected(ls.error());
    }
    auto it = annuel.end();
    for (const csv::Ligne& l : *ls) {
        const auto annee = parse_int<int>(l.champs[0]);
        const auto assiette = parse_int<std::int64_t>(l.champs[1]);
        if (!annee || !assiette || *assiette <= 0 || l.champs[4].empty()) {
            return std::unexpected(BaremeLoadError{fichier, l.numero, "valeur invalide"});
        }
        if (it == annuel.end()) {
            it = std::ranges::find(annuel, Year{*annee}, &ValeursAnnuellesRg::annee);
        }
        if (it == annuel.end() || it->annee != Year{*annee}) {
            return std::unexpected(
                BaremeLoadError{fichier, l.numero, "années non consécutives, ou hors de pass_smic.csv"});
        }
        it->assiette_avpf_mensuelle = Cents{*assiette};
        ++it;
    }
    if (ls->empty() || it != annuel.end()) {
        return std::unexpected(BaremeLoadError{fichier, 0, "la série doit finir avec pass_smic.csv"});
    }
    return {};
}

std::expected<std::vector<TableCoefficientsRg>, BaremeLoadError> charger_coefficients(
    const std::filesystem::path& fichier) {
    const auto texte = lire(fichier);
    if (!texte) {
        return std::unexpected(texte.error());
    }
    // effet_debut;effet_fin;annee_salaire;coefficient_milliemes;source
    const auto ls = lignes(fichier, *texte, 5);
    if (!ls) {
        return std::unexpected(ls.error());
    }
    std::vector<TableCoefficientsRg> out;
    for (const csv::Ligne& l : *ls) {
        const auto debut = parse_date(l.champs[0]);
        const auto fin = parse_date(l.champs[1]);
        const auto annee = parse_int<int>(l.champs[2]);
        const auto coef = parse_int<std::int32_t>(l.champs[3]);
        if (!debut || !fin || !annee || !coef || *coef <= 0 || *fin < *debut) {
            return std::unexpected(BaremeLoadError{fichier, l.numero, "valeur invalide"});
        }
        const Year y{*annee};
        const bool nouvelle = out.empty() || out.back().effet_debut != *debut || out.back().effet_fin != *fin;
        if (nouvelle) {
            if (!out.empty() && *debut <= out.back().effet_fin) {
                return std::unexpected(
                    BaremeLoadError{fichier, l.numero, "périodes d'effet non croissantes ou chevauchantes"});
            }
            out.push_back(TableCoefficientsRg{*debut, *fin, y, {}});
        }
        TableCoefficientsRg& t = out.back();
        const auto attendue = t.premiere_annee + std::chrono::years{static_cast<int>(t.coefficients.size())};
        if (y != attendue) {
            return std::unexpected(
                BaremeLoadError{fichier, l.numero, "années de salaire non consécutives dans la période"});
        }
        t.coefficients.push_back(Coefficient{*coef});
    }
    if (out.empty()) {
        return std::unexpected(BaremeLoadError{fichier, 0, "aucune ligne"});
    }
    // Table servie l'année qui suit celle de son arrêté (d'avril à mars, jusqu'en 1973) : elle ne
    // cite pas le salaire de l'année passée, qu'aucune revalorisation n'a encore touché.
    for (TableCoefficientsRg& t : out) {
        completer(t, derniere_annee_utile(t));
    }
    return out;
}

struct Revalorisations {
    std::vector<RevalorisationDatee> pensions;
    std::vector<RevalorisationDatee> salaires;
};

std::expected<Revalorisations, BaremeLoadError> charger_revalorisations(const std::filesystem::path& fichier) {
    Revalorisations out;
    // effet;pensions;salaires;source
    const auto lu = parcourir(fichier, 4, [&](const Champs& c) -> std::string {
        const auto effet = parse_date(c[0]);
        const auto pensions = parse_int<Taux::rep>(c[1]);
        const auto salaires = parse_int<Taux::rep>(c[2]);
        if (!effet || !pensions || !salaires || *pensions <= 0 || *salaires <= 0) {
            return "valeur invalide";
        }
        if (!out.pensions.empty() && *effet <= out.pensions.back().effet) {
            return "dates d'effet non croissantes";
        }
        out.pensions.push_back({*effet, Taux{*pensions}});
        out.salaires.push_back({*effet, Taux{*salaires}});
        return {};
    });
    if (!lu) {
        return std::unexpected(lu.error());
    }
    return out;
}

std::expected<std::vector<RevalorisationDatee>, BaremeLoadError> charger_revalorisations_fp(
    const std::filesystem::path& fichier) {
    std::vector<RevalorisationDatee> out;
    // effet;pensions;source
    const auto lu = parcourir(fichier, 3, [&](const Champs& c) -> std::string {
        const auto effet = parse_date(c[0]);
        const auto pensions = parse_int<Taux::rep>(c[1]);
        if (!effet || !pensions || *pensions <= 0) {
            return "valeur invalide";
        }
        if (!out.empty() && *effet <= out.back().effet) {
            return "dates d'effet non croissantes";
        }
        out.push_back({*effet, Taux{*pensions}});
        return {};
    });
    if (!lu) {
        return std::unexpected(lu.error());
    }
    return out;
}

std::expected<std::vector<RevalorisationReduite>, BaremeLoadError> charger_revalorisation_2020(
    const std::filesystem::path& fichier) {
    std::vector<RevalorisationReduite> out;
    // pension_totale_cents;coefficient;source
    const auto lu = parcourir(fichier, 3, [&](const Champs& c) -> std::string {
        const auto au_dela_de = parse_int<Cents::rep>(c[0]);
        const auto coefficient = parse_int<Taux::rep>(c[1]);
        if (!au_dela_de || !coefficient || *au_dela_de <= 0 || *coefficient <= 0) {
            return "valeur invalide";
        }
        if (!out.empty() && Cents{*au_dela_de} <= out.back().au_dela_de) {
            return "seuils non croissants";
        }
        out.push_back({Cents{*au_dela_de}, Taux{*coefficient}});
        return {};
    });
    if (!lu) {
        return std::unexpected(lu.error());
    }
    return out;
}

/// Calcule les tables qui manquent entre deux tables publiées.
std::vector<TableCoefficientsRg> combler(std::vector<TableCoefficientsRg> publiees,
                                         std::span<const RevalorisationDatee> revalorisations) {
    std::vector<TableCoefficientsRg> out;
    for (std::size_t i = 0; i < publiees.size(); ++i) {
        out.push_back(std::move(publiees[i]));
        const std::chrono::days un{1};
        if (i + 1 < publiees.size() && out.back().effet_fin + un < publiees[i + 1].effet_debut) {
            auto suite = tables_suivantes(out.back(), revalorisations, publiees[i + 1].effet_debut - un);
            std::ranges::move(suite, std::back_inserter(out));
        }
    }
    return out;
}

std::expected<std::vector<MontantDateRg>, BaremeLoadError> charger_montants_dates(
    const std::filesystem::path& fichier) {
    return charger_serie_datee<MontantDateRg, Cents>(fichier);
}

std::expected<std::vector<SeuilsCsgRetraite>, BaremeLoadError> charger_seuils_csg(
    const std::filesystem::path& fichier) {
    std::vector<SeuilsCsgRetraite> out;
    // effet;exoneration;exoneration_demi_part;taux_reduit;taux_reduit_demi_part;source
    const auto lu = parcourir(fichier, 6, [&](const Champs& c) -> std::string {
        const auto effet = parse_date(c[0]);
        const auto exoneration = parse_int<Cents::rep>(c[1]);
        const auto exoneration_demi_part = parse_int<Cents::rep>(c[2]);
        const auto taux_reduit = parse_int<Cents::rep>(c[3]);
        const auto taux_reduit_demi_part = parse_int<Cents::rep>(c[4]);
        if (!effet || !exoneration || !exoneration_demi_part || !taux_reduit || !taux_reduit_demi_part ||
            *exoneration <= 0 || *exoneration_demi_part <= 0 || *taux_reduit < *exoneration ||
            *taux_reduit_demi_part < *exoneration_demi_part) {
            return "valeur invalide";
        }
        if (!out.empty() && *effet <= out.back().effet) {
            return "dates d'effet non croissantes";
        }
        out.push_back({*effet, Cents{*exoneration}, Cents{*exoneration_demi_part}, Cents{*taux_reduit},
                       Cents{*taux_reduit_demi_part}});
        return {};
    });
    if (!lu) {
        return std::unexpected(lu.error());
    }
    return out;
}

/// Série datée de deux montants, le second au moins égal au premier :
/// minimum_contributif.csv (simple, majoré) et aspa.csv (seul, couple).
template <class Ligne>
std::expected<std::vector<Ligne>, BaremeLoadError> charger_deux_montants(const std::filesystem::path& fichier) {
    const auto texte = lire(fichier);
    if (!texte) {
        return std::unexpected(texte.error());
    }
    const auto ls = lignes(fichier, *texte, 4);
    if (!ls) {
        return std::unexpected(ls.error());
    }
    std::vector<Ligne> out;
    for (const csv::Ligne& l : *ls) {
        const auto effet = parse_date(l.champs[0]);
        const auto premier = parse_int<std::int64_t>(l.champs[1]);
        const auto second = parse_int<std::int64_t>(l.champs[2]);
        if (!effet || !premier || !second || *premier <= 0 || *second < *premier || l.champs[3].empty()) {
            return std::unexpected(BaremeLoadError{fichier, l.numero, "valeur invalide"});
        }
        if (!out.empty() && *effet <= out.back().effet) {
            return std::unexpected(BaremeLoadError{fichier, l.numero, "dates d'effet non croissantes"});
        }
        out.push_back(Ligne{*effet, Cents{*premier}, Cents{*second}});
    }
    if (out.empty()) {
        return std::unexpected(BaremeLoadError{fichier, 0, "aucune ligne"});
    }
    return out;
}

}  // namespace

std::optional<Cents> montant_en_vigueur(std::span<const MontantDateRg> serie, Date d) noexcept {
    const auto it = std::ranges::upper_bound(serie, d, {}, &MontantDateRg::effet);
    return it == serie.begin() ? std::nullopt : std::optional<Cents>{std::prev(it)->montant};
}

std::optional<MinimumContributifDate> minimum_en_vigueur(std::span<const MinimumContributifDate> serie,
                                                         Date d) noexcept {
    const auto it = std::ranges::upper_bound(serie, d, {}, &MinimumContributifDate::effet);
    return it == serie.begin() ? std::nullopt : std::optional<MinimumContributifDate>{*std::prev(it)};
}

std::optional<SeuilsCsgRetraite> seuils_csg_en_vigueur(std::span<const SeuilsCsgRetraite> serie, Date d) noexcept {
    const auto it = std::ranges::upper_bound(serie, d, {}, &SeuilsCsgRetraite::effet);
    return it == serie.begin() ? std::nullopt : std::optional<SeuilsCsgRetraite>{*std::prev(it)};
}

std::optional<AspaDatee> aspa_en_vigueur(std::span<const AspaDatee> serie, Date d) noexcept {
    const auto it = std::ranges::upper_bound(serie, d, {}, &AspaDatee::effet);
    return it == serie.begin() ? std::nullopt : std::optional<AspaDatee>{*std::prev(it)};
}

std::optional<ValeurPoint> valeur_point_en_vigueur(std::span<const ValeurPointDatee> serie, Date d) noexcept {
    const auto it = std::ranges::upper_bound(serie, d, {}, &ValeurPointDatee::effet);
    return it == serie.begin() ? std::nullopt : std::optional<ValeurPoint>{std::prev(it)->valeur};
}

const ValeursAnnuellesRg* BaremesRg::valeurs(Year annee) const noexcept {
    const auto it = std::ranges::lower_bound(annuel, annee, {}, &ValeursAnnuellesRg::annee);
    return it != annuel.end() && it->annee == annee ? &*it : nullptr;
}

const TableCoefficientsRg* BaremesRg::table(Date date_effet) const noexcept {
    const auto it = std::ranges::upper_bound(coefficients, date_effet, {}, &TableCoefficientsRg::effet_debut);
    return it != coefficients.begin() && date_effet <= std::prev(it)->effet_fin ? &*std::prev(it) : nullptr;
}

std::vector<TableCoefficientsRg> tables_suivantes(TableCoefficientsRg& derniere,
                                                  std::span<const RevalorisationDatee> revalorisations, Date fin) {
    std::vector<TableCoefficientsRg> out;
    const auto cloturer = [](TableCoefficientsRg& t, Date le) {
        t.effet_fin = le;
        completer(t, derniere_annee_utile(t));
    };
    TableCoefficientsRg* courante = &derniere;
    out.reserve(revalorisations.size());  // `courante` pointe dans `out`
    for (const RevalorisationDatee& r : revalorisations) {
        if (r.effet <= derniere.effet_debut || r.effet > fin) {
            continue;
        }
        cloturer(*courante, r.effet - std::chrono::days{1});
        TableCoefficientsRg t{r.effet, r.effet, courante->premiere_annee, courante->coefficients};
        // Le 1er janvier, les salaires de l'année précédente ; en cours d'année, ceux de l'année
        // aussi : 1,040 pour 2022 au 1er juillet 2022.
        const std::chrono::year_month_day d{r.effet};
        const bool un_janvier = d.month() == std::chrono::January && d.day() == std::chrono::day{1};
        completer(t, un_janvier ? d.year() - std::chrono::years{1} : d.year());
        for (Coefficient& c : t.coefficients) {
            c = Coefficient{static_cast<Coefficient::rep>(std::int64_t{c.value()} * r.coefficient.value() / 100'000)};
        }
        out.push_back(std::move(t));
        courante = &out.back();
    }
    cloturer(*courante, fin);
    return out;
}

std::optional<Coefficient> coefficient(const TableCoefficientsRg& table, Year annee) noexcept {
    const int k = static_cast<int>(annee) - static_cast<int>(table.premiere_annee);
    if (k < 0 || static_cast<std::size_t>(k) >= table.coefficients.size()) {
        return std::nullopt;
    }
    return table.coefficients[static_cast<std::size_t>(k)];
}

std::expected<BaremesRg, BaremeLoadError> charger_baremes_rg(const std::filesystem::path& dossier) {
    auto annuel = charger_annuel(dossier / "pass_smic.csv");
    if (!annuel) {
        return std::unexpected(annuel.error());
    }
    if (const auto avpf = charger_avpf(dossier / "avpf.csv", *annuel); !avpf) {
        return std::unexpected(avpf.error());
    }
    auto coefficients = charger_coefficients(dossier / "coefficients_salaires.csv");
    if (!coefficients) {
        return std::unexpected(coefficients.error());
    }
    auto revalorisations = charger_revalorisations(dossier / "revalorisations.csv");
    if (!revalorisations) {
        return std::unexpected(revalorisations.error());
    }
    auto revalorisations_fp = charger_revalorisations_fp(dossier / "revalorisations_fp.csv");
    if (!revalorisations_fp) {
        return std::unexpected(revalorisations_fp.error());
    }
    auto revalorisation_2020 = charger_revalorisation_2020(dossier / "revalorisation_2020.csv");
    if (!revalorisation_2020) {
        return std::unexpected(revalorisation_2020.error());
    }
    auto majoration_exceptionnelle = charger_montants_dates(dossier / "majoration_exceptionnelle.csv");
    if (!majoration_exceptionnelle) {
        return std::unexpected(majoration_exceptionnelle.error());
    }
    auto minimum = charger_montants_dates(dossier / "reversion_minimum.csv");
    if (!minimum) {
        return std::unexpected(minimum.error());
    }
    auto plafond_majoration = charger_montants_dates(dossier / "reversion_plafond_majoration.csv");
    if (!plafond_majoration) {
        return std::unexpected(plafond_majoration.error());
    }
    auto valeur_achat = charger_serie_datee<ValeurPointDatee, ValeurPoint>(dossier / "agirc_arrco_valeur_achat.csv");
    if (!valeur_achat) {
        return std::unexpected(valeur_achat.error());
    }
    auto valeur_service =
        charger_serie_datee<ValeurPointDatee, ValeurPoint>(dossier / "agirc_arrco_valeur_service.csv");
    if (!valeur_service) {
        return std::unexpected(valeur_service.error());
    }
    auto achat_agirc = charger_serie_datee<ValeurPointDatee, ValeurPoint>(dossier / "agirc_valeur_achat.csv");
    if (!achat_agirc) {
        return std::unexpected(achat_agirc.error());
    }
    auto service_agirc = charger_serie_datee<ValeurPointDatee, ValeurPoint>(dossier / "agirc_valeur_service.csv");
    if (!service_agirc) {
        return std::unexpected(service_agirc.error());
    }
    auto plafond_enfants = charger_montants_dates(dossier / "agirc_arrco_plafond_majoration.csv");
    if (!plafond_enfants) {
        return std::unexpected(plafond_enfants.error());
    }
    auto minimum_contributif = charger_deux_montants<MinimumContributifDate>(dossier / "minimum_contributif.csv");
    if (!minimum_contributif) {
        return std::unexpected(minimum_contributif.error());
    }
    auto plafond_minimum = charger_montants_dates(dossier / "minimum_contributif_plafond.csv");
    if (!plafond_minimum) {
        return std::unexpected(plafond_minimum.error());
    }
    auto aspa = charger_deux_montants<AspaDatee>(dossier / "aspa.csv");
    if (!aspa) {
        return std::unexpected(aspa.error());
    }
    auto fonction_publique = charger_parametres_fp(dossier / "fp_ages_durees.csv");
    if (!fonction_publique) {
        return std::unexpected(fonction_publique.error());
    }
    auto rafp = charger_baremes_rafp(dossier);
    if (!rafp) {
        return std::unexpected(rafp.error());
    }
    auto minimum_garanti = charger_montants_dates(dossier / "minimum_garanti.csv");
    if (!minimum_garanti) {
        return std::unexpected(minimum_garanti.error());
    }
    auto csg = charger_seuils_csg(dossier / "csg_seuils_retraite.csv");
    if (!csg) {
        return std::unexpected(csg.error());
    }
    BaremesRg out{std::move(*annuel),
                  combler(std::move(*coefficients), revalorisations->salaires),
                  std::move(revalorisations->pensions),
                  std::move(*minimum),
                  std::move(*plafond_majoration),
                  std::move(*valeur_achat),
                  std::move(*valeur_service),
                  std::move(*plafond_enfants),
                  std::move(*minimum_contributif),
                  std::move(*plafond_minimum),
                  std::move(*aspa),
                  std::move(*fonction_publique),
                  std::move(*rafp),
                  std::move(*minimum_garanti)};
    out.revalorisation_salaires = std::move(revalorisations->salaires);
    out.revalorisation_pensions_publiques = std::move(*revalorisations_fp);
    out.revalorisation_2020 = std::move(*revalorisation_2020);
    out.majoration_exceptionnelle = std::move(*majoration_exceptionnelle);
    out.agirc_valeur_achat = std::move(*achat_agirc);
    out.agirc_valeur_service = std::move(*service_agirc);
    out.csg_retraite = std::move(*csg);
    return out;
}

std::span<const LigneCarriereLongue> redaction_carriere_longue(std::span<const LigneCarriereLongue> lignes,
                                                               Date effet) noexcept {
    const auto apres = std::ranges::upper_bound(lignes, effet, {}, &LigneCarriereLongue::effet_debut);
    if (apres == lignes.begin()) {
        return {};
    }
    const auto redaction =
        std::ranges::equal_range(lignes, std::prev(apres)->effet_debut, {}, &LigneCarriereLongue::effet_debut);
    return {redaction.begin(), redaction.end()};
}

std::optional<Trimestres> duree_requise_avant_2023(std::span<const DureeRequise> lignes, Date naissance) noexcept {
    const auto it = std::ranges::upper_bound(lignes, naissance, {}, &DureeRequise::ne_a_partir_du);
    return it == lignes.begin() ? std::nullopt : std::optional{std::prev(it)->duree};
}

Taux RevalorisationAnnuelle::produit(Date apres) const noexcept {
    constexpr std::int64_t kUn = 100'000;
    std::int64_t r = kUn;
    for (const RevalorisationDatee& x : periode_) {
        if (x.effet > apres) {
            r = r == kUn ? x.coefficient.value() : (r * x.coefficient.value() + kUn / 2) / kUn;
        }
    }
    return Taux{static_cast<Taux::rep>(r)};
}

Taux RevalorisationAnnuelle::pour(Date effet, Cents pension_totale) const noexcept {
    const auto revalorisee = [&](const RevalorisationDatee& x) { return x.effet > effet; };
    if (reduites_.empty() || std::ranges::none_of(periode_, revalorisee)) {
        return pour(effet);
    }
    const auto suivante = std::ranges::lower_bound(reduites_, pension_totale, {}, &RevalorisationReduite::au_dela_de);
    return suivante == reduites_.begin() ? pour(effet) : std::prev(suivante)->coefficient;
}

std::optional<RevalorisationAnnuelle> BaremesRg::revalorisation(Year annee, SerieRevalorisation serie) const noexcept {
    const std::vector<RevalorisationDatee>& toutes =
        serie == SerieRevalorisation::RegimeGeneral ? revalorisation_pensions : revalorisation_pensions_publiques;
    const auto annee_de = [](const RevalorisationDatee& r) { return std::chrono::year_month_day{r.effet}.year(); };
    if (toutes.empty() || annee < annee_de(toutes.front()) ||
        annee > annee_de(toutes.back())) {
        return std::nullopt;
    }
    const auto un_janvier = [](Year y) { return Date{std::chrono::sys_days{y / std::chrono::January / 1}}; };
    const Date precedent = un_janvier(annee - std::chrono::years{1});
    const auto debut = std::ranges::upper_bound(toutes, precedent, {}, &RevalorisationDatee::effet);
    const auto fin = std::ranges::upper_bound(toutes, un_janvier(annee), {}, &RevalorisationDatee::effet);
    return RevalorisationAnnuelle{std::span<const RevalorisationDatee>{debut, fin}, precedent,
                                  annee == kRevalorisationSelonTotal ? std::span{revalorisation_2020}
                                                                     : std::span<const RevalorisationReduite>{}};
}

}  // namespace microsim::legislation
