# Xsynth 2000 for Linux and macOS

The Linux archive contains the VST3 instrument. The macOS archive contains the VST3 instrument and a self-contained AUv2 instrument for the architecture in the archive name. The AU embeds its own VST3. These development packages use the Xsynth 2000 0.1.3 identity, which can coincide with an earlier build in a host's scan paths.

The Linux i686 VST3 contains two 32-bit modules built from the same source. Steinberg SDK hosts load the module in `Contents/i686-linux`. REAPER 7.86 requests `Contents/unknown-linux` and uses GNU i386 structure alignment. Keep both directories in the extracted bundle. Use a host whose process architecture matches the package. Point its VST3 scanner at the extracted bundle or place the bundle in the host's conventional VST3 directory. For AUv2, the component belongs in the user's Audio/Plug-Ins/Components directory under Library. The development Mac bundles carry ad-hoc signatures.

Open the instrument's host parameter view to edit its exposed controls. The four-tab Windows editor, its graphical ARP and Wave Programmer, and its integrated preset browser are Windows-only. Open one of the numbered VST3 or AU presets in the package's Presets directory using the host's preset loader. The four named placeholders are the public test bank from this source revision. Loading a sound preserves the instance's output protection setting. Saving the project stores that setting along with the sound.

The native processor uses the consolidated serial rendering path. The low-latency Windows helper uses Windows-specific scheduling. Native package qualification covers scan, note rendering, preset load and fresh-instance state recall. Real-time capacity depends on the machine and host settings.
