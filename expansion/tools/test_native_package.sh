#!/usr/bin/env bash
# Run on a clean native builder from the repository root.
set -euo pipefail
arch=${1:?expected target architecture}
os=$(uname -s)
build=${NATIVE_BUILD_DIR:-build}
out=${NATIVE_PACKAGE_DIR:-native-output}
mkdir -p "$out"
out=$(cd "$out" && pwd)
stage=$(mktemp -d "$out/stage.XXXXXX")
unpacked=$(mktemp -d "$out/extracted.XXXXXX")
logs="$out/evidence"
mkdir -p "$logs"
vst=$(find "$build/VST3" -type d -name 'Xsynth 2000.vst3' -print -quit)
test -n "$vst"
cp -R "$vst" "$stage/"
cp COPYING AUTHOR CREDITS.md VST3-SDK-LICENSE.txt expansion/NATIVE-PORTS.md "$stage/"
python3 -B expansion/tools/export_native_presets.py expansion/presets/factory "$stage/Presets" --format vst3
if [[ "$os" == Darwin ]]; then
  lipo "$vst/Contents/MacOS/"* -verify_arch "$arch"
  au=$(find "$build/VST3" -type d -name 'Xsynth 2000.component' -print -quit)
  comp="$stage/Xsynth 2000.component"
  ditto "$au" "$comp"
  test -d "$comp/Contents/Resources/plugin.vst3"
  test ! -L "$comp/Contents/Resources/plugin.vst3"
  for dir in "$comp" "$comp/Contents/Resources/plugin.vst3"; do
    lipo "$dir/Contents/MacOS/"* -verify_arch "$arch"
  done
  codesign --force --sign - "$stage/Xsynth 2000.vst3"
  codesign --force --deep --sign - "$comp"
  python3 -B expansion/tools/export_native_presets.py expansion/presets/factory "$stage/Presets" --format au
  cp external/AudioUnitSDK/LICENSE* "$stage/AudioUnitSDK-LICENSE.txt"
  if [[ "$arch" == arm64 ]]; then cp external/sse2neon/LICENSE "$stage/SSE2NEON-LICENSE.txt"; fi
  archive="$out/xsynth-2000-macos-$arch.zip"
  ditto -c -k "$stage" "$archive"
  ditto -x -k "$archive" "$unpacked"
else
  binary="$stage/Xsynth 2000.vst3/Contents/$arch-linux/Xsynth 2000.so"
  case "$arch" in
    i686) file "$binary" | grep -E 'ELF 32-bit.*Intel 80386' ;;
    x86_64) file "$binary" | grep -E 'ELF 64-bit.*x86-64' ;;
    *) exit 2 ;;
  esac
  archive="$out/xsynth-2000-linux-$arch.tar.gz"
  tar -czf "$archive" -C "$stage" .
  tar -xzf "$archive" -C "$unpacked"
  if [[ "$arch" == i686 ]]; then
    contents="$unpacked/Xsynth 2000.vst3/Contents"
    sdk_module="$contents/i686-linux/Xsynth 2000.so"
    reaper_module="$contents/unknown-linux/Xsynth 2000.so"
    file "$reaper_module" | grep -E 'ELF 32-bit.*Intel 80386'
    test ! -L "$contents/unknown-linux"
    if cmp -s "$sdk_module" "$reaper_module"; then
      echo "The Linux i686 package requires distinct SDK and GNU ABI modules." >&2
      exit 1
    fi
  fi
fi
# Identify the extracted files and runner as part of the execution record.
python3 - "$archive" "$unpacked" > "$logs/SHA256SUMS" <<'PY'
from pathlib import Path
import hashlib, sys
archive, root = map(Path, sys.argv[1:])
for f in [archive, *sorted(root.rglob("*"))]:
    if f.is_file():
        label = f.name if f == archive else f.relative_to(root)
        print(hashlib.sha256(f.read_bytes()).hexdigest(), label, sep="  ")
