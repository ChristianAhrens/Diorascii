# Conventions

## Code

- C++20, `CMAKE_CXX_EXTENSIONS OFF`, warnings on (`-Wall -Wextra -Wpedantic`, `/W4 /utf-8`); **no
  warnings** are tolerated in project code. Namespace `dio`. Headers include what they use:
  macOS's compiler hides missing includes that GCC reports (`<cmath>` for `std::fabs` broke the
  Fedora build), so every file includes the standard headers it uses directly.
- Deterministic core: randomness only through `Rng` seeded by the world; no wall clock, no
  threads, no I/O in `src/core`.
- Prefer data over code: new creatures and scenes are `.sprite`/`.scene` files; add a C++
  behavior only when no existing one fits, and register it in the table in `world.cpp`.
- Platform code is isolated per file (`terminal_posix.cpp`, `terminal_win.cpp`); shared logic is pure
  functions (`encodeFrame`, `Ambience::render`) so it is testable.
- Match the surrounding style: terse comments that explain why, `kName` constants, early returns.

## Documentation (Doxygen)

- The owner expects **full Doxygen documentation from the start**: every class, struct, enum,
  enum value, function, member and constant in headers, plus helper functions in `.cpp` files,
  and an `@file` + `@brief` at the top of every source file. Each field gets its own `///`.
  Missing it once led to a full-history rewrite.
- `Doxyfile` reads `README.md` and `src` (main page = README; `*/docs/*` is excluded, so these
  AI docs are not part of the generated site). `cmake --build <dir> --target docs` runs it.
- The user-facing formats (sprite keys, scene headers, behaviors, CLI) are documented in the
  root README; **any new sprite key, scene header, behavior, scene, key binding or CLI option
  must be added there and to `CHANGELOG.md` in the same commit.**

## Tests

- `tests/test_main.cpp`: own tiny runner (`TEST(name)`, `CHECK(cond)`), registered in ctest as
  `diorascii_tests`, plus `diorascii_reports_version`. No test framework dependency.
- New behavior gets tests; the owner's sessions validated them by **mutation** (break the logic on
  purpose, confirm a test fails, restore). Tests that search for a seed must be bounded (an
  unbounded search once hung).
- Every scene is exercised at odd sizes down to 1x1 and at every hour; determinism per seed is
  asserted. A sprite lint test fails on colored blank cells without `solid: yes`.
- Sound is tested by measured levels (RMS/peak) and structure, not by listening - see below.
- **Golden sound values** (2026-11-13): `ambience_stereo_output_matches_the_golden_values_of_every_scene` pins the RMS of each channel in ten
  0.2 s windows for all six scenes, calm and with their second catastrophe (12 cases, table in `tests/ambience_golden.inc`), compared with a
  tolerance of 8 % (`kGoldenTolerance`) because libm and fused multiply-add differ between platforms: Linux/GCC matches to 0.2 %, but the macOS and Windows CI runs differ by up to 4.5 % in single windows (a bit-exact hash or a tight bound fails there; the loose bound was set from the CI logs, the platforms themselves were not run locally). Regenerate only for a change
  that is meant to alter sound: `diorascii_tests --print-golden > tests/ambience_golden.inc`, and say so in the commit message. To prove a refactor
  moved nothing on one machine, `diorascii_tests --dump-golden FILE` writes the raw samples; compare the files from before and after with `cmp`.
  A second case, `leaving_and_re_entering_the_forest_...` (`tests/ambience_golden_switch.inc`, RMS per second over 24 s), pins a forest storm that is left while the thunder rumbles
  and re-entered; its values were recorded from the synth *before* the forest chain was gated, so it proves the gate changed nothing audible and keeps the random draws in step.

## Art conventions

- All art is original; never trace or paste from asciiquarium or its ports.
- `--gallery` prints every sprite for review; `--dump N --scene X --seed S` renders a scene as text.
- Animals must contrast with their backdrop in `full` style (see `backing`, `contrast`); the forest
  deer is bright tan, the rabbit light grey, the duck white because dark browns vanished at dusk.
