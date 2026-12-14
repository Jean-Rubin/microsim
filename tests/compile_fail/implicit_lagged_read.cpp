// Doit échouer : EarningsNoLag lit toy::Alive (Reads) à l'étape Transitions, alors
// que son producteur, Mortality, tourne à l'étape DatedEvents. Sans
// MICROSIM_EXPECT_FAILURE (témoin), la lecture est déclarée ReadsLagged et le
// fichier compile.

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

using S = Schedule<ToyInitial, Step<Stage::Transitions, Aging, EarningsNoLag>, Step<Stage::DatedEvents, Mortality>>;

[[maybe_unused]] const Scheduler<S, Store> scheduler{};

}  // namespace microsim::toy
