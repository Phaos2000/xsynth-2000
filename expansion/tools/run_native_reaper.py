#!/usr/bin/env python3
"""Run REAPER against an extracted native VST3 package on a disposable runner.

Pass native reaper (Linux) or REAPER.app/Contents/MacOS/REAPER, the .vst3
bundle, one exported .vstpreset and a new evidence directory. Linux needs GTK,
ALSA and a display (xvfb-run -a is sufficient); macOS needs a GUI session and
functioning CoreAudio. Supply 'download' for the first argument to fetch the
published REAPER 7.86 trial on a disposable runner, or supply a matching executable.
"""
import argparse
import base64
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import struct
import subprocess
import sys
import time


def document_chunks(state):
    at = 32
    chunks = {}
    count = struct.unpack_from("<I", state, 20)[0]
    for _ in range(count):
        tag, size = struct.unpack_from("<4sI", state, at)
        pos = at + 8
        if pos + size > len(state):
            raise ValueError("invalid XSED chunk size")
        chunks[tag] = state[pos:pos + size]
        at = (pos + size + 3) & ~3
    return chunks


def preset_component(preset):
    raw = preset.read_bytes()
    at = struct.unpack_from("<Q", raw, 40)[0]
    tag, count = struct.unpack_from("<4sI", raw, at)
    if tag != b"List":
        raise ValueError("missing VST3 preset chunk table")
    for index in range(count):
        tag, pos, length = struct.unpack_from("<4sQQ", raw, at + 8 + 20 * index)
        if tag == b"Comp":
            return raw[pos:pos + length]
    raise ValueError("missing VST3 preset component")


def report_states(root, expected):
    for label in ("before", "after"):
        path = root / f"vststate-{label}.txt"
        if not path.is_file():
            continue
        encoded = path.read_text().strip()
        blob = base64.b64decode(encoded + "===")
        pos = blob.find(b"XSED\x07\x00\x00\x00")
        print(f"REAPER state {label}: {len(blob)} bytes SHA256 {hashlib.sha256(blob).hexdigest()} XSED at {pos}")
        if pos >= 0:
            try:
                actual = document_chunks(blob[pos:])
                for tag in (b"PARM", b"\x80EDT", b"UMAP"):
                    print(f"  {tag!r} present={tag in actual} exact={tag in actual and actual[tag] == expected[tag]}")
            except (KeyError, ValueError, struct.error) as error:
                print(f"  embedded instrument document unavailable: {error}")


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def fetch_reaper(root, system, binary):
    import shutil
    import urllib.request

    if system == "Linux":
        architecture = "x86_64" if "x86_64" in binary.parent.name else "i686"
        sums = {
            "x86_64": "c2f9d8616bd1dc6175993b82451e1c6e352c6761e7ae6d72400a3f3dfb03bedb",
            "i686": "96b81a68004e034e5ab868f970d299982dfbf0dd73858009c29ff166d38f2c4a",
        }
        archive = root / f"reaper786_linux_{architecture}.tar.xz"
    else:
        if os.environ.get("XSYNTH_REAPER_EVAL_ACCEPTED") != "1":
            raise ValueError("macOS REAPER evaluation requires explicit owner authorization")
        archive = root / "reaper786_universal.dmg"
    url = f"https://www.reaper.fm/files/7.x/{archive.name}"
    with urllib.request.urlopen(url, timeout=60) as source, archive.open("xb") as target:
        shutil.copyfileobj(source, target)
    if system == "Linux":
        if digest(archive) != sums[architecture]:
            raise ValueError("REAPER vendor archive SHA-256 mismatch")
        subprocess.run(["tar", "-xf", str(archive), "-C", str(root)], check=True)
        return root / f"reaper_linux_{architecture}" / "REAPER/reaper"

    mount = root / "mounted"
    mount.mkdir()
    subprocess.run(["hdiutil", "attach", "-readonly", "-nobrowse", "-noautoopen", "-mountpoint",
                    str(mount), str(archive)], check=True, input="Y\n", text=True)
    try:
        source, = mount.glob("REAPER*.app")
        app = root / "REAPER.app"
        subprocess.run(["ditto", str(source), str(app)], check=True)
        subprocess.run(["codesign", "--verify", "--deep", "--strict", str(app)], check=True)
        subprocess.run(["spctl", "--assess", "--type", "execute", str(app)], check=True)
        return app / "Contents/MacOS/REAPER"
    finally:
        subprocess.run(["hdiutil", "detach", str(mount)], check=True)


