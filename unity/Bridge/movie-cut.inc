// A 30 Hz presentation omits alternate scanouts, including at a movie
// boundary. Hide fields 0 and 1 as at 60 Hz. Only expose field 2 when
// the normal cap actually omitted field 1 in this same opening stream.
struct AcMovieCut {
    uint64_t first=0;
    unsigned sector=0;
    unsigned skipped=0;

    void omit(uint64_t field, unsigned current) {
        skipped=sector && current>=sector && current-sector<=24u &&
                field>first && field-first==1u ? current : 0u;
    }

    bool reveal(int pending, uint64_t field, unsigned current) {
        const bool ready=pending==1 && skipped && sector &&
                         current>=skipped && current-sector<=24u &&
                         field>first && field-first==2u;
        sector=pending==2 ? current : 0u;
        first=field;
        skipped=0;
        return ready;
    }
};
