# Conventions

## Code

- C++20, `CMAKE_CXX_EXTENSIONS OFF`, warnings on (`-Wall -Wextra -Wpedantic`, `/W4 /utf-8`); **no
  warnings** are tolerated in project code. Namespace `dio`. Headers include what they use:
  macOS's compiler hides missing includes that GCC reports (`<cmath>` for `std::fabs` broke the
  Fedora build), so every file includes the standard headers it uses directly.
- Deterministic core: randomness only through `Rng` seeded by the world; no wall clock, no
  threads, no I/O in `src/core`.
- **One random draw per statement, or in an explicit order.** The arguments of a call and the operands of `*` or `+` are evaluated in no fixed order (clang left to right, GCC and MSVC
  often right to left), so `f(rng.range(a, b), rng.range(c, d))` or `rng.range(a, b) * (rng.chance(p) ? 1 : -1)` gives a different sound on each compiler. Draw into named locals, in the
  order wanted. (The sound's golden tables are exact to a few percent on every platform only if the draws agree; a Linux CI failure of the scene-change golden came from this.) The
  world's particle effects (`spawnEffect(..., rng_.range(), ..., rng_.range())` in `world.cpp`, `city.cpp` and `disasters.cpp`) had the pattern too, so a seed gave a different picture on
  each compiler; they were fixed the same way (the dumps of 144 runs are bit for bit the same as before on macOS). Fine: a ternary (one branch runs), a braced initializer list (its order
  is fixed), `&&` and `,` operators, and separate statements.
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

## Pictures (README, manual, project page)

The pictures in `Resources/` (`Diorascii_<Name>_<Day|Night>.png`, the stills; `.mp4`, the clips of the project page) can be made in two ways, and
a page should not mix them: from screen recordings of a terminal (`scripts/process-screengrabs.sh`, needs the owner's recordings), or **rendered from the
simulation, which an AI collaborator can do alone: `scripts/render-stills.sh`** (macOS only; needs `magick`, and `ffmpeg` for clips).

- `scripts/render-stills.sh stills [scene...]` writes the two stills of every scene named (all seven by default); `scripts/render-stills.sh video
  <scene> <day|night>` writes a 10 s clip with the scene's action at 5 s. The script builds `diorascii_core`, compiles `tools/render/render_frames.mm`
  (the renderer: runs a `World` headless and draws its `Frame` in Menlo, 12x24 pixels a cell; usable alone for a picture at a chosen second, or with an
  action or catastrophe, see its header) and gives the stills the rounded corners and shadow that the recordings' stills have.
- It is deterministic: seed 4 at 8 s, 100x40 cells (the fireplace: seed 7 at 4 s). The same command on an unchanged scene reproduces the files byte for
  byte (checked for the fireplace stills and clip), so re-running it shows in `git status` what a change did to the pictures.
- **Re-render after every visible change to a scene** (new sprites, colors, a new scene, a changed decoration) and look at the result
  (`Read` on a PNG shows it): the tool draws what the core produces, it cannot judge it. A new scene needs its name in the script's default list, the README
  and manual tables (`Resources/...` rows), and, for the project page, a button in `pages/index.html` and a clip.
- What it can not show: the look in a real terminal (font, cell shape, the 16 and 256 color styles, the Linux console); say so when the pictures are
  new. The `terminal` and `mono` styles can be rendered with the tool's style argument, for review only.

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
- Aquarium (2026-12-23, owner, after `--sound`): "mostly silent, only bubbling". The wind-like water bed is gone; bubbles and nibbles were fine and are unchanged; glints
  are the bed in all layouts. Whale: "like a castle ghost" (it was a nearly pure low sine); now a humpback-style phrase, built from what the literature gives (units with
  harmonics, subharmonics and a moving formant, mostly 100-4000 Hz; phrases of seconds). Kraken: a lion's growl, far lower (lion roars: F0 about 36-81 Hz, harshness from
  subharmonics and chaotic pulses; the formants here are my own guess, none are published for lions). Bite: "like fangs snapping", not a rubber duck. Submarine: the
  distinct sound is the low propeller thrum (blade-rate lines plus cavitation), the accompanying sounds are sonar pings, hull creaks, pumps and clanks, not bubbles (the shaft and
  ping numbers are my own design choices). Do not make any of these bright: the whole sea is under water and the owner called the earlier ones too high-pitched.
- Second round (2026-12-23, owner): the strike sounded "like a stick falling" (a short, band-limited noise burst is a knock): it is now broadband (350 Hz to
  11 kHz, centroid 7 kHz) over a low body, a 30 ms first crack and eight ripping sub-bursts over half a second (decay 340 ms). The whale was "a bad synthesized, cut-off
  trumpet" (a steady bright harmonic stack with a hard edge): now darker (900 Hz low-pass, harmonics fall as k^-1.6, formant 220-420 Hz), breathier, with a slow
  wobble in the pitch and a squared-sine swell at both ends. In `sub-machinery` the creak was a gliding sine ("the old whale") and the clank had sine partials ("a
  bell"): the creak is now stick-slip clicks ringing a low resonance (noise, no tone) and the clank a dull noise thunk with a low body. Rule: nothing in the submarine
  or the kraken may be a plain sine glide or a ring of sine partials; they sound like a whale and a bell.
- Third round (2026-12-24, owner, with reference recordings; the files are not in the repository, measurements only): the strike "still like a stick breaking", the whale "a muffled
  horn". Measured from the owner's recordings: **strike** = a tick, a crackle building over about 150 ms, a plateau of pink noise (equal power per octave from 250 Hz to 8 kHz)
  for about 0.6 s at -11 dB RMS, then a decay of about 9 dB a second over 3 s while the high end goes first (centroid 2 kHz to 400 Hz). **Whale** = a nearly pure tone
  (harmonics 35-45 dB down, no vibrato), 215 Hz gliding to 150 Hz, or 160 to 135 to 165 Hz, a unit of about 3 s with a 1.5 s swell and a faster fade, units 3 s apart, and a faint
  reverberant tail. **Gulp** = a 1 ms broadband click, then four nearly pure glugs at 250-400 Hz whose pitch sinks (760 Hz to 250 Hz over 150 ms; 360 to 130; a faint one; one that climbs
  260 to 375), the first swelling over 70 ms. The earlier rounds' "researched" bright harmonic whale was wrong for this ear: trust the owner's recordings over the literature, and
  measure a recording the same way as the synth (`analyze` harness idea: octave bands, pitch track, level timeline) before guessing. Not reproduced: the whale's reverberant tail.
- Fourth round (2026-12-24, owner): "far-thunder and strike-rumble must be adapted to the new, good strike". The strike is a roar (ramp, plateau, long decay with the highs
  going first); so now a far clap is the same roar from afar (0.4 s build, 1 s hold, 7 dB a second decay, dark: two stages at 1.3 kHz, `farLow_`) and a strike's rumble sits 7 dB under
  the roar, follows it closely (swells at 0.08, +0.4-0.9 and +1.1-2.0 s, fade 0.9 per second) and takes over as the highs fade. Measured: strike with its rumble holds -9 dB per
  half second for a second and then sinks about 8 dB a second, like the recording. The strike itself is unchanged.
- Desert wind and sand (2026-12-24, owner, with a recording of sand and wind; the file is not in the repository): measured, the wind is a thin howl, noise through a narrow
  resonance that drifts between 420 and 580 Hz with the gusts (partials 30-50 dB down, so close to a pure whistle, on a quiet floor of about -33 dB RMS and gusts to -20), and the sand
  a bright hiss (most energy at 4-16 kHz) that is always there, faintly, and swells for several seconds at a time to the howl's level. Now: a state-variable resonance (Q about 7)
  at 420-570 Hz (higher in a sandstorm) over a soft 220 Hz body (the bass channel has it), and a sand hiss with a faint permanent trace (0.1 times the gust). The calm wind is 5 dB louder
  (-32 dB RMS), the storm wind about 1 dB louder. The forest keeps its "no band-pass whistle" rule: that was for the forest.
- Sandworm (2026-12-24, owner, with the soundtrack of a video of Shai-Hulud sounds from Dune; the file is not in the repository, and the sounds in it are the film's):
  measured over 62 s: a loud, continuous sub-bass drone, nearly all its energy below 125 Hz, with tonal lines that wander (22, 25, 40-44, 77-88 Hz; one at 42-44 Hz holds for tens of
  seconds), harmonics 5-15 dB down to about 180 Hz, a rough tremble of 17-34 Hz (depth 0.3-0.4) and slow swells of 0.4-4 Hz, and now and then a passage that moves up to 100-180 Hz.
  No separate bellows or chewing in it. Now: the growl has a drone (`wormPhase_`: 22-50 Hz, five harmonics, a 14-28 Hz tremble) over the old noise; the bellow reaches 86 Hz,
  has a fourth harmonic, a tremble that varies between 18 and 34 Hz and a 600 Hz low-pass (was 420). The chewing is unchanged (nothing in the recording to follow).
- Worm chewing (2026-12-26, owner, with a recording of a monster biting; the file is not in the repository): measured over 6 s: wet chomps of 250-350 ms, each swelling over about
  100 ms and fading over about 100 ms into squelchy tails, 0.3-1 s apart, the big ones with two or three crunches inside; energy at 250 Hz to 1 kHz (centroid 700-1100 Hz), -11 dB at 1-2 kHz,
  -21 dB at 2-4 kHz and next to nothing above 4 kHz; very gritty, with fast flutter in the envelope. Now: four to six chomps 0.2-0.4 s apart that ease off, each a 70 ms swell and a
  60 ms-constant fade (`grit`: two sines at 61 and 37 Hz), noise through three low-pass stages at 800 Hz (a single stage at 3 kHz stays far too bright: one pole is only 14 dB
  down at Nyquist). The chew's sub-125 Hz part is 8 dB stronger than in the recording.
- Levels and a second round on the sounds (2026-12-30, owner): rain 3 dB, desert wind 4 dB, desert sand 12 dB, mountains wind 3 dB and mountains ice 8 dB quieter (relative levels of sounds
  that share a scene are worth listening to side by side: sand and ice are bright, so equal RMS sounds louder). Far thunder uses the strike's crack (the same pink noise, tick and build-up, but
  darker, shorter and softer: `farPink_`) and its rumble is 8 dB lower; the rifle shot is the strike's tick and a 16 ms burst of the same bright pink noise and nothing else. City: the lizard's
  roar is the worm's drone (34-86 Hz, falling in the tail) over throat noise, and it dies away over 1.5 s; the screech is a frequency-modulated, jittering, hissing cry that climbs to about
  2.3 kHz and drops away in 1 s (it was a sung glide that sounded like a moan); the flames are the rush chopped by an uneven ripping (about 160 Hz) with a bright plasma hiss and zaps.
  Measured only.
- Forest wind (2026-12-30, owner: "still a bit too loud"): its level followed the gusts squared (a swing of 4: 0.3 to 1.2), so the gusts' peaks stuck out; now 0.45 to 0.85 (a swing of 1.9) and
  lower: the calm wind 3 dB quieter, the storm's wind 2.3 dB (its peaks 5.6 dB).
- Yeti shout and snowstorm (2026-12-30, owner: "more like a shout than a moan", then "too high, weird for a creature like that"; "snow storm a bit less loud", then "the wind and ice are too loud,
  mainly because the loudness modulation that makes the gusts audible produces too strong peaks"): the yeti's cry is short (0.7-1.1 s, was 1.3-2 s), struck at once, starts at 125 Hz and falls to
  62 Hz (first tried at 260 Hz: a man's shout), the twelve lowest harmonics are weighted by two deep vowel formants (450 and 800 Hz), with pitch jitter and a little breath; centroid 470 Hz.
  The mountains' gusts now move the wind's level over a range of 1.6 (0.55 to 0.9, was 3.3: 0.35 to 1.15) and its cutoff over 380-600 Hz (was 300-660 Hz), the ice's hiss by 1.7 (was 3) and
  both are lower: the storm's wind peaks 2.5 dB lower (RMS 2 dB), the calm wind 3 dB, the ice 6 dB. A level that follows the gusts needs its swing to stay small, or its peaks are what is heard.
- Yeti and monster roars (2026-12-29, owner: "adapt them to the worm recording"): the same character as the worm's bellow: a deep rough tone with stronger harmonics (a fourth
  was added; the third is 0.8 instead of 0.5), a slow pitch wander of 4 % and the uneven tremble of 18-34 times a second (`menaceTrem_`), level 0.13 instead of 0.14. Pitch ranges are
  as before (yeti 96-146 Hz, lizard 58-108 Hz). The winged monster's screech is unchanged. Measured only.
- Fireplace (2027-01-01, owner, with a recording of a fire in the day mode; the file is not in the repository): measured, see architecture "Fireplace sound" for the numbers. The owner asked for
  the recording as orientation only, for objects where meaningful and beds or atmos where required, and for custom sounds for the action and the catastrophe. By day crackle and flame hiss; at night
  only embers, so no hiss. Tools used: an offline render of the scene (world stepped at 20 Hz into the synth, scripted action and catastrophe) and an analyser (third-octave power, octave bands of the quietest
  frames, a crackle detector on the high-passed 1 ms envelope: onsets 4 times over a running 30th percentile, gaps, decay, centroid), run on the recording and on the render. Keep comparing like with like.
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
