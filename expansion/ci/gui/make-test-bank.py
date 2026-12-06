"""Write a self-made 60-patch Xsynth-DSSI bank for CI.

The licensed banks used on the developer's machine are not redistributable
(see tests/EXTERNAL-FIXTURES.md). The GUI interaction test only needs a valid
60-entry bank file at tests/dssi/banks/XsynthBank1, so CI generates one with
deterministic, original values.
"""
import random, sys
out = sys.argv[1]
rng = random.Random(2000)
lines = []
for n in range(60):
    r = lambda a, b: round(rng.uniform(a, b), 6)
    lines += [
        "# Xsynth-dssi patch",
        "xsynth-dssi patch format 1 begin",
        "name CI%%20Patch%%20%02d" % (n + 1),
        "osc1 %s %d %s" % (r(0.5, 2), rng.randint(0, 6), r(0.05, 0.95)),
        "osc2 %s %d %s" % (r(0.5, 2), rng.randint(0, 6), r(0.05, 0.95)),
        "sync %d" % rng.randint(0, 1),
        "balance %s" % r(0, 1),
        "lfo %s %d %s %s" % (r(0.1, 10), rng.randint(0, 5), r(0, 0.1), r(0, 0.5)),
        "eg1 %s %s %s %s %s 0 0" % (r(0.0001, 0.1), r(0.0001, 0.1), r(0, 1), r(0.0001, 0.01), r(0, 1)),
        "eg2 %s %s %s %s %s %s %s" % (r(0.0001, 0.1), r(0.0001, 0.1), r(0, 1), r(0.0001, 0.01), r(0, 1), r(0, 1), r(0, 40)),
        "vcf %s %s %d" % (r(1, 40), r(0, 0.9), rng.randint(0, 2)),
        "glide %s" % r(0.002, 1),
        "volume %s" % r(0.3, 0.8),
        "xsynth-dssi patch end",
    ]
open(out, "w", newline="\n").write("\n".join(lines) + "\n")
