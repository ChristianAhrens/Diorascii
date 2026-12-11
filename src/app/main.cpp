/// @file app/main.cpp
/// @brief Command line and the terminal main loop around a Session.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <thread>

#include "app/cliparse.h"
#include "app/localclock.h"
#include "app/session.h"
#include "audio/audio.h"
#include "core/assets.h"
#include "core/audition.h"
#include "core/utf8.h"
#include "core/world.h"
#include "term/terminal.h"
#include "version.h"

using namespace dio;

namespace {

/// Parsed command line.
struct Options {
  /// Seed for deterministic runs, valid if seedSet.
  uint64_t seed = 0;
  /// True if --seed was given.
  bool seedSet = false;
  /// Extra asset directory (--assets).
  std::string assetsDir;
  /// Scene to start in (--scene).
  std::string scene;
  /// Headless mode: print the frame after this many steps (--dump).
  int dumpSteps = -1;  // >= 0: headless, print the frame after N steps and exit
  /// Headless mode: summon the scene's rare event at this step (--rare).
  int dumpRare = -1;
  /// With --rare-other: summon the scene's second catastrophe instead (--rare-other).
  bool dumpRareOther = false;
  /// Headless mode: press the action key at this step (--act).
  int dumpAct = -1;    // with --dump: press the action key at this step
  /// Size used by --dump.
  int dumpWidth = 100, dumpHeight = 30;
  /// Start time of day in hours (--hour); negative means the scene's own start time.
  double hour = -1;
  /// Start in the user mode (--user) instead of the cycle mode.
  bool user = false;
  /// Let the time of day follow the host clock (--realtime).
  bool realtime = false;
  /// Frame rate (--fps).
  double fps = 20;
  /// Force 24-bit, 256-color or Linux console output (--truecolor, --256, --console).
  bool forceTrueColor = false, force256 = false, forceConsole = false;
  /// True if --audio was given: a missing sound device is then reported on screen.
  bool audio = false;
  /// Start without ambient sound (--mute).
  bool mute = false;
  /// Speaker layout of the sound (--audio-layout).
  LayoutChoice audioLayout;
  /// Print scenes or sprites and exit (--list-scenes, --gallery).
  bool listScenes = false, gallery = false;
  /// Print the synthesized sounds and exit (--list-sounds).
  bool listSounds = false;
  /// Play these sounds once and exit (--sound); empty: not asked for.
  std::string sound;
  /// What --sound plays them with (--seconds, --level, --at, --night, --storm, --fade-in).
  AuditionRequest audition;
  /// The first of those options that was given, which makes no sense without --sound.
  std::string auditionOption;
  /// Render style (--style).
  Style style = Style::Full;
  /// True if --style was given, which then wins over the style picked from the terminal.
  bool styleSet = false;
};

/// Prints the command line help.
void usage() {
  std::puts(
      "diorascii " DIORASCII_VERSION "\n"
      "usage: diorascii [options]\n"
      "  --scene NAME     start in this scene (see --list-scenes)\n"
      "  --list-scenes    print the available scenes and exit\n"
      "  --seed N         deterministic run\n"
      "  --assets DIR     load extra/override *.sprite and *.scene files from DIR\n"
      "  --fps N          frame rate (default 20)\n"
      "  --style NAME     full (default; terminal on the Linux text console) | terminal (16 ANSI colors, your background) | mono\n"
      "  --truecolor      force 24-bit color\n"
      "  --256            force 256-color\n"
      "  --audio          ambient sound is on by default; with --audio a missing device is reported\n"
      "  --mute           start without ambient sound (a toggles it)\n"
      "  --audio-layout L speaker layout of the sound: auto (default) | 2.0 | 5.1 | 7.1 | 5.1.2 | 5.1.4 | 7.1.2 | 7.1.4 | 9.1.4 | 9.1.6\n"
      "  --console        force the Linux text console look (16 colors, dark backdrops)\n"
      "  --dump N         headless: print the scene after N steps (no terminal needed)\n"
      "  --size WxH       size for --dump (default 100x30)\n"
      "  --act N          with --dump: trigger the scene's action at step N\n"
      "  --rare N         with --dump: summon the scene's rare event at step N\n"
      "  --rare-other N   ...or its second, less likely catastrophe\n"
      "  --hour H         start at this time of day, 0 to 24 (scenes with a day and night cycle)\n"
      "  --realtime       let the time of day follow this computer's clock\n"
      "  --user           start in the user mode: you choose scene, time of day and events\n"
      "                   (by default the program cycles through all scenes by itself)\n"
      "  --gallery        print every sprite (for art review) and exit\n"
      "  --version, --help\n"
      "\n"
      "sound design (plays through the same output as the app, then exits):\n"
      "  --list-sounds    print every synthesized sound and exit\n"
      "  --sound LIST     play these sounds of one scene once, separated by commas; --audio-layout and --seed apply\n"
      "  --seconds S      how long (default: what the sounds need)\n"
      "  --level X        strength of the level-driven sounds and of the rain, above 0 up to 1 (default 1)\n"
      "  --at X,Y         place of the sounds that follow the world: x -1.5 to 1.5, y 0 to 1 (default 0,0.5)\n"
      "  --night, --storm play at night, or in rain, snow or sand\n"
      "  --fade-in        let the sounds swell in as in the app (default: there at once)\n"
      "\n"
      "keys: m/enter/esc menu | left/right scene | c style | t time of day | f action (feed, rain, meteor...) | x rare event (X: the second one) | a sound | i info | p pause | r restart | q quit");
}

/// Reads a whole string as a number. Returns false if it is not one.
bool parseNumber(const char* s, double& out) {
  char* end = nullptr;
  out = std::strtod(s, &end);
  return end != s && *end == '\0';
}

/// Parses the command line. Returns false on an unknown or malformed option.
bool parseArgs(int argc, char** argv, Options& o) {
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
    if (a == "--seed") { const char* v = next(); if (!v) return false; o.seed = std::strtoull(v, nullptr, 10); o.seedSet = true; }
    else if (a == "--assets") { const char* v = next(); if (!v) return false; o.assetsDir = v; }
    else if (a == "--scene") { const char* v = next(); if (!v) return false; o.scene = v; }
    else if (a == "--fps") { const char* v = next(); if (!v) return false; o.fps = std::atof(v); if (o.fps < 1) o.fps = 1; }
    else if (a == "--dump") { const char* v = next(); if (!v) return false; o.dumpSteps = std::atoi(v); }
    else if (a == "--rare-other") { const char* v = next(); if (!v) return false; o.dumpRare = std::atoi(v); o.dumpRareOther = true; }
    else if (a == "--rare") { const char* v = next(); if (!v) return false; o.dumpRare = std::atoi(v); }
    else if (a == "--act") { const char* v = next(); if (!v) return false; o.dumpAct = std::atoi(v); }
    else if (a == "--realtime") o.realtime = true;
    else if (a == "--user") o.user = true;
    else if (a == "--hour") { const char* v = next(); if (!v) return false; o.hour = std::atof(v); }
    else if (a == "--size") { const char* v = next(); if (!parseSize(v, o.dumpWidth, o.dumpHeight)) return false; }
    else if (a == "--style") {
      const char* v = next();
      if (!v) return false;
      const std::string n = v;
      o.styleSet = true;
      if (n == "full") o.style = Style::Full;
      else if (n == "terminal") o.style = Style::Terminal;
      else if (n == "mono") o.style = Style::Mono;
      else return false;
    }
    else if (a == "--truecolor") o.forceTrueColor = true;
    else if (a == "--256") o.force256 = true;
    else if (a == "--console") o.forceConsole = true;
    else if (a == "--audio") o.audio = true;
    else if (a == "--mute") o.mute = true;
    else if (a == "--audio-layout") { const char* v = next(); if (!v || !LayoutChoice::parse(v, o.audioLayout)) return false; }
    else if (a == "--list-sounds") o.listSounds = true;
    else if (a == "--sound") { const char* v = next(); if (!v) return false; o.sound = v; }
    else if (a == "--seconds") { const char* v = next(); double n = 0; if (!v || !parseNumber(v, n) || !(n > 0)) return false; o.audition.seconds = n; o.auditionOption = a; }
    else if (a == "--level") { const char* v = next(); double n = 0; if (!v || !parseNumber(v, n)) return false; o.audition.level = static_cast<float>(n); o.auditionOption = a; }
    else if (a == "--at") {
      const char* v = next();
      int used = 0;
      if (!v || std::sscanf(v, "%f,%f%n", &o.audition.x, &o.audition.y, &used) != 2 || v[used] != '\0') return false;
      o.auditionOption = a;
    }
    else if (a == "--night") { o.audition.night = true; o.auditionOption = a; }
    else if (a == "--storm") { o.audition.storm = true; o.auditionOption = a; }
    else if (a == "--fade-in") { o.audition.fadeIn = true; o.auditionOption = a; }
    else if (a == "--list-scenes") o.listScenes = true;
    else if (a == "--gallery") o.gallery = true;
    else if (a == "--version") { std::puts("diorascii " DIORASCII_VERSION); std::exit(0); }
    else if (a == "--help" || a == "-h") { usage(); std::exit(0); }
    else return false;
  }
  return true;
}

