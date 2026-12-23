// Doit échouer : une seule des deux variantes de l'emplacement est fautive.
// EarningsNoLag lit toy::Alive (Reads) avant Mortality, son producteur ; Earnings, la
// première variante, est correcte. Sans MICROSIM_EXPECT_FAILURE (témoin), la seconde
// variante déclare ReadsLagged et le fichier compile.

#include "engine/toy_modules.hpp"

namespace microsim::toy {

struct EarningsNoLag {
#ifdef MICROSIM_EXPECT_FAILURE
    using access = Access<Reads<Alive>, Writes<Income>>;
#else
    using access = Access<ReadsLagged<Alive>, Writes<Income>>;
#endif
    void run(ToyView<access>, const YearContext&) const noexcept {}
};

using S = Schedule<ToyInitial, Step<Stage::Transitions, Aging, OneOf<Earnings, EarningsNoLag>>,
                   Step<Stage::DatedEvents, Mortality>>;

[[maybe_unused]] const Scheduler<S, Store> scheduler{};

}  // namespace microsim::toy
