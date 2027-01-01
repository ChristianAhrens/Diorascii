# AI collaboration docs

Updated 2027-01-01 for the work up to v1.5.0 (first written for the unreleased work after v1.2.0, 2026-11-10). Written 2026-11-08 (at v1.1.1) from the Claude Code sessions that built the project, including
those held before the repository was renamed to `Diorascii`. Where a statement comes from a session
rather than from the code, it is marked as such. Verify against the code before relying on it.

| File | Read it for |
|---|---|
| [../../CLAUDE.md](../../CLAUDE.md) | The short list of rules and commands, auto-loaded by Claude Code |
| [history.md](history.md) | How the project came to be: decisions, the reasons for them, timeline |
| [architecture.md](architecture.md) | Layers, simulation model, data formats, sound, rendering, build and release |
| [conventions.md](conventions.md) | Code style, documentation, testing, art and sound-design conventions |
| [guardrails.md](guardrails.md) | Rules the owner established, with their reasons |
| [findings.md](findings.md) | Flagged issues and open decisions, to work through with the owner |
| [apple-immersive-audio.md](apple-immersive-audio.md) | The path from miniaudio and custom channel maps to AVSampleBufferAudioRenderer: what was tried, measured and dropped, and how immersive multichannel sound and AirPods 3D audio work on macOS, tvOS and iOS (a reference for other projects) |
| [spatial-audio-plan.md](spatial-audio-plan.md) | Plan (not implemented) for multichannel output up to 9.1.6 and spatial audio on HDMI and AirPods |
| [external-renderer-prep.md](external-renderer-prep.md) | How the sound path is built (synthesis, stems, layout rendering) and what must be cut to send stems and ADM-OSC metadata to an external renderer (analysis, not implemented) |
| [sound-audition.md](sound-audition.md) | The sound-design tool (`--list-sounds`, `--sound`): the sound catalogue, how a selection is driven and played, how to add or split a sound |

User-facing documentation (sprite and scene file formats, CLI, keys) lives in the root
[README.md](../../README.md) and is the reference for those formats; these docs do not repeat it.
