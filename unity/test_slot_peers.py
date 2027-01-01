"""Check title-specific offline imports with the actual Windows and Linux header adapters."""
import argparse
import hashlib
import importlib.util
import json
import os
import shutil
import subprocess
import tempfile
from pathlib import Path
from unittest.mock import patch as override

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
static const uint32_t linux_radar[] = {0x9680ea78u, 0xac71c09fu, 0x30a9da72u};
static const uint32_t win_radar[] = {0xc07b7434u, 0x9c766b22u, 0x9c766b22u};
static const uint32_t linux_meters[] = {0x67d74acau, 0x46eae1fcu, 0xea18db79u};
static const uint32_t win_meters[] = {0x581bbfe1u, 0xeb48e17au, 0xeb48e17au};
static const uint32_t linux_edges[] = {0x2eed113fu, 0x8ffbea9du, 0x210dba0du};
static const uint32_t win_edges[] = {0x83eaaab9u, 0xe500a549u, 0xe500a549u};
static const uint32_t linux_margin[] = {0xc2248196u, 0xe7a0ca91u, 0xf5bee3dfu};
static const uint32_t win_margin[] = {0xb746ad35u, 0x0a2a1c64u, 0x0a2a1c64u};
static const uint32_t linux_energy[] = {0xc4232d49u, 0xbc8c1ea7u, 0xf832164au};
static const uint32_t win_energy[] = {0xa9d4eb6fu, 0xc2f8033cu, 0xc2f8033cu};
static const uint32_t linux_submission[] = {0xcc1bb563u, 0x23055889u, 0xc11df0dau};
static const uint32_t win_submission[] = {0xa7701953u, 0xdd0c27f4u, 0xdd0c27f4u};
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
        /* Accept earlier boundary and energy-meter builds in release order.
         * Keep title, PGXP, emitter, platform and header checks intact. */
        const uint32_t edges = WINDOWS_READER ? win_edges[i] : linux_edges[i];
        const uint32_t margin = WINDOWS_READER ? win_margin[i] : linux_margin[i];
        const uint32_t energy = WINDOWS_READER ? win_energy[i] : linux_energy[i];
        const uint32_t submission = WINDOWS_READER ? win_submission[i] : linux_submission[i];
        const uint32_t targets[] = {edges, margin, energy, submission};
        const uint32_t peers[] = {WINDOWS_READER ? linux_edges[i] : win_edges[i],
                                  WINDOWS_READER ? linux_margin[i] : win_margin[i],
                                  WINDOWS_READER ? linux_energy[i] : win_energy[i],
                                  WINDOWS_READER ? linux_submission[i] : win_submission[i]};
        for (unsigned build = 0; build < sizeof targets / sizeof targets[0]; ++build) {
            const uint32_t target = targets[build];
            const uint32_t other = peers[build];
            const uint32_t prior[] = {linux_id[i], win_id[i], model, peer,
                linux_radar[i], win_radar[i], linux_meters[i], win_meters[i],
                other, linux_edges[i], win_edges[i], linux_margin[i], win_margin[i],
                linux_energy[i], win_energy[i]};
            const unsigned newer = sizeof targets / sizeof targets[0] - 1 - build;
            const unsigned count = sizeof prior / sizeof prior[0] - 2 * newer;
            for (unsigned k = 0; k < count; ++k) {
                data[8] = prior[k];
                data[4] = original_emitter;
                verify(i, data, target, pgxp && k < 4);
                data[4] = preload_emitter;
                verify(i, data, target, pgxp);
                for (unsigned j = 0; j < 9; ++j) {
                    data[j] ^= 1u;
                    verify(i, data, target, 0);
                    data[j] ^= 1u;
                }
            }
            for (unsigned j = 0; j < 3; ++j) {
                if (j == i) continue;
                data[8] = linux_edges[j];
                verify(i, data, target, 0);
                data[8] = linux_margin[j];
                verify(i, data, target, 0);
                data[8] = linux_submission[j];
                verify(i, data, target, 0);
                data[8] = linux_energy[j];
                verify(i, data, target, 0);
                /* PP and MoA share a Windows digest. A valid slot for the
                 * other game must still fail its title entry-point check. */
                data[3] = title[j];
                data[8] = win_submission[j];
                verify(i, data, target, 0);
                data[8] = win_energy[j];
                verify(i, data, target, 0);
                data[3] = title[i];
                data[8] = linux_meters[j];
                verify(i, data, target, 0);
            }
            data[8] = target;
            verify(i, data, target, 0);
            verify(i, data, WINDOWS_READER ? win_meters[i] : linux_meters[i], 0);
        }
        data[8] = margin;
        verify(i, data, edges, 0);
        data[8] = submission;
        verify(i, data, energy, 0);
        verify(i, data, margin, 0);
        verify(i, data, edges, 0);
        data[8] = energy;
        verify(i, data, margin, 0);
        verify(i, data, edges, 0);
        /* The Arena gauge update keeps the same serialized guest state.
         * Accept prior releases, the radar preview and this title's peer. */
        const uint32_t meters = WINDOWS_READER ? win_meters[i] : linux_meters[i];
        const uint32_t meter_peer = WINDOWS_READER ? linux_meters[i] : win_meters[i];
        const uint32_t earlier[] = {linux_id[i], win_id[i], model, peer,
                                    linux_radar[i], win_radar[i], meter_peer};
        for (unsigned k = 0; k < sizeof earlier / sizeof earlier[0]; ++k) {
            data[8] = earlier[k];
            data[4] = original_emitter;
            verify(i, data, meters, pgxp && k < 4);
            data[4] = preload_emitter;
            verify(i, data, meters, pgxp);
            for (unsigned j = 0; j < 9; ++j) {
                data[j] ^= 1u;
                verify(i, data, meters, 0);
                data[j] ^= 1u;
            }
            data[5] = 39u;
            verify(i, data, meters, 0);
            data[5] = 0x20027u;
        }
        for (unsigned j = 0; j < 3; ++j) {
            if (j == i) continue;
            data[8] = linux_meters[j];
            verify(i, data, meters, 0);
            data[8] = linux_radar[j];
            verify(i, data, meters, 0);
        }
        data[8] = meters;
        verify(i, data, meters, 0);
        verify(i, data, model, 0);
        verify(i, data, WINDOWS_READER ? win_radar[i] : linux_radar[i], 0);
        /* The radar fix changes only the presentation fingerprint.
         * Preserve imports for both prior platforms and the new peer,
         * with no reverse migration or generic cross-title exception. */
        const uint32_t radar = WINDOWS_READER ? win_radar[i] : linux_radar[i];
        const uint32_t other = WINDOWS_READER ? linux_radar[i] : win_radar[i];
        const uint32_t sources[] = {linux_id[i], win_id[i], model, peer, other};
        for (unsigned k = 0; k < sizeof sources / sizeof sources[0]; ++k) {
            data[8] = sources[k];
            data[4] = original_emitter;
            verify(i, data, radar, pgxp && data[8] != other);
            data[4] = preload_emitter;
            verify(i, data, radar, pgxp);
            for (unsigned j = 0; j < 9; ++j) {
                data[j] ^= 1u;
                verify(i, data, radar, 0);
                data[j] ^= 1u;
            }
            data[5] = 39u;
            verify(i, data, radar, 0);
            data[5] = 0x20027u;
        }
        for (unsigned j = 0; j < 3; ++j) {
            if (j == i) continue;
            data[8] = linux_radar[j];
            verify(i, data, radar, 0);
            data[8] = linux_model[j];
            verify(i, data, radar, 0);
        }
        data[8] = radar;
        verify(i, data, model, 0);
        verify(i, data, radar, 0);
        // ABI-only import on the exact same execution and emitter.
        data[5] = 39u;
        verify(i, data, radar, pgxp);
        data[4] = original_emitter;
        verify(i, data, radar, 0);
        data[4] = preload_emitter;
        data[5] = 0x20027u;
        data[8] = peer;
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


