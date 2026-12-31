# ✦ Sky AI — Architecture & Command Reference

Sky AI is the built-in voice/text assistant in every Sky OS. Like Windows'
Cortana before it — but wired into the OS itself: Sky AI doesn't just chat,
it **operates the machine** through the same Control API that Settings,
Terminal and apps use (`web/js/os/control-api.js`, blueprint:
`sky-ai/skills/system-control/`).

## Pipeline (voice or text → action)

```
🎙️ microphone ──► voice/speech-to-text ──► text ─┐
⌨️ typed command ───────────────────────────────┤
                                                ▼
                                   core/intent-router (NLU)
                                   matches intents against
                                   app aliases, synonyms, entities
                                                │
              ┌───────────────┬─────────────────┼──────────────────┐
              ▼               ▼                 ▼                  ▼
        skills/system-   skills/media…    skills/productivity  fallback:
        control          music, photos    notes, files,        “what can
        apps, windows,   calc, browser    terminal, search     you do?”
        theme, power
              └───────────────┴─────────────────┬──────────────────┘
                                                ▼
                                   Control API (one place that
                                   actually changes the OS)
                                                │
                          reply ──► chat panel + 🔊 text-to-speech
```

Wake word: *“Hey Sky, …”* (voice/wakeword). Spoken replies can be muted with 🔊.

## Command reference (all verified in `web/js/sky-ai/brain.js`)

### Apps & windows
- `open <app>` / `launch <app>` — any of the 14 apps (incl. aliases: *file manager, console, e-mail, shop…*)
- `open Terminal and turn on dark mode` — combined commands: opens **and** applies extras (theme, wallpaper, volume, night light, airplane…)
- `close <app>`, `close all apps`, `minimize <app>`

### Appearance
- `dark mode` / `light mode` / `toggle theme`
- `change wallpaper`, `next wallpaper`, `sunset wallpaper`, `wallpaper 2`
- `accent colour pink` (blue/purple/pink/green/yellow/orange/red)
- `night light on/off`

### Sound & display
- `volume up/down`, `volume 50`, `mute` / `unmute`
- `brightness up/down`, `brightness 60`

### Connectivity
- `wi-fi on/off`, `bluetooth off`, `airplane mode on`, `focus mode`

### Files, notes, terminal, web
- `search for <text> in my files` → opens Files at the results
- `create a note: <text>` → saves to Sky Notes and opens it
- `run terminal command: <cmd>` (e.g. `skyfetch`, `ls Documents`, `theme light`)
- `search the web for <text>` → Sky Browser search

### Media & utilities
- `play music` / `pause music` / `next track` / `previous track`
- `calculate 128 times 46`
- `take a screenshot` · `lock screen` · `restart` · `shut down` · `unlock`
- `what time is it?` · `what's today?` · `battery` · `system info`
- `tell me a joke` · `who are you?` · `what can you do?`

## Subsystem map (native blueprint)

| Folder | Purpose |
|---|---|
| `sky-ai/core/` | brain/orchestrator, intent-router, planner, context, memory (short/long-term), personality, dialog |
| `sky-ai/voice/` | speech-to-text, text-to-speech, wakeword, audio pipeline, noise suppression |
| `sky-ai/nlu/` | language understanding, entities, synonyms |
| `sky-ai/skills/` | system-control (windows/apps/settings/volume/network/power/files/search/appearance/accessibility), productivity, media, smart-home, web, coding |
| `sky-ai/vision/` | screen understanding, OCR, object detection |
| `sky-ai/learning/` | user profile, routines, automations, suggestions |
| `sky-ai/privacy/` | on-device processing, per-skill permissions, offline mode |
| `sky-ai/ui/` | orb avatar, waveform, chat panel, voice panel |
| `sky-ai/sdk/` | public API + plugin system for third-party skills (`examples/sky-ai-plugin/`) |
| `sky-ai/models/` | model manifests & model cards (on-device models referenced, not bundled) |

## Privacy stance

Microphone audio is processed by the browser's speech engine only while
listening/wake-word is on; the wake toggle in the Sky AI panel shows its
state at all times. `sky-ai/privacy/` defines the native on-device roadmap:
per-skill microphone permissions and a fully offline intent engine.
