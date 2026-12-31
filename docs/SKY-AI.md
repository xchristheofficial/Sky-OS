# ✦ Sky AI — Native Architecture & Skill Catalogue

Sky AI is the built-in voice/text assistant in every Sky OS — like
Windows' Cortana, but native: it lives in the OS (`sky-ai/`), drives
services through their native APIs, and works with a microphone and
speakers attached to the machine. **There is no browser implementation**
(Sky OS is native-only; boot it with `make qemu`, see [`QEMU.md`](QEMU.md)).

## Pipeline (voice or text → action)

```
🎙️ microphone ──► voice/speech-to-text ──► text ─┐
⌨️ keyboard (Sky Shell / GUI) ──────────────────┤
                                                ▼
                                   core/intent-router (NLU: entities,
                                   synonyms, context & memory)
                                                │
              ┌───────────────┬─────────────────┼──────────────────┐
              ▼               ▼                 ▼                  ▼
        skills/system-   skills/media…    skills/productivity  fallback:
        control          music, photos    notes, files,        clarify /
        windows, apps,   paint, games     terminal, search     suggestions
        theme, power
              └───────────────┴─────────────────┬──────────────────┘
                                                ▼
                              native service APIs (systemd-style
                              daemons, window manager, audio server,
                              package manager, kernel syscalls)
                                                │
                          reply ──► orb UI + 🔊 text-to-speech
```

Wake word: *“Hey Sky, …”* (voice/wakeword). Routines (good-morning,
movie-night, focus mode) compose skills into one utterance.

## Current native status

| Piece | Status |
|---|---|
| Kernel shell command `sky-ai` | ✅ live — reports assistant status from the native shell |
| Sky AI desktop app | ✅ live — chat window in the native desktop (`kernel/subsystems/gui/`): opens apps, tells time/date, shows system info, runs shell commands (`run …`) |
| Console services it will drive | ✅ live — terminal, timer, RTC, PCI, ATA drivers + shell |
| Brain / intent-router / planner | 🔨 keyword intent engine ships in the desktop app today; full planner/NLU in `sky-ai/core/` is the next milestone |
| Voice STT/TTS/wake-word | 🔨 in `sky-ai/voice/` — binds to the native audio server (`audio/`) |
| Skills (system-control etc.) | 🔨 first skills live in the desktop app (open-app, time, sysinfo, run-command, shutdown); service-backed handlers land per-service |
| Vision / learning / privacy | 🔨 in `sky-ai/vision|learning|privacy/` (on-device-first design) |

## Skill catalogue (native target behaviour)

### System control
- Open/close/minimize/focus any native app; combined commands
  (*“open Terminal and turn on dark mode”*), multi-app (“open Files and Paint”)
- Appearance: dark/light, wallpaper (incl. named skies), accent colour, night light
- Sound/display: volume up/down/mute, brightness levels
- Connectivity: Wi-Fi, Bluetooth, airplane mode, Focus (do-not-disturb)
- Power/session: lock screen, screenshot, restart, shut down
- Files & search across SkyFS; notes/tasks/calendar productivity skills
- Terminal execution (“run: skyfetch”), web skills via the native browser app
- Media: play/pause/next, volume-linked; utilities: calculator, time/date,
  battery, system info (“skyfetch”), jokes, identity

### Routines, smart home, coding
- Morning/evening/focus/movie routines composing the above
- Lights/thermostat/security smart-home skills
- Run-code skill for Sky Shell / Sky Studio projects

## Subsystem map

| Folder | Purpose |
|---|---|
| `sky-ai/core/` | brain/orchestrator, intent-router, planner, context, memory (short/long-term), personality, dialog |
| `sky-ai/voice/` | speech-to-text, text-to-speech, wakeword, audio pipeline, noise suppression, dialog streaming, speaker identification |
| `sky-ai/nlu/` | language understanding, entities, synonyms, sentiment, intent training |
| `sky-ai/skills/` | system-control (windows/apps/settings/volume/network/power/files/search/appearance/accessibility), productivity, media, smart-home, web, coding — each with handlers/prompts/examples/tests |
| `sky-ai/vision/` | screen understanding, OCR + face/gesture recognition, object detection |
| `sky-ai/learning/` | user profile, routines, automations, suggestions, recommendations |
| `sky-ai/privacy/` | on-device processing, per-skill permissions, offline mode, data export |
| `sky-ai/ui/` | orb avatar, waveform, chat panel, voice panel |
| `sky-ai/sdk/` | native plugin API + CLI + testing harness (`examples/sky-ai-plugin/`) |
| `sky-ai/models/` | model manifests & model cards (on-device models referenced, not bundled) |

## Privacy stance

Audio is processed on-device (offline mode is a first-class configuration);
per-skill microphone permissions gate every handler; the wake-word toggle
is always visible in the orb UI. Nothing leaves the machine unless a skill
the user explicitly invokes says so.
