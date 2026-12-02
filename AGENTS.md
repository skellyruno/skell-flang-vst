# SKELLY JUCE UI SOURCE-OF-TRUTH — Quick4

**When asked “current UI,” “show UI,” or “screenshot”:** inspect THIS repository's newest actual `Source/PluginEditor` C++ implementation. Build the genuine JUCE editor with the native Linux development UI target and capture **4 screenshots locally**. Do not use ImageGen, a painted mockup, an audio WAV renderer, stale captures, or GitHub Actions screenshot jobs. If local source compilation is unavailable, say what is missing rather than substituting an invented screenshot.

- Target: `SkellFlangUiSmoke`; CMake: `-DSKELLFLANG_BUILD_UI_SMOKE=ON`; `--output <folder>` captures four real scenes by default, `--full` intentionally runs the deep visual audit.
- Status: **verified**. "Wired" is not tested; never claim a successful local compile without a real build and 4/4 PNG result.
- Note: true graphite theme is supported; 4 views verified in 2.77s.
- Shared router: `skellyruno/skellcore-vst-template/tools/quick4_projects.py`.
- Shared policy and rollout: `skellyruno/skellcore-vst-template/docs/PLUGIN_QUICK4_ROLLOUT.md`.
- Use original plugin source, pinned JUCE/SkellCore libraries, Xvfb, and a writable local build directory; use `--jobs 1` in low-RAM containers. Record commit SHA, output screenshots and build status.
- UI screenshot verification is **separate** from Windows x64 VST3 compile, DSP/latency/CPU tests, actual FL Studio host validation, and release packaging. Do not remove release validation or infer VST3 success from screenshots.
- Default is **four** frames: main, real controls/preset, real active state, real alternate supported skin/state. A selected ComboBox is not an open menu. Don't invent a new skin.


## Quick4 repository standard (staged adoption)

Use the pinned Quick4 revision in `.quick4/project.json` and the [shared Quick4 standard](https://github.com/skellyruno/quick4/blob/e805e0724ac71ddf58d048eaf4817a8f5660dc99/docs/REPOSITORY_STANDARD.md). Run `python /local/quick4/quick4.py --quick4-tool repo_contract --project . --juce /local/verified/juce --build /local/offline-build`. Resolve all findings, reuse exact cached dependencies and run the appropriate native renderer, inspect/fix/recapture actual scenes, and retain DSP, preset, timing and Windows/FL Studio evidence. Preserve existing project-specific instructions, approved UIs, automation IDs, states and production workflows. A staged contract is not a passed build or release; never merge unverified changes.
