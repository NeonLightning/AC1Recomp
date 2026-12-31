// Synthetic mounted-view selection and route checks. No game media required.
#include "../psxrecomp/runtime/src/ac_preload_moa.hpp"
#include <cassert>
#include <cstring>

using namespace AcPreload::Combat;
using namespace AcPreload::Combat::Master;

static void checkView(const Disc& view, unsigned backing, bool live) {
    auto accepts = [&](const Disc& candidate) {
        return candidate.sectors == view.sectors &&
               std::memcmp(view.digest, candidate.digest, 32) == 0 &&
               view.tableSector == candidate.tableSector &&
               std::memcmp(view.tableHash, candidate.tableHash, 32) == 0;
    };
    assert(identify(backing, live, accepts) == &view);
    assert(!identify(backing, live, [](const Disc&) { return false; }));
    assert(!identify(backing + 1, live, accepts));
    assert(!identify(Disc1Undub::disc.sectors, true, accepts));
    if (view.sectors == Disc1Undub::disc.sectors)
        assert(!identify(Disc1Stock::disc.sectors, false, accepts));
    else
        assert(!identify(Disc1Undub::disc.sectors, false, accepts));

    assert(view.routeCount == (view.revision == moa1 ? 33u : 13u));
    bool covered[33] = {};
    for (unsigned i = 0; i < view.routeCount; ++i) {
        const auto& route = view.routes[i];
        assert(route.request < 33 && !covered[route.request]);
        assert(view.revision == moa1 || route.request == 0 || route.request >= 21);
        covered[route.request] = true;
        Gate gate;
        for (unsigned j = 0; j < route.trigger.count; ++j) {
            const auto& part = view.spans[route.trigger.start + j];
            for (unsigned k = 0; k < part.length; ++k) {
                const auto sector = part.start + k;
                const bool last = j + 1 == route.trigger.count && k + 1 == part.length;
                assert(gate.observe(view, sector) == (last ? &route : nullptr));
                assert(!gate.observe(view, sector)); // repeated physical read
                if (last) assert(sector == view.spans[route.reads.start].start);
            }
        }
    }
}

int main() {
    for (auto* base : {&Disc1Stock::disc, &Disc2Stock::disc})
        checkView(*base, base->sectors, false);
    for (auto* patch : {&Disc1Undub::disc, &Disc2Undub::disc}) {
        checkView(*patch, Disc1Stock::disc.sectors, true);
        checkView(*patch, patch->sectors, false);
    }
}
