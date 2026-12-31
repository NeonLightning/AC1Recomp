// Offline synthetic opening cuts. No guest files or renderer required.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include "../unity/Bridge/movie-cut.inc"

int main() {
    unsigned cases=0;
    for (uint64_t frame : {0ULL,2ULL,15000ULL,0xfffffff0ULL,0x100000000ULL}) {
        for (unsigned a : {0u,100u}) for (unsigned b=0;b<=130;++b)
            for (unsigned c=0;c<=130;++c) for (unsigned n=0;n<5;++n) {
                AcMovieCut cut;
                assert(!cut.reveal(2,frame,a));
                if (n) cut.omit(frame+n,b);
                bool expected=a==100 && b>=100 && b<=124 && c>=b && c<=124 && n==1;
                assert(cut.reveal(1,frame+2,c)==expected);
                assert(!cut.reveal(1,frame+2,c));
                ++cases;
            }
        AcMovieCut cut;
        assert(!cut.reveal(2,frame,200));
        assert(!cut.reveal(1,frame+1,201)); // actual 60 Hz
        assert(!cut.reveal(2,frame,200));
        cut.omit(frame+1,202);
        assert(!cut.reveal(2,frame+2,204)); // new cut
        cut.omit(frame+3,205);
        assert(!cut.reveal(1,frame+5,206)); // delayed or restored
        assert(!cut.reveal(2,frame,200));
        cut.omit(frame+1,202);
        assert(!cut.reveal(1,frame,204)); // time went backwards
    }
    std::printf("%u movie boundaries verified\n",cases);
}
