// Suppressions TSan, compilées dans le binaire de test (preset tsan seulement).
//
// Avec Clang, libomp et Archer, TSan voit la synchronisation d'OpenMP, mais
// signale encore deux courses internes au runtime : pthread_mutex_init dans un
// thread de l'équipe, puis pthread_mutex_lock dans un autre, sur un verrou que
// libomp alloue au démarrage des threads. Aucune trame de notre code n'y figure.
// « called_from_lib » ignore seulement les intercepteurs appelés depuis
// libomp : une course dans notre code reste détectée (vérifié à la tâche 2
// avec une course volontaire, voir docs/plan-J1.md).

extern "C" {

// Symbole lu par le runtime TSan au démarrage ; nom imposé par TSan.
const char* __tsan_default_suppressions();
const char* __tsan_default_suppressions() { return "called_from_lib:libomp.so.5\n"; }

}  // extern "C"
