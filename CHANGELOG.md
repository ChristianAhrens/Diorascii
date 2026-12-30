# Diorascii Changelog
All notable changes to Diorascii will be documented in this file.

The format is based on [Keep a Changelog](http://keepachangelog.com/en/1.0.0/)
and this project adheres to [Semantic Versioning](http://semver.org/spec/v2.0.0.html).

The latest released section is the single source of the version: CMake reads it, and a
release is only built when its tag matches it. The text of a section becomes the text of
the GitHub release (see "Releasing" in the README).

## [Unreleased]
### Added
- Added tools for sound design: `--list-sounds` prints every synthesized sound, and `--sound` plays any selection of one scene once through the app's stereo or immersive output, with options for length, level, place, night, storm and fade-in

### Changed
- The sandworm swallows a tornado that meets it instead of being thrown up by it, and grows by a quarter of its size for each one (up to 1.75 times); new sprite headers `swallows`, `swallow-growth` and `max-growth`
- Forest sound design, after listening: the calm wind is a very soft, muffled hum and hiss (a storm's wind is as it was); the rain is low-passed, a soft body with a patter of single drops and about 4 dB quieter; lightning is one sharp crack with no run-up, tearing on in a few sub-bursts, and the rumble now follows it through a bright crackle that grows darker, instead of starting after a gap (far claps get the same, softer and darker); the flood is a low roar that surges, with a gurgling band above it, and no longer a broadband hiss

- Aquarium sound design, after listening: the water bed that sounded like wind is gone, so the aquarium is nearly silent, with bubbles and glints of tiny bubbles (now also in stereo); the whale sings a phrase of several gliding, harmonic units instead of one ghostly tone; the kraken growls like a lion, only far lower, and its bite is the snap of fangs with a short growl; the submarine has the low thrum of its propeller, a low muffled hiss of gas, and a sonar ping, hull creaks and valve clanks instead of gas bubbles. The sound list changes: `aquarium.water` is removed, `aquarium.sub-rotor` is new and `aquarium.sub-bubbles` is now `aquarium.sub-machinery`

- Sound design, third round, shaped after recordings the owner supplied: lightning is a roar that builds over about 150 ms, holds for half a second and decays over about three seconds while the highs fade first (it was a short crack); the whale sings one or two long, almost pure moans that swell and glide between 135 and 215 Hz (it was a bright harmonic tone); the kraken's gulp is a click of the jaws and four muffled, sinking glugs (it was fang snaps)

- The far claps of thunder and the rumble that follows a strike now match the new lightning: a far clap is the same roar from a distance, dark and slower, and the rumble sits under the roar and takes over as its high end fades

- Desert sound design, shaped after a recording of sand and wind: the wind is a thin howl that drifts with the gusts, with a faint hiss of blown sand that swells now and then

- The sandworm's growl is a deep, rough drone with a tremble and the bellow reaches higher with stronger harmonics, shaped after a recording of sandworm sounds

- The sandworm's chewing is a series of wet, gritty chomps, shaped after a recording of a monster biting

- The yeti's and the lizard's roars share the sandworm's rough, trembling character

- Sound levels: forest rain, desert wind and sand, mountains wind and ice are quieter. Far thunder and the desert rifle shot use the lightning strike's crack, the city monster's roar is the worm's drone with a decaying tail, the winged monster screams instead of moaning, and the streams of fire rip

- The yeti shouts, deep, hoarse and short, instead of moaning, and the mountains' wind and ice are quieter, with gentler gusts
- `--size WxH` accepts only two positive whole numbers with nothing around them (for example `78x20`); a malformed size such as `78x`, `0x20` or `78x20abc` is now an error instead of being partly read.

### Fixed
- The Windows build compiles without warnings again.
- Reading the local time for the real-time mode is now thread safe.

## [1.4.0] 2026-11-17
### Added
- Immersive multichannel sound: on 5.1, 7.1 and Atmos-style layouts up to 9.1.6 (with height speakers) every scene's sound plays on all the speakers of your output, and each sound comes from where it happens: sirens move with their vehicles, lightning cracks where it strikes, bubbles rise all round you, an avalanche rolls down the slope. Stereo sounds as before. A layout your output cannot open steps down to a smaller one, and the sound follows a change of output while the app runs.
- 3D audio on AirPods and proper speaker layouts on macOS and Apple TV: the sound is handed to the system's audio renderer, which places the channels on the layout of your device (on macOS the one set in Audio MIDI Setup, 7.1.4 included) and gives AirPods the system's 3D audio. Checked on a Mac with AirPods Pro; not yet tried on a real Apple TV.
- A Sound menu entry with off, stereo and immersive (the default) in place of the on/off switch; the a key goes round the three. The menu's small print says what is playing, for example "Audio output: 7.1.4 on 2 channels (spatialized)". The option --audio-layout names the immersive layout for a test.
- The cycle mode, now the default: all scenes one after the other, each for one full day and night with a rare and a regular event, and a two-second crossfade (sound included) between them. Choosing the time of day or an event by hand, --user, the o key or the Mode entry end it.
- Passengers in the City: a train stops at the station and people get off and walk out.
- A user manual on the project page: installation first, then usage, the sound on each platform, the scenes and troubleshooting.
- Linux arm64 packages (.deb, .rpm, .tar.gz); the x64 files are now named Diorascii-x.y.z-Linux-x64.*.
- For custom scenes: the decor options jitter, chance and per-cols, alternative sprites (oak|oak_small|oak_tall) and two more sizes of tree for the City.

### Changed
- The City's trains fall silent while they stand at the station: the rumble follows their speed, the brakes squeal and the air hisses.
- The desert's oasis is different every time: the pond is small, medium or big and lies anywhere in the middle, with palms and reeds on its shore.
- The Linux text console starts in the terminal style, which it can show; an explicit --style still wins.
- The ambient sound uses 14 to 33 percent less CPU outside the forest, and a change of scene is never heard half applied.

### Fixed
- The whale of the aquarium missed its tail fin.
- The City always looked the same: the station, trees, bushes, flowers and zebra crossings now differ every time the scene is built.

## [1.3.0] 2026-11-11
### Added
- Added the City scene: skyscrapers in three rows up to 70% of the sky, with lit windows at night, a street with lamps, zebra crossings and traffic (cars, taxis, buses, trucks, cyclists) with rush hours at about 8:00 and 17:30, people, shops, a park, an elevated railway with a station and trains, planes coming in to land, and side streets where cars turn off the main road and others come in. `f` calls an ambulance through the streets, and `x` sets a skyscraper alight: a fire engine comes, and the burnt-out building is wrapped in scaffolding and renovated, or, when the fire gets out of hand, it spreads to a few more buildings that burn down and are rebuilt from the rubble
- Added the soundscape of the City: traffic, horns, the sirens of the ambulance and the fire engine, the metro's "klack-klack" of the trains, a faint jet for the planes and the crackle of the fire
- Added a second, less likely catastrophe to every scene: a poison-leaking submarine in the aquarium (it replaces the kraken one time in five), a flood in the forest, poachers in a helicopter in the desert, an abnormally large yeti in the mountains, a fight between a giant lizard and a winged monster in the city and a big meteor on the moon, each with its own sounds. `x` still picks by the scene's odds, `X` (or the menu entry *Other rare event*, or `--rare-other N` with `--dump`) summons the second one
- Added a day cycle to the moon: a large sun stands high in the sky by lunar day, over a slightly lighter grey ground, and the earth rises by night over a darker one
- Added a *real time* mode for the time of day (last in the `t` and menu list, or `--realtime`): the day, dusk, night and dawn of the scenes follow the clock of the computer Diorascii runs on, in the terminal program and on tvOS
- Added sounds for the kraken's catch, the sandworm (a deep bellow and chewing) and avalanches (a muffled squeal), and a tongue to the sandworm that lashes out at the animals ahead of it
- Added the version and the copyright to the bottom of the menu
- Added installers to the release: a Windows setup `.exe` (Inno Setup) that installs to Program Files, adds `diorascii` to the PATH for cmd and PowerShell, can be uninstalled from *Installed apps* and upgrades an older install in place, and `.deb` and `.rpm` packages for Linux that install `/usr/bin/diorascii`, so that it is in the PATH, and are upgraded and removed by the package manager. The CI workflows build them on every push, the Windows one also installs, upgrades and uninstalls the setup as a test
- Added `scripts/process-screengrabs.sh`, which turns raw screen recordings of the terminal into the cropped clips of the project page and the stills of the README
- Added the City and the moon's day and night to the README screenshots and the project page (a new scene button; the day and night toggle works for the moon as well)
- Added to the data format for custom scenes: the scene action `summon <sprite>`, the scene keys `city`, `skyline` and `avenues`, the habitat `rail`, the sprite headers `feet-rows`, `traffic`, `turns`, `rush`, `strike-mode` (`centre`, `sweep`, `devour`), `strike-reach` and `lash-shot`, and the behaviors `drive`, `engine`, `blaze`, `leak`, `flood`, `poach`, `maul`, `clash` and `asteroid`

### Changed
- Changed the macOS release asset from a disk image to an installer package, `Diorascii-x.y.z-macOS.pkg`, which installs `diorascii` into `/usr/local/bin`; `scripts/package-macos.sh` signs the binary with the Developer ID Application identity and the package with the Developer ID Installer one, notarizes and staples it (ad hoc and unsigned on CI as before), and takes the version from the changelog
- Changed the catastrophes of the kraken, the sandworm and the alien on the moon to hit one animal or object after the other where they reach it (up to three tentacles, the tongue, the sweep over the flagpole and the rover) instead of everything at once when they are in the middle of the screen
- Changed the sun and the moon of the aquarium, forest, desert and mountains from 5x3 to 8x5 cells, so that they read as discs, and the clouds of the forest, desert and mountains to come in two sizes
- Changed all screenshots and clips of the README and the project page to new recordings made with the current scenes

### Fixed
- Fixed the stars staying bright in a night-time sandstorm (or rain): clouds and dust now hide them
- Fixed the desert sandstorm lighting the scene up at night: the dust now takes on the time of day

## [1.2.0] 2026-11-08
### Added
- Added a first tvOS app: the five scenes on the Apple TV, steered with the Siri Remote (swipe left and right to switch scene, up for the time of day, down for the sound, click for the scene's action, hold the click for the menu, Play/Pause to pause), with the sound synthesized and played through AVSampleBufferAudioRenderer, a hint about the menu on the first launches and a menu without a Quit entry. A keyboard works as well. It is generated entirely by CMake (`-G Xcode -DCMAKE_SYSTEM_NAME=tvOS`, see the README) and is not part of the release archives
- Added `scripts/package-tvos.sh`, which builds, signs, validates and uploads the tvOS app to App Store Connect
- Added the draft app icon art and Top Shelf images for tvOS in `Resources/Icon`, and `tvOS/make_rasters.sh` to render them
- Added `--mute` to start the terminal program without sound
- Added PRIVACY.md: Diorascii collects no data, in the terminal program, in the tvOS app and on the project page

### Changed
- Changed the ambient sound to be on by default, in the terminal program as on tvOS; `--mute` starts without it, and the `a` key and the menu still switch it. A machine without a sound device stays silent without a message unless `--audio` is given
- Changed the interactive logic (scene, menu, style, time of day, pause, sound request) to live in a shared `Session` class, which the terminal program and the tvOS app both drive
- Changed the build to skip the terminal program and the tests on tvOS and iOS (`DIORASCII_TERMINAL`)

### Fixed
- Fixed `scripts/package-macos.sh` leaving the release version in the build directory shared with `scripts/build.sh`, so that later local builds reported it; it now builds in `build/package-macos`

## [1.1.1] 2026-11-08
### Added
- Added the Mountains scene, which uses the whole height of the terminal: a meadow with a stream, a forest belt, bare rock and snow on the peaks, and the sky above. The ground is a mountain range with a different set of peaks every run; the tree line and snow line wobble, the far flanks lie in shadow, and the sun and moon set behind the ridges
- Added mountain wildlife that keeps to its own zone: eagles soar across the sky and swoop down as far as the rock, goats leap along the rocky and snowy ledges, deer and small birds live in the meadow and the forest, and bears stroll there and hunt the deer
- Added the snowstorm (`f`): icy wind sweeps snow across the whole screen and turns the scene into a whiteout
- Added the avalanche (the rare event, `x`): the snow cracks high on a flank, then a powder cloud rips down the mountainside through the rock and the forest into the stream, burying trees, bushes and animals; its swath fades after a while and what was buried comes back
- Added mountains soundscape: alpine wind, a gurgling stream, the occasional cry of an eagle and drumming of a woodpecker by day, a howling icy wind in a snowstorm, and the cracking, rumbling and roar of an avalanche, which crackles and thumps as it breaks loose and as it knocks down trees on its way
- Added scene keys `mountains`, `peak-height`, `treeline`, `snowline`, `forest-colors`, `rock-colors`, `snow-colors` and `forest-glyphs`, `rock-glyphs`, `snow-glyphs`; sprite keys `zone`, `fall` and `density`; behaviors `ledge`, `soar` and `avalanche`
- Added a Mountains button and clips to the project page, and screenshots of every scene by day and by night to the README

### Changed
- Changed the background clips of the project page to show only the terminal, without the window border, and to be smaller (20 frames per second, 1920 pixels wide)

### Fixed

## [1.1.0] 2026-11-08
### Added
- Added CHANGELOG.md, which also provides the version for CMake and the text of the GitHub release
- Added ambient sound, synthesized at run time without audio recordings, played through the vendored miniaudio (playback only, no runtime dependencies); off by default, switched on with `--audio`, the `a` key or the menu, and silent without a sound device
- Added forest soundscape: soft wind in the trees with slow gusts that deepens in a storm, rain, night crickets, distant rumbling and far-off claps as a thundercloud approaches, and a sharp crack with rolling thunder at every lightning strike
- Added aquarium soundscape: a deep underwater hum, rising bubbles, a blip for every flake of food a fish eats, the song of a passing whale and the growl of the kraken
- Added desert soundscape: a barely audible dry wind and a few night crickets, a howling sandstorm with the hiss of blown sand, the turning roar of a tornado and the sandworm's growl in the ground
- Added moon soundscape: a faint deep drone felt through the ground, meteor strikes that thud up out of the ground with debris pattering down, and an eerie warble for the alien
- Added Linux text console color mode (`--console`), picked automatically on `TERM=linux`, also from inside tmux
- Added miniaudio credit to the README

### Changed
- Changed the version to be read by CMake from the latest released section of CHANGELOG.md; builds not made from a release tag report it with a `-dev` suffix
- Changed the release workflow to use the changelog section of the tag as GitHub release text and to refuse tags that do not match the changelog

### Fixed
- Fixed the look on the Linux text console, where 256-color output turned the backdrops into loud solid color bands
- Fixed the aquarium whale swimming tail first

## [1.0.0] 2026-11-07
### Added
- Added Diorascii as one small, self-contained C++20 binary without runtime dependencies for macOS (universal disk image), Linux and Windows
- Added truecolor output with automatic 256-color fallback
- Added animated aquarium scene with shoals of fish, jellyfish, eels, crabs, seaweed, a shark that hunts, passing whales and ships, and a castle and coral on the sea bed
- Added forest scene with a river, pines, oaks, bushes and flowers, deer, rabbits, ducks, birds, butterflies, fireflies and an eagle now and then, and rain
- Added desert scene with dunes, pyramids, an oasis with palms, camel caravans, herds of wild horses, bouncing gazelles, vultures, bats and a lion that hunts
- Added moon scene with a lander, a flag, a rover, rocks and the Earth in the sky
- Added per-scene actions on `f`: feed the fish, make it rain, bring a sandstorm or a tornado, and strike the moon with a meteorite that digs a crater, wrecks what stands there and throws up dust that settles again
- Added day and night cycle with a sun and a moon crossing the sky, sunrise and sunset glow, stars and creatures of the day or the night, with most animals sleeping at night (`t` and `--hour` set the time of day)
- Added herds that move together and hunting chases between predators and prey
- Added scheduled events per scene (an eagle, a lion, a shark, a ship, a whale, a meteor)
- Added rare catastrophes in every scene that wipe out life and let it come back later: the kraken, a thunderstorm with lightning, the sandworm and the alien (`x` summons one)
- Added render styles: full color, terminal colors (16 ANSI colors on the terminal's own background) and monochrome (`c` and `--style`)
- Added ASCII menu for scene, style, time of day, info line, the scene's action, the rare event, resume and quit, driven by abstract actions so any input device can use it
- Added data-driven sprite and scene formats (`.sprite`, `.scene`), embedded at build time and extendable or overridable with `--assets`
- Added command line options `--scene`, `--list-scenes`, `--style`, `--hour`, `--assets`, `--gallery` for art review, and headless `--dump` with `--act` and `--rare` for scripted output
- Added unit test suite run by ctest
- Added Doxygen API documentation and a project page, deployed to GitHub Pages
- Added Linux, macOS and Windows CI workflows
- Added release workflow for `x.y.z` tags that builds, tests and packages all three platforms and publishes the release only when all of them passed
- Added macOS packaging script with Developer ID signing and notarization, falling back to an ad-hoc signature
- Added README with credits, download table and format documentation, under the MIT license with original art

### Changed

### Fixed
