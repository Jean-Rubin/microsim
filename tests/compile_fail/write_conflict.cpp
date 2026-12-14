// Doit échouer : deux modules d'une même étape écrivent toy::Age.
// Sans MICROSIM_EXPECT_FAILURE (témoin), Rejuvenation est dans une autre étape et
// le fichier compile : l'échec vient bien de la ligne visée.

#include "engine/toy_modules.hpp"

namespace microsim::toy {

struct Rejuvenation {
    using access = Access<Writes<Age>>;
    void run(ToyView<access>, const YearContext&) const noexcept {}
};

#ifdef MICROSIM_EXPECT_FAILURE
using S = Schedule<ToyInitial, Step<Stage::Transitions, Aging, Rejuvenation>>;
#else
using S = Schedule<ToyInitial, Step<Stage::Transitions, Aging>, Step<Stage::Alignment, Rejuvenation>>;
#endif

[[maybe_unused]] const Scheduler<S, Store> scheduler{};

}  // namespace microsim::toy
