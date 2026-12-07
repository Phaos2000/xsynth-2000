"""Open an extracted VST3 in Spotify's Pedalboard host and replay a saved session."""
import argparse
import base64
import hashlib
import json
from pathlib import Path

import numpy as np
from pedalboard import load_plugin


def check(mode, bundle, preset, output):
    output.mkdir(parents=True, exist_ok=True)
    project = output / "session.json"
    reference = output / "capture.f32"
    plugin = load_plugin(str(bundle.resolve()))
    cutoff = plugin.parameters["vcf_cutoff"]
    if mode == "capture":
        plugin.load_preset(str(preset.resolve()))
        if abs(cutoff.raw_value - 0.25) > 1e-6:
            raise RuntimeError("Bass preset did not load")
        cutoff.raw_value = 0.71875
        plugin([], 128 / 48000, 48000, num_channels=2, buffer_size=128)
        session = {
            "state": base64.b64encode(plugin.raw_state).decode("ascii"),
            "midi": [[[144, 60, 104], 0], [[128, 60, 0], 0.25]],
            "sample_rate": 48000,
            "duration": 1,
        }
        project.write_text(json.dumps(session))
    else:
        session = json.loads(project.read_text())
        plugin.raw_state = base64.b64decode(session["state"], validate=True)
    if abs(cutoff.raw_value - 0.71875) > 1e-6:
        raise RuntimeError("Cutoff recall failed")
    messages = [(bytes(data), time) for data, time in session["midi"]]
    pcm = plugin(messages, session["duration"], session["sample_rate"],
                 num_channels=2, buffer_size=128)
    if pcm.shape != (2, 48000) or not np.isfinite(pcm).all() or np.abs(pcm).max() < 1e-6:
        raise RuntimeError("Invalid or silent stereo render")
    samples = pcm.T.astype("<f4", copy=False).tobytes()
    if mode == "capture":
        reference.write_bytes(samples)
    elif samples != reference.read_bytes():
        raise RuntimeError("Reopened session produced different audio")
    print(f"{mode} controls={len(plugin.parameters)} cutoff={cutoff.raw_value} "
          f"frames={pcm.shape[1]} peak={np.abs(pcm).max()} "
          f"sha256={hashlib.sha256(samples).hexdigest()}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=["capture", "recall"])
    for field in ("bundle", "preset", "output"):
        parser.add_argument(field, type=Path)
    args = parser.parse_args()
    check(args.mode, args.bundle, args.preset, args.output)
