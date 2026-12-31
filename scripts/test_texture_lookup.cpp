// Synthetic checks for the bounded HD draw cache and conservative VRAM filter.
// Include the implementation to compare private cache order without exposing a
// new public API. No disc, dump, display or graphics driver is required.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <random>
// GCC warns about internal types in classes included as source. The fixture
// owns the entire translation unit, so no such class crosses a module boundary.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsubobject-linkage"
#endif
#include "../psxrecomp/runtime/src/duckstation_texture_pack.cpp"
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

namespace {
bool same(const MatchCache& c, const HdTextureDrawQuery& q, int st) {
    const auto& a = c.query;
    return a.vram == q.vram && a.page_x == q.page_x && a.page_y == q.page_y &&
           a.clut_x == q.clut_x && a.clut_y == q.clut_y && a.depth == q.depth &&
           a.u_first == q.u_first && a.u_last == q.u_last &&
           a.v_first == q.v_first && a.v_last == q.v_last && c.st == (st != 0);
}

void check_fifo() {
    std::mt19937 rng(137);
    uint16_t backing[3]{};
    std::array<HdTextureDrawQuery,720> queries{};
    for (auto& q : queries) {
        q.page_x = (rng()%12)*64;
        q.page_y = (rng()%2)*256;
        q.depth = rng()%3;
        q.clut_x = (rng()%64)*16;
        q.clut_y = rng()%512;
        q.u_first = rng()%128;
        q.u_last = q.u_first+17;
        q.v_first = rng()%128;
        q.v_last = q.v_first+3;
        q.vram = &backing[rng()%3];
    }
    // Force colliding keys differing only by the VRAM pointer.
    queries[0].vram = &backing[0];
    queries[1] = queries[0];
    queries[1].vram = &backing[1];
    MatchTable table;
    std::deque<MatchCache> naive;
    for (int i=0; i<50000; ++i) {
        const auto& q = queries[i < 720 ? i : rng()%queries.size()];
        const int st = i < 720 ? 0 : rng()%4;
        const auto* hit = table.find(q,st);
        auto expected = std::find_if(naive.begin(),naive.end(),[&](const auto& c){ return same(c,q,st); });
        assert(bool(hit) == (expected != naive.end()));
        if (hit) {
            assert(hit->status == expected->status);
            assert(hit->results[0].entry_id == expected->results[0].entry_id);
        } else {
            DuckTextureMatch result{};
            result.entry_id = i+1;
            MatchCache next{q,st!=0,i,{result}};
            if (naive.size() == 256) naive.pop_front();
            naive.push_back(next);
            assert(table.insert(std::move(next)).status == i);
        }
        if (i>0 && i%407 == 0) {
            auto drop = [&](const auto& c){ return c.query.page_x == q.page_x; };
            table.erase_if(drop);
            naive.erase(std::remove_if(naive.begin(),naive.end(),drop),naive.end());
        }
        if (i>0 && i%3923 == 0) {
            table.clear();
            naive.clear();
        }
        if (i%67 == 0 || i == 1) {
            assert(size_t(table.end()-table.begin()) == naive.size());
            for (const auto& c : naive) {
                const auto* found = table.find(c.query,c.st);
                assert(found && found->status == c.status);
            }
        }
    }
}

void check_tiles() {
    TrackedTiles tiles;
    std::mt19937 rng(3636);
    auto rect = [&]() {
        unsigned x = rng()%1024, y = rng()%512;
        return Rect{x,y,1+unsigned(rng()%(1024-x)),1+unsigned(rng()%(512-y))};
    };
    for (unsigned i=0; i<100000; ++i) {
        const auto a=rect(), b=rect();
        tiles.rows.fill(0);
        tiles.add(a);
        assert(tiles.touches(a));
        if (intersects(a,b)) assert(tiles.touches(b));
        assert(!tiles.touches({a.x,a.y,0,a.h}));
    }
    tiles.rows.fill(0);
    tiles.add({1023,511,1,1});
    assert(!tiles.touches({0,0,992,512}));
    assert(!tiles.touches({0,0,1024,480}));
    assert(tiles.touches({992,480,1,1}));
    assert(tiles.touches({0,0,1024,512}));
}

void check_tracking() {
    std::vector<uint16_t> data(kWords,0x323);
    DuckTexturePack pack;
    pack.config.max_vram_write_splits=4;
    auto write = [&](Rect r,bool hit) {
        auto before = pack.revision;
        duck_texture_pack_invalidate(&pack,r.x,r.y,r.w,r.h);
        assert(pack.revision == before+unsigned(hit));
    };
    write({1,1,5,6},false); // Prime an empty mask before any additions.
    assert(duck_texture_pack_track_upload(&pack,0,0,16,32,data.data(),data.size()));
    write({16,0,4,4},false); // Same tile, disjoint rectangles.
    write({1021,510,4,3},true); // Wrap both axes into (0,0).
    write({0,0,1,1},false);
    write({15,31,1,1},true);
    duck_texture_pack_reset_tracking(&pack);
    write({2,2,1,1},false);

    HdTextureDrawQuery q{};
    q.vram = data.data(); q.vram_word_count = data.size();
    q.page_x = 960; q.page_y = 256;
    q.clut_x = 16; q.clut_y = 43;
    auto miss = [&]() {
        size_t count = 1;
        assert(duck_texture_pack_match_parts(&pack,&q,0,nullptr,0,&count) == HD_TEXTURE_LOOKUP_NONE);
        assert(count == 0);
    };
    miss();
    write({0,43,16,1},false);
    write({31,43,1,1},true); // CLUT changes must invalidate cached misses.
    miss();
    write({1023,511,1,1},true); // Last word of the texture page.
    q.depth=1; q.page_x=0; q.page_y=0; q.clut_x=1008; q.clut_y=511;
    miss();
    write({1023,511,1,1},true); // Clipped 8-bit CLUT.
    write({700,260,3,2},false);
    cache_new_rect(pack,q,{700,260,3,2});
    write({702,261,1,1},true); // Direct hash without an upload.
    DuckTexturePack other;
    assert(duck_texture_pack_track_upload(&other,640,320,16,8,data.data(),data.size()));
    assert(duck_texture_pack_copy_tracking(&pack,&other));
    write({1023,4,1,1},false);
    write({655,327,1,1},true);
}
} // namespace

int main() {
    check_fifo();
    check_tiles();
    check_tracking();
    std::puts("PASS: indexed FIFO, tile coverage, wrapped writes, CLUTs, hashes and copies");
}
