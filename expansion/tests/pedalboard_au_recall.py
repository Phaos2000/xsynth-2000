"""Qualify an installed Xsynth AUv2 in Pedalboard 0.9.26 on a disposable Mac."""
import argparse
import base64
import hashlib
import importlib.metadata
import json
import platform
import plistlib
import struct
import subprocess
import sys
from pathlib import Path

import numpy as np
from pedalboard import AudioUnitPlugin


def checked(condition, message):
    if not condition:
        raise ValueError(message)


def chunks(document):
    checked(document[:8] == b"XSED\x07\0\0\0", "unexpected processor state")
    result = {}
    offset = 32
    for _ in range(struct.unpack_from("<I", document, 20)[0]):
        tag, length = struct.unpack_from("<4sI", document, offset)
        offset += 8
        checked(offset + length <= len(document), "invalid XSED chunk length")
        result.setdefault(tag, []).append(document[offset:offset + length])
        offset = (offset + length + 3) & ~3
    return result


def au_state(raw):
    preset = plistlib.loads(raw)
    for key, code in (("type", b"aumu"), ("subtype", b"Xs2k"), ("manufacturer", b"Phos")):
        checked(preset[key] == int.from_bytes(code, "big"), "unexpected AU " + key)
    return chunks(preset["Processor State"])


def check_aux(actual, expected):
    for tag in (b"UMAP", b"UTBL", b"\x80EDT"):
        checked(actual.get(tag) == expected.get(tag), "changed AU document chunk " + repr(tag))


def run(args):
    checked(platform.system() == "Darwin", "macOS required")
    checked(importlib.metadata.version("pedalboard") == "0.9.26", "expected Pedalboard 0.9.26")
    bundle = args.component.resolve(strict=True)
    info = plistlib.loads((bundle / "Contents/Info.plist").read_bytes())
    checked(info["CFBundleIdentifier"] == "org.phaos.xsynth2000.au", "unexpected installed AU")
    checked(bundle.parent in ((Path.home() / "Library/Audio/Plug-Ins/Components").resolve(),
                              Path("/Library/Audio/Plug-Ins/Components")), "use the installed component")
    preset = args.preset.read_bytes()
    expected = au_state(preset)
    expected_cutoff = struct.unpack_from("<d", expected[b"PARM"][0], 21 * 8)[0]
    checked(args.preset.suffix == ".aupreset", "expected package AU preset")
    if args.phase is None:
        args.output.mkdir(parents=True, exist_ok=False)
        for phase in ("capture", "recall"):
            subprocess.run([sys.executable, "-B", str(Path(__file__).resolve()),
                            str(bundle), str(args.preset.resolve()), str(args.output.resolve()),
                            "--phase", phase], check=True)
        return
    plugin = AudioUnitPlugin(str(bundle))
    checked(plugin.is_instrument, "registered Audio Unit is not an instrument")
    cutoff = plugin.parameters["vcf_cutoff"]
    session_file = args.output / "session.json"
    reference = args.output / "reference.f32"
    if args.phase == "capture":
        cutoff.raw_value = .875 if expected_cutoff < .5 else .125
        plugin.raw_state = preset
        checked(abs(cutoff.raw_value - expected_cutoff) < 1e-6, "packaged AU preset was not applied")
        cutoff.raw_value = .71875 if expected_cutoff < .5 else .34375
        plugin([], 128 / 48000, 48000, num_channels=2, buffer_size=128, reset=False)
        state = bytes(plugin.raw_state)
        check_aux(au_state(state), expected)
        session = {"state": base64.b64encode(state).decode("ascii"), "cutoff": float(cutoff.raw_value),
                   "midi": [[[144, 60, 104], 0], [[128, 60, 0], .25]], "rate": 48000}
        checked(abs(session["cutoff"] - expected_cutoff) > .1, "edit was not distinct from the preset")
        session_file.write_text(json.dumps(session), encoding="utf-8")
    else:
        session = json.loads(session_file.read_text(encoding="utf-8"))
        plugin.raw_state = base64.b64decode(session["state"], validate=True)
        checked(abs(cutoff.raw_value - session["cutoff"]) < 1e-6, "fresh AU did not restore edited cutoff")
        check_aux(au_state(bytes(plugin.raw_state)), expected)
    midi = [(bytes(data), when) for data, when in session["midi"]]
    pcm = plugin(midi, 1, session["rate"], num_channels=2, buffer_size=128)
    checked(pcm.shape == (2, 48000) and np.isfinite(pcm).all() and np.abs(pcm).max() > 1e-6,
            "invalid stereo render")
    rendered = pcm.T.astype("<f4", copy=False).tobytes()
    if args.phase == "capture":
        reference.write_bytes(rendered)
    else:
        checked(rendered == reference.read_bytes(), "fresh AU session rendered different audio")
    print(json.dumps({"phase": args.phase, "arch": platform.machine(), "plugin": plugin.name,
                      "format": "AUv2", "component": str(bundle), "preset": args.preset.name,
                      "preset_sha256": hashlib.sha256(preset).hexdigest(), "controls": len(plugin.parameters),
                      "preset_cutoff": expected_cutoff, "recalled_cutoff": float(cutoff.raw_value),
                      "frames": pcm.shape[1], "peak": float(np.abs(pcm).max()),
                      "pcm_sha256": hashlib.sha256(rendered).hexdigest()}), flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("component", "preset", "output"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--phase", choices=("capture", "recall"))
    run(parser.parse_args())
