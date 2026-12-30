# Sound audition: playing single sounds for sound-design tuning

Added 2026-12-07. A development tool in the terminal program: `--list-sounds` prints every synthesized
sound, `--sound LIST` plays a selection once through the app's own stereo or immersive output and
exits. The options and their defaults are documented in the root
[README](../../README.md) ("Tuning the sound design"); this file says how it works and what to keep
true when the synth changes.

## What the owner decided

- Every sound bed is a sound of its own; a playback is a composition of the selected sounds.
- One-shot playback. No interactive mode.
- Tuning the fade-ins is part of the job, hence `--fade-in`.
- Splitting sounds into finer parts is done as tuning calls for it.
- Later (not built) all sounds and beds may leave through dedicated channels of a large interface to
  an object-based renderer.

One composition holds sounds of one scene only, because the synth renders one scene at a time
(`AmbientParams::kind`). Mixing scenes would be a separate change.

## The parts

| Where | What |
|---|---|
| `src/core/sounds.h` | `SoundId` and `kSoundInfos`: name `scene.sound`, scene, kind, description. The source of the sound list |
| `src/core/ambience.*` | `setSoundOn` / `setAllSoundsOn` (muting), `trigger` (start a timer sound now) |
| `src/core/audition.*` | checks a request; levels, counters, places, conditions and default length per sound; prepares a synth |
| `src/audio/*` | `AudioOutput::setPrepare`: called on the synth once it has its layout, before its first block |
| `src/app/main.cpp` | `printSounds()`, `playSounds()` |

**Kinds**: `bed` is noise or tone per speaker, from everywhere; `object` is a mono voice that is then
placed; `diffuse` is noise per speaker weighted towards a place; `mixed` has an object and a diffuse
part.

**Muting.** All sounds are on unless a tool says otherwise. A silenced sound is still computed and makes
the same random draws; only its contribution is dropped, by a factor `gate(id)` of 1 or 0, before the
soft clipper (so the LFE channel follows). Sounds that share voices carry their id: the bubble slots
serve bubbles, nibbles and the submarine's gas, the roar generator serves the monster's roar and the
screech.

**Audition.** `Audition::prepare` silences all other sounds, runs an unheard warm-up (60 s of audio, so
that the slowest level, a 12 s time constant, has arrived; a single frame with fade-in), hands over the
places of the one-off sounds and calls `Ambience::trigger` for those that otherwise wait for a random
timer. Counter-started sounds need no trigger: the returned parameters have the counter one step above
the warm-up's. A triggered sound happens once (its timer is held afterwards, with the same random
draws); bubbles stay a stream. With fade-in, sounds that need their level first (whale, bellow, roars,
far thunder) start as late as in the app.

**Playback.** `playSounds()` rebuilds the output's synth with the asked seed (default 1), prepares it,
starts the output as the app does, waits, sets the volume to 0 and stops a second later. It does not
follow a change of output while it plays.

## Adding or splitting a sound

All in one commit:

1. A `SoundId` and its row in `kSoundInfos`.
2. `gate(id)` on every term it adds to the mix, as the **leftmost factor** (a term that is not a product
   is gated in a statement of its own), so that the compiler fuses multiplications and additions as
   before and the output stays bit for bit the same. Never gate an envelope that a condition or a
   random draw depends on.
3. In `audition.cpp`: what drives it (`drive()`), what it needs and how long it plays (`needsOf()`).
4. If it waits for a random timer: a case in `Ambience::trigger` and `holdIfOnce` where the timer plans
   the next one.

The tests catch most omissions: `with_every_sound_off_every_scene_is_exactly_silent` (a term without a
gate), `every_sound_can_be_heard_on_its_own` and `every_sound_is_heard_within_a_second_of_an_audition`.
A new timer sound belongs in the list of
`a_triggered_sound_starts_at_once_and_happens_once_whatever_the_seed`, which they do not replace: a
timer can fire by chance within the tested second.

To show that a change of the gating moved no sound, compare `diorascii_tests --dump-golden` before and
after with `cmp` (see [conventions.md](conventions.md)).

## Towards an external renderer

See [external-renderer-prep.md](external-renderer-prep.md). `SoundId` and the kinds are a first
classification of objects and beds, and the gated terms are where stems could be tapped. A sound is not
yet an output object: several instances share an id (four cars, ten bubble slots), and mixed sounds
have two parts. No stem buffers, output plan or metadata exist.

## Limits and what is unverified

- A sound played alone passes the soft clipper without the rest of the mix, so loud passages differ
  slightly from the same sound in the app.
- See finding F-28 in [findings.md](findings.md).
