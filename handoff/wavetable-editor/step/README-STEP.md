# STEP frames switch at the cycle wrap (approved by phaos 2026-12-05)

Change: in STEP frame mode a new frame (from a Position change) starts only when that member's own cycle wraps; MORPH, steady positions and the first read after assign() are unchanged. Head gains `wanted` (what Position asks for) and `framed` (frames valid since assign; replaces using lastPosition<0, which misfires for negative positions). Scalar Head, MemberTableBatch and HoldBatch all follow the rule; when batch members hold different frames for a moment, the batch reads per lane (same arithmetic as the scalar planned()/HOLD gather).

Files: port/TableOscillator.h, TableBatch.h, TableHoldBatch.h (CRLF, against phase 0a), step-wrap.patch, tests/StepWrapTests.cpp (new).
CMake: add_executable(xsynth_step_wrap_tests tests/StepWrapTests.cpp) + target_include_directories(... PRIVATE port) + add_test(NAME step_wrap COMMAND xsynth_step_wrap_tests); add to $gateTargets in validate-dsp.ps1.

Cloud (clang 18 -O2 -msse4.1): StepWrapTests PASS 67; TableHoldBatchTests PASS 344064 (batch == scalar, incl. STEP, negative positions); MemberLaneTests PASS unchanged. StackConsumptionTests fails identically before and after in the cloud (needs real factory data) — check on the PC.
Expect: DSP gate reference audio changes only if a reference render moves Position in STEP mode; if so, that is this approved change — compare, report, re-record only with the approval noted.
Listening check: deferred by phaos.
