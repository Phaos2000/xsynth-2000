"""Summarize the native Windows host's original trial and callback evidence."""
import csv
import math
import statistics
import sys
from collections import defaultdict
from pathlib import Path


def rows(path):
    with path.open(encoding="utf-8-sig", newline="") as handle:
        return list(csv.DictReader(handle))


def main(directory, inverted=False):
    callbacks = defaultdict(list)
    cycles = defaultdict(dict)
    mismatches = defaultdict(int)
    for item in rows(directory / "callbacks.csv"):
        key = item["scene"], item["version"]
        callbacks[key].append(float(item["callback_us"]))
    for item in rows(directory / "trials.csv"):
        cycles[item["scene"], item["version"]][int(item["pair"])] = int(item["process_cycles"])
    audio = rows(directory / "pcm.csv")
    scenes = {"idle-16", "poly-16", "poly-32", "unison-4x8", "matrix-12",
              "lfo-targets-12", "cutoff-ramp", "sine-fold-adaa", "feedback-fold-2x"}
    expected = {(scene, channel) for scene in scenes for channel in ("left", "right")}
    assert len(audio) == 18 and {(r["scene"], r["channel"]) for r in audio} == expected
    for item in audio:
        assert int(item["frames"]) == 73728 and item["pass"] == "1"
        mismatches[item["scene"]] += int(item["bit_mismatches"])

    fields = ["scene", "callbacks_per_arm", "cycles_before", "cycles_after", "median_paired_cycle_pct",
              "improved_pairs", "pairs", "median_before_us", "median_after_us", "p99_before_us",
              "p99_after_us", "max_before_us", "max_after_us", "misses_before", "misses_after",
              "mismatched_channel_samples"]
    versions = ["candidate", "baseline"] if inverted else ["baseline", "candidate"]
    with (directory / "summary.csv").open("w", newline="", encoding="utf-8") as handle:
        writer = csv.writer(handle)
        writer.writerow(fields)
        for scene in mismatches:
            before, after = [cycles[scene, version] for version in versions]
            assert set(before) == set(after) == set(range(1, 9))
            times = [sorted(callbacks[scene, version]) for version in versions]
            assert len(times[0]) == len(times[1]) == 4096
            changes = [(after[pair] / before[pair] - 1) * 100 for pair in sorted(before)]
            p99 = [values[math.ceil(.99 * len(values)) - 1] for values in times]
            data = [scene, len(times[0]), sum(before.values()), sum(after.values()),
                    round(statistics.median(changes), 4), sum(x < 0 for x in changes), len(changes),
                    *(round(statistics.median(v), 4) for v in times), *p99,
                    *(v[-1] for v in times), *(sum(t > 1e6 * 128 / 48000 for t in v) for v in times),
                    mismatches[scene]]
            writer.writerow(data)
            print(",".join(map(str, data)))
    return 1 if any(mismatches.values()) else 0


if __name__ == "__main__":
    sys.exit(main(Path(sys.argv[1]), "--inverted" in sys.argv[2:]))
