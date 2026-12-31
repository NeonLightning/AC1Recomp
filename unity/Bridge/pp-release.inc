// Emulation thread only. After manual fast-forward the mixer refills while
// the wall pacer can still owe several fields. A burst of catch-up frames
// can then overrun the refilled ring. Reduce only the part of that debt the
// ring cannot fit. Leave guest time, mixer state and playback rate alone.
struct AcAudioRelease {
    uint64_t last = 0, epoch = 0, armedAt = 0, clockRate = 0;
    bool manual = false;
    unsigned left = 0;

    bool tracking() const { return manual || left != 0; }

    uint64_t step(uint64_t frame, uint64_t session, bool fast, bool previousSink,
                  bool normal, bool primed, uint64_t now, uint64_t due,
                  uint64_t hz, double period, double fill, double target, double capacity) {
        const bool continuous = last && frame && frame == last + 1 && session == epoch;
        const bool fromManual = manual && continuous;
        last = frame;
        epoch = session;
        manual = fast;
        if (!continuous || fast || !normal) {
            left = 0;
            return due;
        }
        // Called before the pump. Require both a manual request on the
        // preceding frame and confirmation that its output was discarded.
        if (previousSink) {
            left = fromManual && hz ? 30 : 0;
            armedAt = now;
            clockRate = hz;
            return due;
        }
        if (!left) return due;
        --left;
        // Cancel on discontinuity, a shallow ring or half a second of
        // elapsed time. All buffer measurements and the period are in ms.
        if (!due || !hz || hz != clockRate || now < armedAt || now - armedAt >= hz / 2 ||
            !(period >= 10 && period <= 24 && target > 0 &&
              capacity >= target + 3 * period && capacity <= 1000 &&
              fill >= 0 && fill <= capacity + 1)) {
            left = 0;
            return due;
        }
        if (due >= now) {
            left = 0;
            return due;
        }
        const double behind = 1000.0 * (now - due) / hz;
        // The normal pacer already reanchors after twelve late periods.
        if (behind < 2 * period || behind >= 12 * period) {
            left = 0;
            return due;
        }
        if (!primed || fill < target) return due;
        // Leave space for the next field and callback jitter.
        const double room = capacity - fill - 3 * period;
        if (behind <= room) return due;
        if (room <= 0) {
            left = 0;
            return now;
        }
        const uint64_t keep = uint64_t(room * .001 * hz);
        return keep < now - due ? now - keep : due;
    }
};