# The execution fingerprint includes GPU source. A passing historical
# header matrix cannot prove that today's generated receiver appears in it.
GPU_SOURCE = 'bbecf6769b302e030b480d599ae377c94b1dd86b6c8bdea2ef541330f06b6f95'
RECEIVERS = {
    'ac1': ('cc1bb563', 'a7701953'),
    'pp': ('23055889', 'dd0c27f4'),
    'moa': ('c11df0da', 'dd0c27f4'),
}


def check_current():
    source = (RUNTIME / 'src/gpu.c').read_bytes().replace(b'\r\n', b'\n')
    if hashlib.sha256(source).hexdigest() != GPU_SOURCE:
        raise RuntimeError('GPU submission changed. Verify the selected Linux and Windows game '
                           'manifests and review the save format before updating the reader list.')


def check_player(title, platform, path):
    manifest = json.loads(Path(path).read_bytes())
    expected = RECEIVERS[title][int(platform == 'windows')]
    identity = manifest['identity']
    if (manifest['profile'] != 'ENHANCED' or len(identity) != 64 or
            not identity.startswith(expected)):
        raise RuntimeError(f'{title} {platform}: expected {expected}, got {identity[:8]}. '
                           'Use the generated game receipt, not a setup host or unselected target.')
    if title in ('pp', 'moa'):
        # A recognized slot can still fail a repeat setup if the title's
        # overlay planner has not reviewed this exact execution manifest.
        script = ROOT / 'scripts' / f'{title}_compiler.py'
        spec = importlib.util.spec_from_file_location(script.stem, script)
        planner = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(planner)
        windows = platform == 'windows'
        arch = 'win-x64' if windows else 'linux-x64'
        folder = Path(planner.SERIAL) / 'gcc' / arch / planner.CACHE_TAG
        with override('sys.platform', 'win32' if windows else 'linux'):
            planner.verify_player(Path(path), folder, 2, True)
        print(title, platform, 'cache manifest verified', expected)
    print(title, platform, 'save receiver verified', expected)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--player', nargs=3, action='append', default=[],
                        metavar=('ac1|pp|moa', 'linux|windows', 'GAME.execution.json'),
                        help='also verify an actual generated game (repeatable)')
    args = parser.parse_args()
    check_current()
    for name, platform, path in args.player:
        if name not in RECEIVERS or platform not in ('linux', 'windows'):
            parser.error('use ac1, pp or moa and linux or windows')
        check_player(name, platform, path)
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
