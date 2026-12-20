# Copie corrigée de dates_calc.c, runtime C de Catala 1.3.2 (correctif toujours
# appliqué ; trouvé par le test différentiel du backend natif, tâche 12 bis,
# docs/mesures-catala-J1.md § 4).
#
# Lancé en mode script (cmake -P) à la compilation, après `clerk build` :
#   -DIN=<dates_calc.c livré par Clerk>  -DOUT=<copie corrigée>
#
# Défaut : dc_add_months calcule l'année et le mois d'arrivée par
#   month % 12 + 12 et month / 12 - 1 quand month < 0,
# faux quand month est un multiple négatif de 12 : −24 donne le mois 13 de
# l'année −3 au lieu du mois 1 de l'année −2. La date affichée, une fois
# normalisée, est juste ; les comparaisons, faites champ par champ, sont
# fausses (2009-13-30 < 2010-01-01). Exemple : né le 30 juin 1950, âge de
# 62 ans, décalage de −29 mois ; le droit paraît ouvert dès janvier 2010 alors
# que l'âge n'est atteint que le 30. L'interpréteur (dates_calc.ml,
# add_months_to_first_of_month_date) est juste : le correctif aligne le C sur
# la sémantique de référence de Catala. À signaler en amont.
#
# Même règle que catala_runtime_patch.cmake : le motif doit se trouver
# exactement une fois, sinon la construction échoue.

file(READ "${IN}" _src)

set(_pattern "  ret->month = (month >= 0 ? month % 12 : month % 12 + 12) + 1;
  ret->year = d->year + (month >= 0 ? month / 12 : month / 12 - 1);
")
set(_fix "  /* microsim : division par défaut, juste aussi pour les multiples
     négatifs de 12 (cmake/catala_dates_patch.cmake). */
  ret->month = (month % 12 + 12) % 12 + 1;
  ret->year = d->year + (month - (month % 12 + 12) % 12) / 12;
")

string(FIND "${_src}" "${_pattern}" _first)
string(FIND "${_src}" "${_pattern}" _last REVERSE)
if(_first EQUAL -1 OR NOT _first EQUAL _last)
  message(FATAL_ERROR "catala_dates_patch : motif de dc_add_months introuvable ou multiple (version de Catala ?)")
endif()
string(REPLACE "${_pattern}" "${_fix}" _src "${_src}")
file(WRITE "${OUT}" "${_src}")
