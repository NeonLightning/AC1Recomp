// A 24-bit display with an active decoder has no subpixel vertex data.
// Only drop plain geometry history. Leave speculative passes, source
// tracking, culling and CPU precision to their respective owners.
extern "C" int ac_opening_precision(int movie) {
    if (s_suppress || ck_in_pass()) return s_opening_only;
    int next=movie && s_enabled && !s_source_tracking && !s_cpu_mode &&
             !s_culling && !s_preserve_projection && !s_projection_tracking;
    if (s_opening_only != next) {
        // Invalidation is generation-based. A word reused during a movie
        // must never inherit a depth, projection or token from before it.
        pgxp_invalidate_all();
        s_opening_only=next;
        recompute_active();
    }
    return s_opening_only;
}