/// Prints every sprite (first two frames) for art review.
void printGallery(const AssetPack& pack) {
  for (const auto& [name, sprite] : pack.sprites()) {
    std::printf("== %s  (%dx%d, %zu frame%s)\n", name.c_str(), sprite->width(), sprite->height(),
                sprite->frameCount(), sprite->frameCount() == 1 ? "" : "s");
    const size_t shown = std::min<size_t>(sprite->frameCount(), 2);
    for (size_t i = 0; i < shown; ++i) {
      for (const auto& row : sprite->frame(false, i).art) {
        std::string utf8;
        for (char32_t c : row) appendUtf8(utf8, c);
        std::printf("|%s|\n", utf8.c_str());
      }
    }
  }
}

/// Prints every synthesized sound: its name, how it is made and what it is.
void printSounds() {
  static const char* const kKinds[] = {"bed", "object", "diffuse", "mixed"};
  for (const SoundInfo& s : kSoundInfos) {
    std::printf("%-28.*s %-8s %.*s\n", static_cast<int>(s.name.size()), s.name.data(), kKinds[static_cast<int>(s.kind)],
                static_cast<int>(s.what.size()), s.what.data());
  }
}

/// Plays the sounds of --sound once on the default device, through the same output as the app, and
/// returns the exit code: 0 played, 1 no sound device, 2 a request that cannot be played.
int playSounds(const Options& opt) {
  AuditionRequest request = opt.audition;
  std::string error;
  std::optional<Audition> audition;
  if (parseSoundList(opt.sound, request.sounds, error)) audition = Audition::make(request, error);
  if (!audition) {
    std::fprintf(stderr, "%s%s\n", error.c_str(), request.sounds.empty() ? " (try --list-sounds)" : "");
    return 2;
  }
  const uint64_t seed = opt.seedSet ? opt.seed : 1;  // the same variant every time unless asked otherwise
  AudioOutput audio;
  audio.setPrepare([&](Ambience& synth) {
    synth = Ambience(synth.sampleRate(), seed, synth.layout());
    audition->prepare(synth);
  });
  audio.setParams(audition->params());
  if (!audio.start(opt.audioLayout)) {
    std::fprintf(stderr, "no audio device\n");
    return 1;
  }
  std::printf("playing %s for %g s, seed %llu, %s on %d channels%s\n", opt.sound.c_str(), audition->seconds(),
              static_cast<unsigned long long>(seed), audio.layout().name(), audio.deviceChannels(),
              audio.spatialized() ? " (spatialized)" : audio.downmixed() ? " (mixed down)" : "");
  for (SoundId id : request.sounds) {
    if (id == SoundId::AquariumGlints && audio.layout().channels() <= 2) std::puts("note: aquarium.glints exists only in a surround layout");
  }
  std::fflush(stdout);
  std::this_thread::sleep_for(std::chrono::duration<double>(audition->seconds()));
  AmbientParams quiet = audition->params();
  quiet.volume = 0;  // fade out instead of cutting off
  audio.setParams(quiet);
  std::this_thread::sleep_for(std::chrono::seconds(1));  // what is queued and the device's own delay play out
  audio.stop();
  return 0;
}

}  // namespace

