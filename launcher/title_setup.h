#pragma once

// Borrowed for one first-run window. The model publishes status only on the
// UI thread. It must outlive the worker, including the chained rebuild.
typedef struct AcTitleSetup {
    void* model;
    const char* initial;
    void (*poll)(struct AcTitleSetup* setup);
    const char* status;
    const char* error;
    float fraction;
    int busy;
    int ready;
} AcTitleSetup;

#ifdef __cplusplus
extern "C" {
#endif
void ac_title_run_setup(AcTitleSetup* setup);
#ifdef __cplusplus
}
#endif