- Aquarium restraint: the owner found the first version too busy; keep populations moderate and
  speeds slow. Bubbles are small and dim (a big `O` reads as a hole).
- Filled silhouettes for small animals were tried and rejected (featureless blocks).
- Sprite `facing:` states the direction the art points; getting it wrong makes animals swim
  backwards (the whale was fixed by `facing: left`).
- Check new scenes in all three styles and with day/night.

## Sound design

Every sound is synthesized. The owner approves by ear; the assistant cannot hear, so state that
levels were only measured. Accumulated preferences from the forest iterations:

- Calm wind: soft, low-passed, slow irregular swells, quiet. Not surf-like, not "microphone in
  wind", no band-pass whistle, nothing in the 400 Hz-2.6 kHz range with fast flicker (it crackles).
  2026-12-23 (owner, after `--sound`): still too present, like a light sea breeze; wanted "a very soft, muffled, humming hiss".
  Now the calm case alone (scaled by `1 - rain_`) has a lower cutoff (-45 %), -35 % level and a faint 95 Hz resonance (the hum).
- Storm wind: deeper and about three times stronger with rain; the owner called the rain+wind
  case "perfect" (before 2026-12-23) - the storm wind is unchanged by the 2026-12-23 softening; the rain it sits in is not (next entry).
- Rain (2026-12-23, owner): "way too bright and loud". Now a 1.2 kHz low-passed body, a patter of single drops (the noise cubed, low-passed at 900 Hz)
  and a trace of hiss; centroid 8.8 kHz to 0.7 kHz, about 8 dB quieter in RMS (measured only). This changes the storm's rain on purpose.
- Thunder: starts as the cloud approaches (rumble and distant claps), strikes sound immediately
  (30-100 ms after the flash). 2026-12-23 (owner): the crack sounded like "8-bit sampled electrical crackling" and the rumble's first
  part was disconnected from it. Now the crack is bright noise (500 Hz to 3.5 kHz) with a 0.3 ms attack, 12 ms decay and four random
  sub-bursts (the tearing of the air; times from `fxRng_`), the rumble follows after 80 ms (was 320) through a "crackle" (noise 400 Hz to 4 kHz in
  five decaying bursts over about a second), and far claps get the crackle at 35 % with a softer, darker crack. Measured: strike centroid
  4.4 kHz, first 400 ms of the rumble 1.2 kHz centroid (was 92 Hz). Lightning in nature is a very distinct crack, not a click train: keep it noise, not resonators.
- Flood (2026-12-23, owner): "too much unmodulated white noise". Now the 190 Hz roar surges (0.23 and 0.57 Hz, per speaker phase) and a gurgling band of 190-480 Hz
  with irregular modulation sits above it; nothing above about 500 Hz.
- Desert calm: barely audible. Moon: only a faint ground drone. Mountains: no chiming birds
  (sounded like a cellphone); an eagle cry every 15-35 s and a woodpecker every 15-35 s, by day,
  silenced in a snowstorm; avalanche = roar plus crackle at the break and thumps/clicks while it
  rolls; a stream must not sound like "brushing" (low-passed, rippled).
- Multichannel (2026-11-13): positions are azimuth in degrees (+ to the right) and elevation; a sound that
  has a place goes through `Spatializer`/`SpatialVoice`, never through a hand-written pan. Gains are constant power; test levels and directions
  (which speakers get the energy), not timbre. Bed sounds get one independent noise chain per full-range speaker (see the plan, section 3.6; applied since
  2026-11-14, see `architecture.md`): a new continuous sound runs `for ch < chains_` with `chainRng(ch)`, skips chains that are not `live`, and is classed as bed; a discrete event or tone
  is a voice and plays on chains 0 and 1 until it is placed. Never draw a chain-0/1 noise from anywhere but `rng_`, and never from `rng_` for chain 2 and up.