/// Program entry: loads assets, picks a scene and runs the interactive loop,
/// renders headless output for --dump, --gallery, --list-scenes and --list-sounds, or plays --sound once.
int main(int argc, char** argv) {
  Options opt;
  if (!parseArgs(argc, argv, opt)) {
    usage();
    return 2;
  }
  if (opt.listSounds) { printSounds(); return 0; }
  if (!opt.sound.empty()) return playSounds(opt);
  if (!opt.auditionOption.empty()) {
    std::fprintf(stderr, "%s works only with --sound\n", opt.auditionOption.c_str());
    return 2;
  }
  if (!opt.seedSet) {
    opt.seed = static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
  }

  AssetPack pack = AssetPack::embedded();
  if (!opt.assetsDir.empty()) pack.addDirectory(opt.assetsDir);
  for (const auto& e : pack.errors()) std::fprintf(stderr, "asset error: %s\n", e.c_str());

  const auto scenes = pack.scenes();
  if (scenes.empty()) {
    std::fprintf(stderr, "no scenes available\n");
    return 1;
  }
  if (opt.gallery) { printGallery(pack); return 0; }
  if (opt.listScenes) {
    for (const auto& s : scenes) std::printf("%s\t%s\n", s->name.c_str(), s->title.c_str());
    return 0;
  }

  size_t sceneIdx = 0;
  if (!opt.scene.empty()) {
    bool found = false;
    for (size_t i = 0; i < scenes.size(); ++i) {
      if (scenes[i]->name == opt.scene) { sceneIdx = i; found = true; }
    }
    if (!found) {
      std::fprintf(stderr, "unknown scene '%s' (try --list-scenes)\n", opt.scene.c_str());
      return 2;
    }
  }

  const double dt = 1.0 / opt.fps;

  if (opt.dumpSteps >= 0) {
    World world(pack, scenes[sceneIdx], opt.dumpWidth, opt.dumpHeight, opt.seed);
    if (opt.hour >= 0) world.setHour(opt.hour);
    if (opt.realtime) {
      world.setTimeMode(World::TimeMode::Realtime);
      world.setHour(localClockHour());
    }
    for (int i = 0; i < opt.dumpSteps; ++i) {
      if (i == opt.dumpAct) world.interact();
      if (i == opt.dumpRare) world.triggerRare(opt.dumpRareOther ? RarePick::Other : RarePick::Weighted);
      world.step(1.0 / 20);
    }
    Frame frame;
    world.render(frame);
    std::puts(frame.toText().c_str());
    return 0;
  }

  Terminal term;
  if (!term.init()) {
    std::fprintf(stderr, "diorascii needs an interactive terminal (try --dump N for headless output)\n");
    return 1;
  }
  if (opt.forceTrueColor) term.setColorMode(ColorMode::TrueColor);
  if (opt.force256) term.setColorMode(ColorMode::Ansi256);
  if (opt.forceConsole) term.setColorMode(ColorMode::Console);

  int w = 80, h = 24;
  term.size(w, h);
  Session::Config config;
  config.seed = opt.seed;
  config.scene = sceneIdx;
  config.style = opt.styleSet ? opt.style : defaultStyleFor(term.colorMode());  // an explicit --style wins
  config.hour = opt.hour;
  config.realtime = opt.realtime;
  config.cycle = !opt.user;
  config.sound = !opt.mute;
  config.audioLayout = opt.audioLayout;
  Session session(pack, scenes, config, w, h);

  using clock = std::chrono::steady_clock;
  auto next = clock::now();
  double measuredFps = opt.fps;
  auto lastFrame = clock::now();
  Frame cur, prev;
  bool havePrev = false;

  // Ambient sound is on unless muted; a machine without a sound device just stays silent. The
  // missing device is only announced when the user asked for sound (--audio or the a key).
  AudioOutput audio;
  std::vector<SoundEvent> soundEvents;  // the one-off sounds of one frame
  bool startup = true;
  auto syncSound = [&]() {
    if (session.takeLayoutChange() && audio.running()) audio.stop();  // reopened below with the new choice
    bool reported = false;
    if (session.soundWanted() && !audio.running()) {
      if (audio.start(session.layoutChoice())) reported = true;
      else session.soundUnavailable(!startup || opt.audio);
    }
    if (!session.soundWanted() && audio.running()) audio.stop();
    if (audio.running() && audio.update()) reported = true;  // follows a change of route (the layout follows the new device)
    if (reported && audio.running()) session.soundLayout(audio.layout().name(), audio.deviceChannels(), audio.downmixed(), audio.spatialized());
    startup = false;
  };
  syncSound();

  while (!term.quitRequested() && !session.quitRequested()) {
    for (Action a : term.poll(5)) session.handle(a);
    syncSound();
    if (session.quitRequested()) break;
    if (term.takeResized()) {
      term.size(w, h);
      session.resize(w, h);
    }

    const auto now = clock::now();
    if (now < next) continue;
    next += std::chrono::duration_cast<clock::duration>(std::chrono::duration<double>(dt));
    if (now > next + std::chrono::milliseconds(250)) next = now;  // don't spiral after a stall

    const double elapsed = std::chrono::duration<double>(now - lastFrame).count();
    lastFrame = now;
    if (elapsed > 0) measuredFps = measuredFps * 0.9 + (1.0 / elapsed) * 0.1;

    session.setMeasuredFps(measuredFps);
    session.setClockHour(localClockHour());
    session.step(dt);
    soundEvents.clear();
    session.takeSoundEvents(soundEvents);  // also while muted, so that they do not pile up
    if (audio.running()) {
      for (const SoundEvent& e : soundEvents) audio.pushEvent(e);  // first, so that a sound that the counters start finds its place
      audio.setParams(session.ambient());
    }
    session.render(cur);
    if (session.takeRepaint()) havePrev = false;
    // The terminal style uses the user's 16 ANSI colors so it follows their theme.
    const Style style = session.style();
    // The Linux console keeps its own mode: it cannot show the bright backgrounds of Ansi16.
    const ColorMode mode =
        style == Style::Terminal && term.colorMode() != ColorMode::Console ? ColorMode::Ansi16 : term.colorMode();
    term.write(encodeFrame(havePrev ? &prev : nullptr, cur, mode));
    prev = cur;
    havePrev = true;
  }
  return 0;
}
