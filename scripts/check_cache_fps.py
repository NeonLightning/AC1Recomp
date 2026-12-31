"""Check 500 ms guest FPS samples during compilation or throughout gameplay."""
import argparse
from pathlib import Path
import re
from statistics import mean


def ordered_windows(lines):
    """Recover Wine logs where FPS writes interrupt buffered performance lines."""
    text = lines.read()
    pattern = re.compile(r"\[FPS\] game: ([\d.]+) fps[^\n]*\n")
    fps = pattern.findall(text)
    diagnostic = pattern.sub("", text)
    blocks = re.split(r"AC1 performance: Game (\d+) FPS", diagnostic)
    yield blocks[0]
    count = len(blocks) // 2
    # A live snapshot can end before the last diagnostic write finishes.
    tail = diagnostic.rsplit("\n", 1)[-1]
    partial = tail.startswith("AC1") and "AC1 performance: Game ".startswith(tail)
    if len(fps) == count + 1 and partial and "Compiler busy 0 frames" in blocks[-1]:
        print("Trailing FPS sample has incomplete diagnostics and is excluded")
        fps.pop()
    if len(fps) != count or "[FPS]" in diagnostic:
        raise ValueError("unpaired FPS and performance records")
    for rounded, body, precise in zip(blocks[1::2], blocks[2::2], fps):
        if abs(float(precise) - int(rounded)) > 0.55 or body.count("Compiler busy ") != 1:
            raise ValueError("misaligned FPS and compiler records")
        yield from body.splitlines()
        yield f"[FPS] game: {precise} fps"


def check(log, minimum, interleaved=False, all_windows=False):
    simulation_peak = None
    busy_windows = 0
    busy = None
    samples = []
    peaks = []
    counts = []
    frames = 0
    with log.open(errors="replace") as lines:
        for line in (ordered_windows(lines) if interleaved else lines):
            if "debug server LISTENING" in line:
                raise ValueError("debug server changes offline mission wait behavior")
            simulation = re.search(r"Simulation [\d.]+ ms avg +([\d.]+) ms max", line)
            if simulation:
                simulation_peak = float(simulation[1])
            match = re.search(r"Compiler busy (\d+) frames +\| +Simulation max ([\d.]+) ms", line)
            if match:
                busy = int(match[1])
                peak = float(match[2])
            budget = re.search(r"Cache simulation: (\d+) frames over_budget=(\d+) over_double=(\d+)", line)
            if budget:
                total, over, double = map(int, budget.groups())
                if not 0 <= double <= over <= total:
                    raise ValueError("invalid simulation budget counters")
                counts.append((total, over, double))
            fps = re.search(r"\[FPS\] game: ([\d.]+) fps", line)
            if fps:
                if busy is None:
                    raise ValueError("missing compiler telemetry")
                if busy:
                    busy_windows += 1
                if all_windows and simulation_peak is None:
                    raise ValueError("missing simulation peak for gameplay sample")
                if all_windows or busy:
                    samples.append(float(fps[1]))
                    peaks.append(simulation_peak if all_windows else peak)
                    frames += busy
                busy = None
                simulation_peak = None
    if not samples:
        raise ValueError("no FPS windows" if all_windows else "no FPS windows with a busy compiler")
    misses = sum(value < minimum for value in samples)
    print(f"{log.parent.name}  {len(samples)} samples  min {min(samples):.1f}  "
          f"mean {mean(samples):.2f} FPS  below {minimum:g}: {misses}  "
          f"worst simulation {max(peaks):.2f} ms")
    if counts:
        total, over, double = map(sum, zip(*counts))
        if total != frames or len(counts) != busy_windows:
            raise ValueError("incomplete simulation budget telemetry")
        print(f"  {over}/{frames} simulation frames over budget ({over/frames:.1%}), "
              f"{double} over twice the budget")
    return misses == 0


def check_unity(path, minimum, require_blend=False):
    """Unity reports wall-clock update windows over the whole session."""
    samples = []
    gaps = []
    blend_peaks = []
    with path.open(errors="replace") as lines:
        for line in lines:
            if require_blend:
                age = re.match(r"Blend age [\d.]+ ms avg \| ([\d.]+) ms max", line)
                if age:
                    blend_peaks.append(float(age[1]))
            match = re.match(r"Unity ([\d.]+) FPS +\| +1% low", line)
            if match:
                samples.append(float(match[1]))
                gap = re.search(r"Max ([\d.]+) ms", line)
                if gap:
                    gaps.append(float(gap[1]))
    if gaps:
        print(f"  Worst Unity update gap {max(gaps):.1f} ms")
    if require_blend:
        peak = max(blend_peaks, default=0)
        if not 0 < peak <= 8.33:
            raise ValueError(f"missing or out-of-range blend contribution in {path}")
        print(f"  Peak weighted history age {peak:.2f} ms")
    if not samples:
        raise ValueError(f"missing Unity timing in {path}")
    misses = sum(value < minimum for value in samples)
    print(f"  Unity session  {len(samples)} samples  min {min(samples):.1f}  "
          f"mean {mean(samples):.2f} FPS  below {minimum:g}: {misses}")
    return misses == 0


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("logs", type=Path, nargs="+")
    parser.add_argument("--minimum", type=float, default=55)
    parser.add_argument("--interleaved", action="store_true",
                        help="reassemble interleaved Wine FPS and diagnostic writes")
    parser.add_argument("--all-windows", action="store_true",
                        help="include gameplay with an idle compiler, requiring simulation peaks")
    parser.add_argument("--unity", action="store_true",
                        help="also check all update samples in the adjacent unity-player.log")
    parser.add_argument("--blend", action="store_true",
                        help="require active smoothing and check Unity update samples")
    args = parser.parse_args()
    passed = True
    for path in args.logs:
        try:
            passed &= check(path, args.minimum, args.interleaved, args.all_windows)
            if args.unity or args.blend:
                passed &= check_unity(path.with_name("unity-player.log"), args.minimum, args.blend)
        except (OSError, ValueError) as error:
            print(f"{path}: {error}")
            passed = False
    raise SystemExit(0 if passed else 1)
