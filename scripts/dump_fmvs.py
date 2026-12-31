#!/usr/bin/env python3
"""Extract the US Armored Core games' PSX STR movies from a raw BIN."""
import argparse
import mmap
from pathlib import Path
import re
import struct
import subprocess
import tempfile

SECTOR = 2352
ROOT = Path(__file__).resolve().parents[1]
GAMES = {'armored-core': 'SCUS-94182', 'project-phantasma': 'SLUS-00670',
         'master-of-arena': 'SLUS-01030'}


def movies(data):
    # STR v2 header, chunk zero. Frame numbering restarts at each movie.
    start = last = count = previous = 0
    for match in re.finditer(rb'\x60\x01\x01\x80\x00\x00', data):
        offset = match.start()
        lba, pos = divmod(offset, SECTOR)
        if pos != 24 or data[offset-6] & 0x48 != 0x48:
            continue
        chunks, frame, size, width, height = struct.unpack_from('<HIIHH', data, offset+6)
        if not (1 <= chunks <= 16 and 0 < size <= chunks*2016 and width and height):
            continue
        if count and (frame <= previous or lba-last > 32):
            yield start, last, count
            count = 0
        if not count:
            start = lba
        previous, last = frame, lba
        count += 1
    if count:
        yield start, last, count


def bounds(data, start, last, count):
    # XA audio/padding can occur between the last frame's video chunks.
    offset = last*SECTOR+24
    chunks = struct.unpack_from('<H', data, offset+6)[0]
    for sector in range(last, min(last+32, len(data)//SECTOR)):
        pos = sector*SECTOR+24
        if (data[pos:pos+4] == data[offset:offset+4] and
                data[pos+6:pos+12] == data[offset+6:offset+12] and
                struct.unpack_from('<H', data, pos+4)[0] == chunks-1):
            # Double-speed CD playback. FFmpeg's STR demuxer assumes 15 fps.
            fps = round(150*(count-1)/(last-start)) if count > 1 else 30
            return sector+1, fps
    raise ValueError(f'Incomplete final frame at sector {last}')


def extract(data, folder, raw, listing):
    found = written = 0
    for start, last, count in movies(data):
        end, fps = bounds(data, start, last, count)
        dest = folder / f"{start}.{'str' if raw else 'mp4'}"
        found += 1
        print(f'{dest}  {count} frames at {fps} fps', flush=True)
        if listing or dest.exists():
            continue
        folder.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=folder) as work:
            tmp = Path(work)/dest.name
            with memoryview(data)[start*SECTOR:end*SECTOR] as clip:
                if raw:
                    tmp.write_bytes(clip)
                else:
                    subprocess.run(['ffmpeg', '-nostdin', '-v', 'error', '-xerror',
                                    '-f', 'psxstr', '-r', str(fps), '-i', 'pipe:0',
                                    '-map', '0:v:0', '-an', '-c:v', 'libx264', '-threads', '3',
                                    '-preset', 'veryfast', '-crf', '14', '-pix_fmt', 'yuv420p',
                                    str(tmp)], input=clip, check=True)
            if not dest.exists():
                tmp.rename(dest)
                written += 1
    if not found:
        raise ValueError('No STR movies found. Use a raw MODE2/2352 BIN file.')
    return f'{found} movies found. Saved {written}, skipped {found-written}.'


def resolve_image(image):
    if image.suffix.lower() == '.cue':
        cue = image.read_text(encoding='utf-8-sig', errors='replace')
        track = re.search(r'^[ \t]*FILE\s+("[^"]+"|\S+)\s+BINARY', cue, re.I | re.M)
        if not track:
            raise ValueError('No binary track in the selected CUE.')
        return image.parent / track[1].strip('"').replace('\\', '/')
    if image.suffix.lower() == '.chd':
        raise ValueError('Select a raw BIN or CUE to dump FMVs. CHD extraction is unavailable.')
    return image


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game', choices=GAMES)
    parser.add_argument('--bin', type=Path, help='Override the local game BIN')
    parser.add_argument('--output', type=Path, help='Override the dump folder')
    parser.add_argument('--launcher-output', type=Path, help=argparse.SUPPRESS)
    parser.add_argument('--raw', action='store_true', help='Save original interleaved STR sectors')
    parser.add_argument('--list', action='store_true', help='List movies without writing files')
    args = parser.parse_args()
    image = args.bin
    if not image:
        images = sorted((ROOT/'games'/args.game/'disc').glob('*.bin'))
        if args.game == 'master-of-arena':
            images = [p for p in images if 'disc 2' not in p.name.lower()]
        if len(images) != 1:
            parser.error('Specify the disc with --bin PATH')
        image = images[0]
    game_dir = 'armored-core-1.0' if args.game == 'armored-core' else args.game
    failed = False
    try:
        image = resolve_image(image)
        with image.open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as data:
            boot = data[:1024*1024]
            if args.game == 'armored-core' and b'SLUS_013.23' in boot:
                game_dir = 'armored-core-1.1'
            elif args.game == 'master-of-arena' and b'SLUS_010.81' in boot:
                pass  # Both Arena discs contain the same video streams.
            else:
                serial = GAMES[args.game].replace('-', '_')
                if (serial[:-2]+'.'+serial[-2:]).encode() not in boot:
                    raise ValueError('Disc does not match the selected US game')
            folder = ROOT/'build/linux/replacements'/game_dir/'dump/fmv'
            if args.launcher_output:
                folder = args.launcher_output
                if folder.parent.parent.name != game_dir:
                    raise ValueError('Disc revision changed. Reselect your disc before dumping.')
            message = extract(data, args.output or folder, args.raw, args.list)

    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        if not args.launcher_output:
            parser.error(str(exc))
        failed = True
        if isinstance(exc, FileNotFoundError) and exc.filename == 'ffmpeg':
            message = 'FFmpeg was not found. Install it or select original STR.'
        else:
            message = f'Dump failed. {exc}'
    if args.launcher_output:
        args.launcher_output.mkdir(parents=True, exist_ok=True)
        (args.launcher_output/'export.log').write_text(message+'\n', encoding='utf-8')
        if failed:
            raise SystemExit(3)  # The launcher can display the error in export.log.


if __name__ == '__main__':
    main()