- Every audible term of the mix belongs to a sound of `core/sounds.h` and is multiplied by its `gate(id)`, as the leftmost factor, so that the output stays bit
  for bit the same. A new sound needs an id, the gate, its audition setup and, if it runs on a random timer, a trigger: follow the checklist in
  [sound-audition.md](sound-audition.md#adding-or-splitting-a-sound).
- Noise level is sample-rate independent (`noiseScale_`); quote levels at 48 kHz.
- Thunder/flash counters must not trigger on world rebuild or when sound is switched on mid-storm
  (the first counter value is the baseline).
- Tuned values are single constants; report which knob you changed and in which direction.
- Sandworm and kraken (2026-11-09, by the owner's ears): bellow (deep, trumpeting) and avalanche squeal
  accepted; the first crunch "sounded like a shot" (one sharp, decaying burst plus a deep thump), so
  an event sound is now a series of soft bites with no sharp start; both worm sounds were too loud at
  first and were halved; keep event sounds well below the storm sounds. Fundamentals below about
  100 Hz are inaudible on small speakers: put the energy in harmonics above 150 Hz.
- Train (2026-11-09, owner): the first version ticked (high band-passed clicks); a metro is two low, woody knocks (noise below ~1.3 kHz plus a ~100 Hz thump) every 0.64 s, 0.21 s apart, over a quiet rumble. A test finds the onsets in the output and checks the short-long rhythm.
- Second catastrophes (2026-11-10, measured only): `menace` sets the level of the hiss, rush, rotor and roars; keep it
  below about 0.3 RMS (the storms), and the calm-to-menace ratio at least 1.5 at 48 kHz (the hiss does not exist at
  8 kHz). Event cracks (shots) are noise bursts of 12 ms over a 150 Hz thump, no sharper than the thunder snap.
- A sound that has a place gets it from the world, not from the synth's own dice: a continuous source is an `Emitter` (`World::emitter`), a one-off is a `SoundEvent` (`World::emit` at the place where the counter ticks). Positions are stage units (see `architecture.md`); never
  re-derive them from cells in the audio code. Every new counter that triggers a sound gets an event with the causing entity's position, and a test that checks the position against that entity.
- A converted scene's sounds come in two kinds: bed (per chain, trimmed, drifting) and placed (a `Place`: mono voice or weighted noise, from the world's emitter or event). A placed mono sound is scaled by `kStereoRef`; send bass only through a place's `lfeSend`
  (the synth drops it in layouts without LFE). Prove a conversion keeps the stereo sound: with every emitter at the centre the golden values must hold (within the tolerance); a deliberate difference is re-baselined and said in the commit message.
- A placed sound leaves the front pair of a room by design, so a test that compares a layout's front left and right, or a single speaker, with the stereo synth must use parameters with nothing placed (`placedFreeParams()`: the forest's wind and rain by day). The scale of a placed mono sound is `stereoRef_` (sqrt(2), but 1 for a single speaker).
- Events before parameters: a frontend pushes the frame's sound events into the output **before** it stores the frame's parameters, because a sound that a counter starts takes its place from the latest event.
- A new `AmbientParams` field needs nothing in the audio backends: they copy the whole struct through a `Seqlock`
  (since 2026-11-14, finding F-19). Keep `AmbientParams` trivially copyable (no pointers, strings or containers).

## Changelog and commit messages

- Keep a Changelog format; entries are sentences starting with "Added/Changed/Fixed ...". New work
  goes under `## [Unreleased]`; the pin commit is named `Pin vX.Y.Z for release`.
- Commit subjects are imperative, no trailing period ("Add the mountain scene"). One commit per
  coherent change; per-scene commits for soundscapes; docs/README updates in the commit that
  needs them or a dedicated documentation commit. No attribution trailer (see guardrails).
- Each commit must build warning-free and pass its tests when checked out alone (the owner's
  sessions verified this in temporary `git worktree`s).