def read_render(path):
    # Compare the actual interleaved sample stream; RIFF metadata can vary.
    raw = path.read_bytes()
    if raw[:4] != b"RIFF" or raw[8:12] != b"WAVE":
        raise ValueError(f"Not a RIFF/WAVE render: {path}")
    chunks = {}
    pos = 12
    while pos + 8 <= len(raw):
        tag, size = struct.unpack_from("<4sI", raw, pos)
        pos += 8
        if pos + size > len(raw):
            raise ValueError(f"Truncated {tag!r} in {path}")
        chunks[tag] = raw[pos:pos + size]
        pos += size + (size & 1)
    fmt = chunks[b"fmt "]
    kind, channels, rate, _, align, bits = struct.unpack_from("<HHIIHH", fmt)
    if kind == 0xfffe:
        kind = struct.unpack_from("<H", fmt, 24)[0]
    data = chunks[b"data"]
    if channels != 2 or rate != 48000 or bits not in (16, 24, 32, 64) or align != channels * (bits // 8):
        raise ValueError(f"Unexpected PCM format in {path}: {(kind, channels, rate, align, bits)}")
    if len(data) != 96000 * align:
        raise ValueError(f"Expected 96,000 stereo frames in {path}, got {len(data) // align}")
    width = bits // 8
    if kind == 3 and width in (4, 8):
        samples = [v for v, in struct.iter_unpack("<f" if width == 4 else "<d", data)]
    elif kind == 1:
        scale = 1 << (bits - 1)
        samples = [int.from_bytes(data[i:i+width], "little", signed=True) / scale
                   for i in range(0, len(data), width)]
    else:
        raise ValueError(f"Unsupported WAVE encoding {kind}/{bits}")
    if not all(map(math.isfinite, samples)) or not 1e-6 < max(map(abs, samples)) < 100:
        raise ValueError(f"Nonfinite, silent or excessive offline render: {path}")
    return (kind, rate, channels, bits), data, samples


def compare_renders(root):
    f1, a, x = read_render(root / "create.wav")
    f2, b, y = read_render(root / "reopen.wav")
    stats = dict(create_sha256=hashlib.sha256(a).hexdigest(), reopen_sha256=hashlib.sha256(b).hexdigest(),
                 frames=len(x) // 2, format=f1, create_peak=max(map(abs, x)), reopen_peak=max(map(abs, y)),
                 different_samples=sum(i != j for i, j in zip(x, y)),
                 max_difference=max(abs(i-j) for i, j in zip(x, y)))
    evidence = json.dumps(stats, indent=2)
    (root / "offline-pcm.json").write_text(evidence + "\n", encoding="utf-8")
    print(evidence, flush=True)
    if f1 != f2 or a != b:
        raise ValueError("REAPER bounce changed after recall; see offline-pcm.json")


def mac_output_available():
    report = subprocess.run(["system_profiler", "SPAudioDataType", "-json"], check=True,
                            capture_output=True, text=True, timeout=30)
    devices = json.loads(report.stdout).get("SPAudioDataType", [])
    return any(int(item.get("coreaudio_device_output", 0)) > 0
               for group in devices for item in group.get("_items", []))


def report_loader_paths(root, phase):
    raw = root / (phase + "-strace.raw")
    if not raw.is_file():
        return
    with (root / "loader-paths.log").open("a") as evidence:
        evidence.write(f"\n{phase} path operations\n")
        shown = set()
        for line in raw.read_text(errors="replace").splitlines():
            if ("Xsynth 2000" in line or "Xsynth_2000" in line) and line not in shown:
                shown.add(line)
                evidence.write(line + "\n")
        print(f"{phase} file trace: {len(shown)} relevant operations")
        for line in sorted(shown):
            if ".so" in line or "ENOENT" in line:
                print(line)


def qualification(args):
    app, bundle, preset, root = [p.resolve() for p in (args.reaper, args.vst3, args.preset, args.output)]
    if not bundle.is_dir() or bundle.suffix != ".vst3" or not preset.is_file():
        raise ValueError("expected an executable, an extracted VST3 bundle and a preset")
    if preset.suffix != ".vstpreset" or not preset.read_bytes().startswith(b"VST3"):
        raise ValueError("expected an exported VST3 host preset")
    system = platform.system()
    if system not in ("Linux", "Darwin"):
        raise ValueError("Linux or macOS required")
    files = list((bundle / "Contents").glob("*-linux/*.so") if system == "Linux"
                 else (bundle / "Contents/MacOS").glob("*"))
    binaries = list(dict.fromkeys(p.resolve() for p in files if p.is_file()))
    if any(not b.is_relative_to(bundle) for b in binaries):
        raise ValueError("packaged module points outside its bundle")
    if system == "Linux" and len(binaries) == 2:
        contents = bundle / "Contents"
        standard = contents / "i686-linux/Xsynth 2000.so"
        gnu = contents / "unknown-linux/Xsynth 2000.so"
        if set(binaries) == {standard, gnu}:
            binaries = [gnu]  # The i686 REAPER loader requests this ABI.
    if len(binaries) != 1:
        raise ValueError(f"expected one native test binary, found {binaries!r}")
    binary = binaries[0]
    root.mkdir(parents=True, exist_ok=False)
    chunks = document_chunks(preset_component(preset))
    cutoff = struct.unpack_from("<d", chunks[b"PARM"], 21 * 8)[0]
    if str(args.reaper) == "download":
        app = fetch_reaper(root, system, binary)
        if system == "Linux":
            # Steinberg's application-local factory preset search scope.
            directory = app.parent / "vst3/presets/Phaos/Xsynth 2000"
            directory.mkdir(parents=True)
            (directory / preset.name).write_bytes(preset.read_bytes())
            if os.environ.get("GITHUB_ACTIONS") == "true":
                # Also exercise discovery in the standard user scope on this clean VM.
                user_dir = Path.home() / ".vst3/presets/Phaos/Xsynth 2000"
                user_dir.mkdir(parents=True, exist_ok=True)
                with (user_dir / preset.name).open("xb") as output:
                    output.write(preset.read_bytes())
    if not app.is_file():
        raise ValueError(f"Missing REAPER executable {app}")
    print(f"Host {app} {digest(app)}\nCandidate {binary} {digest(binary)}\nPreset {preset} {digest(preset)}", flush=True)
    config = root / "reaper.ini"
    # There may be another VST3 nested inside the staged AU. Scan only this bundle.
    scan = root / "scan"
    scan.mkdir()
    (scan / bundle.name).symlink_to(bundle, target_is_directory=True)
    lines = ["[REAPER]", f"vstpath64={scan}", f"vstpath={scan}", f"vstpath_arm64={scan}",
             "audiocfgopen=0", "audiocloseinactive=0", "audioclosestop=0",
             "newprojdo=0", "verchk=0"]
    if system == "Linux":
        # Both a 32-bit and a 64-bit client can use the host's JACK dummy server.
        lines.extend(["[audioconfig]", "linux_audio_mode=0"])
    else:
        # An initialized CoreAudio output prevents the first-launch device-selection dialog.
        lines.extend(["userewire=0", "coreaudiooutdevnew=<default system devices>",
                      "coreaudioindevnew=<default system devices>",
                      "coreaudiobs=512", "coreaudiobsuse=1",
                      "coreaudiosrate=48000", "coreaudiosrateuse=0"])
    config.write_text("\n".join(lines) + "\n", encoding="utf-8")
    script = Path(__file__).with_name("native_reaper_session.lua").resolve()
    project = root / "xsynth-native.rpp"
    common = [str(app), "-newinst", "-nosplash", "-ignoreerrors", "-cfgfile", str(config)]
    offline_only = system == "Darwin" and not mac_output_available()
    inspector = root / "inspect-reaper"
    if system == "Darwin":
        source = Path(__file__).with_name("inspect_native_reaper.swift")
        subprocess.run(["xcrun", "swiftc", str(source), "-o", str(inspector)], check=True)
    for phase in ("create", "reopen"):
        arguments = ["-new"] if phase == "create" else [str(project)]
        env = dict(os.environ, XS_REAPER_ROOT=str(root), XS_REAPER_PHASE=phase, XS_REAPER_PRESET=str(preset), XS_REAPER_PRESET_CUTOFF=str(cutoff),
                   XS_REAPER_OFFLINE_ONLY="1" if offline_only else "0")
        with (root / (phase + "-process.log")).open("wb") as output:
            command = common + arguments + [str(script)]
            if system == "Linux" and binary.parent.name in ("i686-linux", "unknown-linux"):
                import shutil
                tracer = shutil.which("strace")
                if tracer:
                    # -D preserves the host PID so module-map checks still inspect REAPER.
                    command = [tracer, "-D", "-f", "-qq", "-s", "512", "-e", "trace=file",
                               "-o", str(root / (phase + "-strace.raw"))] + command
                    executable = app.read_bytes()
                    for candidate in (b"i386-linux", b"i686-linux", b"x86-linux", b"x86_64-linux"):
                        print(f"host contains literal {candidate!r}: {candidate in executable}", flush=True)
            process = subprocess.Popen(command, stdout=output,
                                       stderr=subprocess.STDOUT, env=env)
            try:
                mapped = False
                started = time.monotonic()
                deadline = started + 120
                next_inspection = started + 12
                sampled = False
                while process.poll() is None:
                    session = root / "session.log"
                    log = session.read_text(errors="replace") if session.exists() else ""
                    if system == "Darwin" and time.monotonic() >= next_inspection:
                        next_inspection = time.monotonic() + 24
                        with (root / (phase + "-windows.log")).open("a") as windows:
                            try:
                                inspection = [str(inspector), str(process.pid)]
                                sample = root / (phase + "-sample.log")
                                if sample.is_file():
                                    trace = sample.read_text(errors="replace")
                                    if "doRewireDeviceInstall" in trace and "AuthorizationCopyRights" in trace:
                                        inspection.append("--decline-optional-rewire")
                                subprocess.run(inspection, stdout=windows,
                                               stderr=subprocess.STDOUT, timeout=12)
                            except subprocess.TimeoutExpired:
                                print("window inspection timed out", file=windows)
                        if not sampled:
                            sampled = True
                            subprocess.run(["/usr/bin/sample", str(process.pid), "1", "1", "-file",
                                            str(root / (phase + "-sample.log"))], capture_output=True, timeout=12)
                    if phase + " FAIL " in log:
                        raise RuntimeError(log)
                    if not mapped and phase + " version=" in log:
                        if system == "Linux":
                            maps = Path(f"/proc/{process.pid}/maps")
                            mapping = maps.read_text(errors="replace") if maps.exists() else ""
                        else:
                            mapping = subprocess.run(["/usr/sbin/lsof", "-n", "-Fn", "-p", str(process.pid)],
                                                     capture_output=True, text=True, timeout=10).stdout
                        if str(binary.resolve()) in mapping:
                            (root / (phase + "-module.txt")).write_text(
                                "\n".join(l for l in mapping.splitlines() if str(binary.resolve()) in l)
                                + "\n", encoding="utf-8")
                            mapped = True
                    if time.monotonic() >= deadline:
                        raise RuntimeError(f"REAPER {phase} timed out\n{log}")
                    time.sleep(.4)
                session = root / "session.log"
                log = session.read_text(errors="replace") if session.is_file() else ""
                if process.returncode or phase + " PASS " not in log or not mapped:
                    raise RuntimeError(f"REAPER {phase} exit={process.returncode} mapped={mapped}\n{log}")
                if not project.is_file() or "Xsynth 2000" not in project.read_text(errors="replace"):
                    raise RuntimeError("REAPER project missing the instrument")
            finally:
                report_loader_paths(root, phase)
                if phase == "create":
                    report_states(root, chunks)
                if process.poll() is None:
                    process.terminate()
                    try:
                        process.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait()
    compare_renders(root)
    session = (root / "session.log").read_text()
    print(session, end="")
    if "create FACTORY-PRESET loaded=true " not in session:
        raise RuntimeError("REAPER refused the packaged preset; separate recall results are recorded")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("reaper", "vst3", "preset", "output"):
        parser.add_argument(arg, type=Path)
    try:
        qualification(parser.parse_args())
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
        sys.exit(str(error))
