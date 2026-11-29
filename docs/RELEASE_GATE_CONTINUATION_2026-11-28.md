# Release gate continuation — November 28, 2026

Baseline: local c085c1a. Keep recovered native Flanger as the one production algorithm. No preset/automation identity changes, no voice-count reduction, no public source upload or merge. Offline JUCE kit SHA-256 verified and existing build cache reused.

## Implementation
- Cached APVTS parameter atomic pointers at processor construction, eliminating string-keyed lookup in the callback. Parameter values and load ordering preserved; native/state recall tests pass.
- Flangus RT: conservative analytic delay bound permits full-history rendering before the entire ring has filled. Original independent engine reference unchanged. In-place interleaved rack boundary removes redundant planar copies, retains finite/subnormal sanitation.
- Desktop QA: wait for 12 stable window-bound polls before publishing actual X11 click coordinates (initial run clicked the wrong control while async native resize was in progress; corrected run passed).
- Timing: new `--isolated` mode with 100ms edit cadence, 45ms conservative requested-edit window, separate transition/settled counts and CPU p99, native Flangus order set to 8. Rapid `--quick`/`--sustain` retain original cadence and native order, but now report actual bucket denominators. At 192k/64 the old 47-block interval is only 15.7ms, so every callback had been called a transition. Do not interpret the requested-edit window as observed DSP state. Optional rate, block and duration filters. `tools/build_windows_candidate.ps1` is an unexecuted private Windows builder, not a Windows binary.

## Verification
- Local Linux VST3 Release build passed. All 18 portable Release tests passed; 4 changed-path ASan/UBSan tests passed (native history, raw path, raw lifecycle, native route). Full unchanged sanitizer suite was previously passed at c085c1a; not rerun for this revision.
- Heap positive controls, 5,600 callbacks and 110 resets: zero intercepted C/C++ heap operations, with existing test scope limitations.
- 9 actual-recording comparisons (vocal/cello/guitar × 48/96/192k) against c085c1a: sample-exact output, zero reported latency, no private recording in source archive. Not independent human listening.
- Real Quick4 full native editor 76 scenes and native host parity/recall/migration passed; inspected representative real captures. Actual X11 pointer/fader/settings/Escape test passed after fixing harness race. No physical display or Windows verification.
- Three alternating paired short trials, pinned CPU 2, 64 frames, 240 callbacks/configuration, identical sample streams: median CPU p99 old/new 66.9228/68.1553% (48k/8 instances), 82.636/72.5727% (96k/4), 85.1583/79.8402% (192k/2). Median CPU p50 old/new 52.1513/50.4651%, 51.6948/51.621%, 51.4425/49.2189%. Short trials include quiet opening of vocal; do not extrapolate to sustained active audio.
- 10s isolated edits 192k/64, 2 serial instances, native Flangus order 8: baseline 236/30,000 misses (112 edit-window, 124 settled), final 316/30,000 (120 edit-window, 196 settled). Candidate intermediate had 282 misses. Final CPU p99 99.9222% vs baseline 92.7294%. This is a regression in this single sustained trial; not a release pass, not proof of a causal timing regression. Baseline full 6-configuration run timed out after 5 rows; 192k/64 row completed. Hosted timing is noisy. Keep candidate changes as tested development work, not release-approved; compare repeat trials on physical host, profile worst-case DSP rather than declare resolved.

## Remaining gates
Windows SDK/MSVC runtime and FL Studio not available in this environment. Public GitHub branch not updated with private recovered source; do not publish without authorization. Independent listening, physical host/editor scaling and target hardware sustained deadlines must pass before release. No claim that deadline stability is solved or that Windows candidate builder has been executed.
