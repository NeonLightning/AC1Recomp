"""Check title-specific offline imports with the actual Windows and Linux header adapters."""
import os
import shutil
import subprocess
import tempfile
from pathlib import Path

from prepare import patch

ROOT = Path(__file__).resolve().parents[1]
RUNTIME = ROOT / 'psxrecomp/runtime'
DRIVER = r"""
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "unity_compat.h"

static const uint32_t title[] = {0x80011e6cu, 0x80011e94u, 0x80011d84u};
static const uint32_t linux_id[] = {0xceb7a4dau, 0xb79a1726u, 0x81739d13u};
static const uint32_t win_id[] = {0xc2905d0bu, 0x53e540a1u, 0x53e540a1u};
static const uint32_t linux_model[] = {0x01fd9acdu, 0x9e7fbbcau, 0xa887647au};
static const uint32_t win_model[] = {0x41c1fd7bu, 0xb6b393b8u, 0xb6b393b8u};
static const uint32_t original_emitter = 0x6fd56f02u;
static const uint32_t preload_emitter = 0xb6d419d7u;
static uint32_t emitter = 0x6fd56f02u;

static void verify(unsigned i, uint32_t *input, unsigned receiver, int expected) {
    unsigned char saved[40], scratch[40];
    PstW writer;
    pst_w_init(&writer, saved, sizeof saved);
    for (int j = 0; j < 10; ++j) assert(pst_w_u32(&writer, input[j]));
    memcpy(scratch, saved, sizeof scratch);
    int result = ac_prepare_legacy_slot(scratch, sizeof scratch, title[i], emitter, receiver);
    assert(result == expected);
    if (!expected) {
        assert(memcmp(saved, scratch, sizeof saved) == 0);
        return;
    }
    PstR reader;
    pst_r_init(&reader, scratch, sizeof scratch);
    for (int j = 0; j < 10; ++j) {
        uint32_t value;
        assert(pst_r_u32(&reader, &value));
        assert(value == (j == 4 ? emitter : j == 5 ? (uint32_t)PSX_OVERLAY_ABI_TAG :
                         j == 8 ? receiver : input[j]));
    }
    assert(!ac_prepare_legacy_slot(scratch, sizeof scratch, title[i], emitter, receiver));
    assert(!ac_prepare_legacy_slot(saved, 35, title[i], emitter, receiver));
    assert(!ac_prepare_legacy_slot(saved, sizeof saved, title[i], emitter ^ 1, receiver));
    assert(!ac_prepare_legacy_slot(saved, sizeof saved, title[i], emitter, receiver ^ 1));
}

int main(void) {
    for (unsigned i = 0; i < 3; ++i) {
        const uint32_t local = WINDOWS_READER ? win_id[i] : linux_id[i];
        uint32_t data[10] = {BOOT_STATE_MAGIC, 11, 0xc4daeb88u, title[i], 0x4933800eu,
                             39, 18, 19, 0xdbf49387u, 0x11223344};
        const uint32_t model = WINDOWS_READER ? win_model[i] : linux_model[i];
        const uint32_t peer = WINDOWS_READER ? linux_model[i] : win_model[i];
        verify(i, data, local, 1); /* Oldest original slot. */
        verify(i, data, model, 1);
        data[4] = 0xb493b3fau;
        data[8] = 0xbb2d7effu;
        verify(i, data, local, 1); /* AC1Recomp 0.2.18. */
        verify(i, data, model, 1);
        data[4] = emitter;
        data[8] = local;
        verify(i, data, model, 0); /* Current-emitter model imports require PGXP. */
        data[8] = peer;
        verify(i, data, model, 0);
        data[5] = 0x20027u;
        const int pgxp = PSX_OVERLAY_ABI_TAG == 0x20027u;
        verify(i, data, model, pgxp);
        for (unsigned j = 0; j < 9; ++j) {
            data[j] ^= 1u;
            verify(i, data, model, 0);
            data[j] ^= 1u;
        }
        data[8] = linux_id[i];
        verify(i, data, model, pgxp);
        data[2] ^= 1u;
        verify(i, data, model, 0);
        data[2] ^= 1u;
        data[8] = win_id[i];
        verify(i, data, model, pgxp);
        /* Cross the compiler boundary only with the reviewed, title-bound
         * guest layout and either matching or reviewed peer player. */
        emitter = preload_emitter;
        data[4] = original_emitter;
        const uint32_t migrated[] = {model, peer, linux_id[i], win_id[i]};
        for (unsigned k = 0; k < sizeof(migrated) / sizeof(migrated[0]); ++k) {
            data[8] = migrated[k];
            verify(i, data, model, pgxp);
            for (unsigned j = 0; j < 9; ++j) {
                data[j] ^= 1u;
                verify(i, data, model, 0);
                data[j] ^= 1u;
            }
            data[5] = 39u;
            verify(i, data, model, 0);
            data[5] = 0x20027u;
        }
        data[8] = 0x97d77087u;
        verify(i, data, model, 0);
        data[4] = preload_emitter;
        data[8] = peer;
        verify(i, data, model, pgxp);
        emitter = original_emitter;
        verify(i, data, model, 0); /* No implicit downgrade. */
        data[4] = original_emitter;
        data[8] = model;
        verify(i, data, local, 0); /* No downgrade to old builds. */
        verify(i, data, model, 0); /* Already native. */
        data[8] = 0x1c13d851u; /* Windows setup host. */
        verify(i, data, model, 0);
        data[8] = 0x0d77067eu;
        verify(i, data, model, 0);
        for (unsigned j = 0; j < 3; ++j) {
            if (j == i) continue;
            data[8] = linux_model[j];
            verify(i, data, model, 0);
            data[8] = linux_id[j];
            verify(i, data, model, 0);
        }
        data[4] = emitter;
        data[5] = 0x20027u;
        data[8] = linux_id[i];
        verify(i, data, win_id[i], WINDOWS_READER && PSX_OVERLAY_ABI_TAG == 0x20027u);
        if (!WINDOWS_READER) {
            data[8] = win_id[i];
            verify(i, data, linux_id[i], PSX_OVERLAY_ABI_TAG == 0x20027u);
            continue;
        }
        for (unsigned j = 0; j < 9; ++j) {
            data[j] ^= 1u;
            verify(i, data, local, 0);
            data[j] ^= 1u;
        }
        for (unsigned j = 0; j < 3; ++j) {
            if (j == i) continue;
            data[8] = linux_id[j];
            verify(i, data, local, 0);
        }
        data[8] = linux_id[i];
        data[5] = 39;
        verify(i, data, local, 0);
        data[5] = 0x20027u;
        data[1] = 12;
        verify(i, data, local, 0);
    }
    return 0;
}
"""


def main():
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        (work / 'check.c').write_text(DRIVER)
        for windows in (False, True):
            src = work / 'savestate.c'
            shutil.copyfile(RUNTIME / 'src/savestate.c', src)
            patch(ROOT, src, windows=windows)
            for flavor in (0, 2):
                subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-Wall', '-Wextra',
                                '-Werror', '-I', RUNTIME / 'include',
                                f'-DPSX_OVERLAY_FLAVOR={flavor}', f'-DWINDOWS_READER={int(windows)}',
                                work / 'check.c', '-o', work / 'check'], check=True)
                subprocess.run([work / 'check'], check=True)
                print('Passed', 'Windows' if windows else 'Linux', 'overlay flavor', flavor)


if __name__ == '__main__':
    main()
