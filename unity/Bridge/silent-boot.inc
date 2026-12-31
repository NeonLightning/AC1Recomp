// Only compress repeated zero PCM before the first normal-rate field.
// Never mutate guest SPU time or the bridge configuration. The producer
// inspects samples before a fade or volume change could mask a real sound.
struct AcSilentBoot {
    bool finished=false;
    uint64_t observed=0, redundant=0;
    bool inspect(const int16_t *pcm,int frames,bool boot) {
        if (finished) return false;
        if (!boot || !pcm || frames<=0) {
            finished=true;
            return false;
        }
        for (int i=0;i<frames;++i) {
            if (pcm[i*2] || pcm[i*2+1]) {
                finished=true;
                return false;
            }
        }
        return true;
    }
    // Called under the SDL device lock, immediately before rab_push.
    bool filled(const rab_bridge& queue,int frames) {
        if (finished || frames<=0 || queue.cfg.channels!=2 ||
            !(queue.cfg.target_ms>0) || queue.stats.pushed_frames!=observed) {
            finished=true;
            return false;
        }
        // The callback can consume a block between two pushes.
        if (rab_fill_ms(&queue)>=queue.cfg.target_ms) {
            redundant+=(uint64_t)frames;
            return true;
        }
        observed+=(uint64_t)frames;
        return false;
    }
};
