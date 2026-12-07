#!/usr/bin/env python3
# GPL-2.0-or-later. Export the public factory documents for host preset browsers.
import argparse
from pathlib import Path
import plistlib
import re
import struct

from pack_factory_presets import MAX_DOC, collect, find_meta

# Must match the processor FUID in port/Plugin.cpp and port/AudioUnitInfo.plist.
PROCESSOR_ID = b"7923268C1C9D43DEAA65DAAC78C5232D"


def host_state(document):
    # Keep the active instance's output protection when loading a sound. Older
    # projects without a host PROTECT record retain their legacy OFF behavior.
    # The native loader consumes this marker. It never appears in project saves.
    state = bytearray(document)
    count, = struct.unpack_from("<I", state, 20)
    if count >= 64 or len(state) + 8 > MAX_DOC:
        raise ValueError("Factory preset exceeds the host state limit")
    state += b"\x80PS1" + struct.pack("<I", 0)
    struct.pack_into("<I", state, 12, len(state))
    struct.pack_into("<I", state, 20, count + 1)
    return bytes(state)


def vst_preset(document):
    # VST3 preset v1: header, component state, then the chunk directory.
    header = struct.pack("<4sI32sQ", b"VST3", 1, PROCESSOR_ID, 48 + len(document))
    directory = struct.pack("<4sI4sQQ", b"List", 1, b"Comp", len(header), len(document))
    return header + document + directory


def au_preset(name, document):
    # The AUv2 wrapper reads Processor State and resyncs the host parameter UI
    # only if Controller State is also present. An empty controller state keeps
    # the current UI size and is accepted by the controller's legacy reader.
    return plistlib.dumps({
        "version": 0,
        "type": int.from_bytes(b"aumu", "big"),
        "subtype": int.from_bytes(b"Xs2k", "big"),
        "manufacturer": int.from_bytes(b"Phos", "big"),
        "name": name,
        "Processor State": document,
        "Controller State": b"",
    })


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="factory .XseDev directory")
    parser.add_argument("output", type=Path, help="package preset directory")
    parser.add_argument("--format", choices=["vst3", "au"], required=True)
    args = parser.parse_args()

    docs, errors = collect(args.source)
    if errors or not docs:
        parser.exit(1, "\n".join(errors or ["No factory documents found"]) + "\n")
    args.output.mkdir(parents=True, exist_ok=True)
    for index, document in enumerate(docs, start=1):
        name = find_meta(document)["name"]
        # The numeric prefix keeps names distinct after filesystem sanitization.
        stem = re.sub(r'[<>:"/\\|?*\x00-\x1f]', "_", name).strip(" .") or "Preset"
        document = host_state(document)
        if args.format == "vst3":
            suffix, data = ".vstpreset", vst_preset(document)
        else:
            suffix, data = ".aupreset", au_preset(name, document)
        (args.output / (f"{index:03d} {stem}{suffix}")).write_bytes(data)
    print(f"Exported {len(docs)} {args.format} presets")


if __name__ == "__main__":
    main()
