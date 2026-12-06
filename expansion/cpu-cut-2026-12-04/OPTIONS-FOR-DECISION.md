# Xsynth 2000 CPU: the options that need your decision (2026-12-06)

Where things stand: the current candidate already uses 15% to 80% less CPU than the installed plugin. All of it is bit-identical in sound except what you approved (the 32-member cap and stopping inaudible release tails). Cut 5 (2026-12-06) added another 1-3% with identical output. The worst-case patch at 32 members still needs about 70-85% of one core on this laptop's Ryzen 5 PRO 5650U, because each member is a full voice. 5% on that patch is not reachable without changing the sound a lot. Patches you actually play are already lower: in one measurement run, one note of your high-CPU patch used 6.2% of a core and the song patch 13.0%.

None of the options below is applied. Each is listed with what it saves, its worst measured effect on the sound, and where to listen.

## A. Worker threads (sound unchanged)
- What it does: splits the 32 members of one patch across helper threads.
- Saves: at the worst case without routes, the busiest core goes from 80.1% to 68.3% on 2 threads and 46.4% on 4. For a 12-route patch it goes from 139.7% to 120.1% on 2 threads and 87.2% on 4.
- Costs: total CPU goes up (122% and 159% of one core for the worst case without routes, 267% for the 12-route patch on 4 threads). In a DAW that already spreads tracks over all cores, this can make the whole project heavier. It also adds risk: the first build hung inside the Steinberg validator. That is fixed in source, the validator then passed 47 of 47, and one test file still needs a one-line compile fix that has not been built yet.
- Sound: bit-identical in all 433 checks.
- Next step if you want it: sync the threads every 64 samples instead of every sample. That is where most of the 2-thread overhead is.

## B. Modulation every 8 samples instead of every sample (changes the sound slightly)
- Saves: one note -9.7%, 8-note chord -15.1%, worst case -13.0%, song unchanged. The median modulation route goes from 30.3% to 26.2% of a core, and three routes get slightly slower.
- Worst measured effects:
  - Zero-attack percussion: the first 5 ms of each hit is 0.2 dB softer, and the difference is 30 dB below the sound. This is the most likely place to hear it, as a slightly softer click.
  - Fast LFO at maximum rate: the difference is 64 dB below the sound.
  - Big self-modulating patches (your high-CPU patch, dense chords): fine waveform detail differs by about as much as playing the same note 1 sample later.
  - Note timing: notes start at most 1 sample (0.02 ms) later on percussion, and 4 samples (0.08 ms) later in a dense chord.
  - Patches without modulation routes: identical.
- It fails one existing test by design, because that test checks that modulation follows the LFO on every sample.
- Listen: `<cpu-cut>\decision-1-examples-2026-12-05\`. There are five scenes, each with A (today), B (every 8 samples) and the difference. Scene 5 (percussion) and scene 1 (your high-CPU patch) are the ones to judge. A separate plugin with B switched on, not installed, is in the work\build-ctrlrate folder there.

## C. Changes you have not approved, which would change the sound more
These are estimates from profiling, about 10-20% each on patches that use the feature. Unlike B, they have no measured worst case and no listening examples yet. If you want any of them considered, I will build each as a separate switch, measure the worst case and render examples before you decide.
- Lower unison per note: fewer members per note, so a thinner, less wide sound.
- Shared filter state between unison members: members would no longer filter independently, so the detuned spread through a resonant filter would be lost.
- Removing per-member Direction: all members would run their wave position the same way.
- Single-precision distortion: the distortion stage would use 32-bit floats instead of 64-bit. The difference would be small in most patches but larger in high-feedback fold settings.

## What combinations reach
- A plus B (4 threads, every 8 samples): the worst case comes to about 13% of the busiest core. In that measurement today's figure was 26.6%.
- 5% at the 32-member worst case would need A and B plus several items from C.

## My recommendation
- Take A only if you mostly use few tracks per project. Hold it until the every-64-samples version is measured.
- Judge B by listening to scenes 5 and 1. If you can't hear a difference there, B is the cheapest win.
- Leave C alone unless you want the CPU more than the sound.
