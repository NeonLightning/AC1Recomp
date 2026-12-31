    // Unpaced BIOS work can leave the wall pacer several fields overdue.
    // Start the normal presentation clock once on the clean startup edge.
    // Do not let boot debt drive a catch-up burst into the full audio ring.
    static bool ac_boot_was_fast=false;
    const bool ac_boot_fast=psx_bios_hle_boot_turbo_active();
    if (ac_boot_was_fast && !ac_boot_fast && !turbo_loads_active &&
        quiet && ac_io && !manual_turbo_requested && !fmv_skip_active &&
        !psx_audio_sync_enabled() && !psx_selfcheck_input_locked() &&
        !psx_start_consumer_enabled() &&
        (ac_preload_revision==10 || ac_preload_revision==11 ||
         AcPreload::Combat::mapped(ac_preload_revision)))
        s_frame_pacer=FramePacer{0};
    ac_boot_was_fast=ac_boot_fast;