PY
git rev-parse HEAD > "$logs/revision.txt"
uname -a >> "$logs/revision.txt"
validator=$(find "$build" -type f -name validator -perm -100 -print -quit)
vhost=$(find "$build" -type f -name xsynth_vst3_package_host -perm -100 -print -quit)
"$validator" "$unpacked/Xsynth 2000.vst3" > "$logs/validator.log" 2>&1 || { tail -100 "$logs/validator.log"; exit 1; }
tail -6 "$logs/validator.log"
test_format() {
  local host=$1 bundle=$2 suffix=$3 preset tag proof
  local total=0
  while IFS= read -r preset; do
    tag=$(basename "$preset")
    proof="$logs/$tag"
    mkdir -p "$proof"
    "$host" capture "$bundle" "$preset" "$proof" | tee "$proof/capture.txt"
    "$host" recall "$bundle" "$preset" "$proof" | tee "$proof/recall.txt"
    total=$((total+1))
  done < <(find "$unpacked/Presets" -type f -name "*.$suffix" | sort)
  test "$total" -eq 4
}
fixture=$(find "$build" -type f -name xsynth_native_session_fixture -perm -100 -print -quit)
mkdir -p "$out/synthetic/source"
"$fixture" generate "$out/synthetic/source/NativeSession.XseDev"
test_session() {
  local host=$1 bundle=$2 format=$3 suffix=$4 state=$5
  local proof="$logs/session-$format"
  mkdir -p "$proof"
  python3 -B expansion/tools/export_native_presets.py "$out/synthetic/source" "$out/synthetic/$format" --format "$format"
  local preset
  preset=$(find "$out/synthetic/$format" -type f -name "*.$suffix" -print -quit)
  "$host" capture "$bundle" "$preset" "$proof" | tee "$proof/capture.txt"
  "$host" recall "$bundle" "$preset" "$proof" | tee "$proof/recall.txt"
  "$fixture" verify "$proof/$state" | tee "$proof/decoded.txt"
}
test_session "$vhost" "$unpacked/Xsynth 2000.vst3" vst3 vstpreset vst3-component.bin
test_format "$vhost" "$unpacked/Xsynth 2000.vst3" vstpreset
if [[ "$os" == Darwin ]]; then
  dest="$HOME/Library/Audio/Plug-Ins/Components/Xsynth 2000.component"
  # Only a clean, disposable CI account may receive the packaged component.
  [[ "${GITHUB_ACTIONS:-}" == true && ! -e "$dest" && ! -L "$dest" ]] || { echo "AU validation needs an empty registration path on a CI runner"; exit 1; }
  ditto "$unpacked/Xsynth 2000.component" "$dest"
  diff -qr "$unpacked/Xsynth 2000.component" "$dest"
  codesign --verify --deep --strict "$dest"
  plutil -lint "$dest/Contents/Info.plist"
  cache="$HOME/Library/Caches/AudioUnitCache"
  rm -f "$cache/com.apple.audiounits.cache" "$cache/com.apple.audiounits.sandboxed.cache"
  killall -9 AudioComponentRegistrar || true
  touch "$HOME/Library/Audio/Plug-Ins/Components"
  for retry in {1..12}; do
    auval -a > "$logs/au-components.txt" || true
    if grep -E 'aumu[[:space:]]+Xs2k[[:space:]]+Phos' "$logs/au-components.txt"; then break; fi
    sleep 5
  done
  if ! grep -Eq 'aumu[[:space:]]+Xs2k[[:space:]]+Phos' "$logs/au-components.txt"; then
    system="/Library/Audio/Plug-Ins/Components/Xsynth 2000.component"
    [[ "$GITHUB_ACTIONS" == true && ! -e "$system" && ! -L "$system" ]]
    sudo mkdir -p "$(dirname "$system")"
    sudo mv "$dest" "$system"
    dest="$system"
    sudo chown -R root:wheel "$dest"
    diff -qr "$unpacked/Xsynth 2000.component" "$dest"
    codesign --verify --deep --strict "$dest"
    sudo touch "$(dirname "$dest")"
    killall -9 AudioComponentRegistrar || true
    for retry in {1..12}; do
      auval -a > "$logs/au-system-components.txt" || true
      if grep -Eq 'aumu[[:space:]]+Xs2k[[:space:]]+Phos' "$logs/au-system-components.txt"; then break; fi
      sleep 4
    done
  fi
  printf '%s\n' "$dest" > "$logs/registration-path.txt"
  auval -v aumu Xs2k Phos 2>&1 | tee "$logs/auval.log"
  auval -a > "$logs/au-components.txt"
  grep -E 'aumu[[:space:]]+Xs2k[[:space:]]+Phos' "$logs/au-components.txt"
  ahost=$(find "$build" -type f -name xsynth_au_package_host -perm -100 -print -quit)
  test_session "$ahost" "$dest" au aupreset au-processor.bin
  test_format "$ahost" "$dest" aupreset
fi
