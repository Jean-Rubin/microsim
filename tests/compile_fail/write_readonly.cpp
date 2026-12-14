// Doit échouer : le module écrit toy::Age, qu'il a déclarée en lecture seule.
// Sans MICROSIM_EXPECT_FAILURE (témoin), il déclare Writes<Age> et le fichier compile.

#include "engine/toy_modules.hpp"

namespace microsim::toy {

struct SneakyAging {
#ifdef MICROSIM_EXPECT_FAILURE
    using access = Access<Reads<Age>>;
#else
    using access = Access<Writes<Age>>;
#endif
    void run(ToyView<access> v, const YearContext&) const noexcept {
        for (auto& age : v.write<Age>()) {
            age += Years{1};
        }
    }
};

using S = Schedule<ToyInitial, Step<Stage::Transitions, SneakyAging>>;

[[maybe_unused]] const Scheduler<S, Store> scheduler{};

}  // namespace microsim::toy
