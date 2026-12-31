/* Sky OS — Sky AI Brain
   Natural-language understanding + intent routing + skills.
   Sky AI can control the WHOLE OS through the Control API:
   apps, windows, appearance, volume, brightness, network, files,
   notes, terminal, media and power.
   Mirrors sky-ai/core/, sky-ai/nlu/ and sky-ai/skills/ natively. */
import { APPS, findAppByName, WALLPAPERS } from "../os/data.js";

const JOKES = [
  "Why did the computer go to the doctor? Because it had a virus. 🦠 (Sky AI rimshot)",
  "I would tell you a UDP joke, but you might not get it — and I would not retransmit. 😄",
  "There are only 10 types of people: those who understand binary and those who don't.",
  "Why do programmers prefer dark mode? Because light attracts bugs. 🐛",
];

export function createSkyAI({ api }) {
  const s = api.state;
  let jokeIdx = 0;

  const has = (...words) => words.some((w) => s._text.includes(w));

  async function batteryText() {
    try {
      if (navigator.getBattery) {
        const b = await navigator.getBattery();
        return `🔋 Battery is at ${Math.round(b.level * 100)}%${b.charging ? " and charging ⚡" : ""}.`;
      }
    } catch {}
    return "🔋 Battery status isn't exposed by this browser, but Sky OS power management is nominal.";
  }

  /* process(text) → Promise<string reply>. Side-effects happen via api. */
  async function process(rawText) {
    const original = (rawText || "").trim();
    const text = original.toLowerCase().replace(/[.!?]+$/, "");
    s._text = text;
    if (!text) return "I'm here ✦ — say something like “open files” or press the microphone and talk to me.";
    const num = (text.match(/\d+/) || [])[0] ? parseInt(text.match(/\d+/)[0], 10) : null;

    /* ── Greetings & identity ── */
    if (/^(hi|hello|hey|jambo|hujambo)\b/.test(text) && text.length < 30)
      return `Jambo! 👋 I'm Sky AI, the assistant built into Sky OS. I can open apps, change your wallpaper, control volume, search files, run commands and more — by voice or text. Try: “open the terminal and turn on dark mode”.`;
    if (has("who are you", "your name", "what are you")) return "I'm Sky AI ✦ — every Sky OS ships with me. I'm not just a chatbot: I actually control this operating system. Windows, settings, sound, network, files and power all answer to me.";
    if (has("thank")) return "Karibu! (You're welcome 😊) Anything else you'd like me to do?";
    if (has("joke")) return JOKES[jokeIdx++ % JOKES.length];

    /* ── Time, date, battery, system info ── */
    if (has("what time", "the time", "current time")) return `🕐 It's ${new Date().toLocaleTimeString([], { hour: "numeric", minute: "2-digit" })}.`;
    if (has("what day", "today's date", "the date", "what is the date")) return `📅 Today is ${new Date().toLocaleDateString(undefined, { weekday: "long", year: "numeric", month: "long", day: "numeric" })}.`;
    if (has("battery")) return batteryText();
    if (has("system info", "about this os", "about sky os", "skyfetch", "device info")) {
      const i = api.systemInfo();
      return `💻 Sky OS 1.0 “Aurora”\n• Theme: ${i.theme} · Wallpaper: ${i.wallpaper}\n• Volume: ${i.volume}% · Brightness: ${i.brightness}%\n• Wi-Fi: ${i.wifi ? "on 📶" : "off"} · Bluetooth: ${i.bluetooth ? "on 🔵" : "off"}\n• Open apps: ${i.openApps.join(", ") || "none"}`;
    }

    /* ── Unlock (works from lock screen via wake word) ── */
    if (has("unlock")) { api.unlock(); return "Unlocked 🔓 Welcome back!"; }

    /* ── Help / capabilities ── */
    if (has("what can you do", "help me", "your commands", "list commands") || text === "help")
      return [
        "✦ Here's what I can do — just say it:",
        "• “Open Files / Browser / Terminal…” (any of the 14 apps)",
        "• “Close Calculator” · “Close all apps”",
        "• “Dark mode” / “Light mode” · “Change wallpaper”",
        "• “Volume up / down / mute” · “Brightness 60”",
        "• “Turn Wi-Fi off” · “Airplane mode on” · “Night light”",
        "• “Search for budget in my files”",
        "• “Create a note: call the dentist”",
        "• “Play music” · “Pause music” · “Next track”",
        "• “Calculate 128 times 46”",
        "• “Run terminal command: skyfetch”",
        "• “Take a screenshot” · “Lock screen” · “Restart”",
        "• Or simply ask me the time, a joke, or anything else.",
      ].join("\n");

    /* ── Power & session ── */
    if (has("lock screen", "lock the", "lock my", "lock ")) { api.lock(); return "Locking Sky OS 🔒 See you in a moment."; }
    if (has("restart", "reboot")) { setTimeout(() => api.restart(), 600); return "Restarting Sky OS… see you after boot! 🔄"; }
    if (has("shut down", "shutdown", "turn off the computer", "power off")) { setTimeout(() => api.shutdown(), 600); return "Shutting down… press ⏻ on the black screen to boot again. Bye for now ✦"; }
    if (has("screenshot", "screen capture", "take a picture of the screen")) { api.flashScreen(); return "📸 Screenshot taken and saved to Pictures/Screenshots."; }

    /* ── Calculate ── */
    const calcM = text.match(/(?:calculate|calc|what is|compute)\s+(.+)/) || text.match(/([\d\s+\-*/().x×÷−]+)\s*(?:times|plus|minus|divided by)?$/);
    if (has("calculate", "calc ") || (calcM && /\d/.test(calcM[1]) && /(times|plus|minus|×|÷|\d\s*[\+\-\*/]\s*\d)/.test(text) && !has("open", "change", "set"))) {
      const exprRaw = (calcM ? calcM[1] : text)
        .replace(/times|x(?=\d)/g, "*").replace(/plus/g, "+").replace(/minus/g, "-")
        .replace(/divided by/g, "/").replace(/[×]/g, "*").replace(/[÷]/g, "/").replace(/[−]/g, "-");
      const js = exprRaw.replace(/[^0-9+\-*/.() ]/g, "");
      try {
        const v = Function(`"use strict"; return (${js})`)();
        const pretty = Math.round(v * 1e10) / 1e10;
        api.openApp("calculator");
        setTimeout(() => globalThis.__skyCalc && globalThis.__skyCalc(exprRaw.replace(/\*/g, "×").replace(/\//g, "÷")), 250);
        return `🧮 ${exprRaw.trim()} = ${pretty}`;
      } catch { return "Hmm, I couldn't calculate that — try “calculate 128 times 46”."; }
    }

    /* ── Terminal ── */
    const termM = text.match(/(?:run(?:\s+a)?\s+(?:terminal\s+)?command|terminal\s+command)[:\s]+(.+)/)
      || text.match(/^run\s+terminal\s+(?!and\b)(.+)/);
    if (termM) {
      const cmd = termM[1].trim();
      api.openApp("terminal");
      const out = api.runTerminal(cmd);
      setTimeout(() => globalThis.__skyTerminalRun && globalThis.__skyTerminalRun(cmd), 300);
      return `⌨️ Ran in Terminal: ${cmd}\n${out === "__CLEAR__" ? "(terminal cleared)" : out}`;
    }
    if (has("skyfetch")) { api.openApp("terminal"); setTimeout(() => globalThis.__skyTerminalRun && globalThis.__skyTerminalRun("skyfetch"), 300); return api.runTerminal("skyfetch"); }

    /* ── Music control ── */
    if (has("play music", "play some music", "play a song")) { api.openApp("music"); setTimeout(() => globalThis.__skyMusic && globalThis.__skyMusic("play"), 300); return "🎵 Playing music in Sky Music. Slide the volume if you want it louder!"; }
    if (has("pause music", "pause the music", "stop music", "stop the music")) { setTimeout(() => globalThis.__skyMusic && globalThis.__skyMusic("pause"), 100); return "⏸ Music paused."; }
    if (has("next track", "next song")) { api.openApp("music"); setTimeout(() => globalThis.__skyMusic && globalThis.__skyMusic("next"), 300); return "⏭ Next track!"; }
    if (has("previous track", "previous song", "last track")) { api.openApp("music"); setTimeout(() => globalThis.__skyMusic && globalThis.__skyMusic("prev"), 300); return "⏮ Previous track!"; }

    /* ── Files: search & create note ── */
    const searchM = text.match(/(?:search|find)(?:\s+for|\s+my files for)?\s+(.+?)(?:\s+in my files)?$/) || text.match(/search files for (.+)/);
    if (has("search") && !has("browser", "internet", "web")) {
      const q = (searchM ? searchM[1] : text.replace("search", "")).trim();
      const hits = api.searchFiles(q.replace(/ in my files$/, ""));
      api.openApp("files");
      return hits.length
        ? `🔍 Found ${hits.length} file(s) for “${q}” — I opened Files with the results:\n${hits.slice(0, 8).map((h) => "• " + h.path).join("\n")}`
        : `🔍 No files match “${q}”. Try “search report”.`;
    }
    const noteM = text.match(/(?:create|take|make|write|save)(?:\s+a)?\s+note[:\s]+(.+)/) || text.match(/note[:\s]+(.+)/);
    if (has("note") && noteM) {
      const n = api.createNote(noteM[1].trim());
      api.openApp("editor");
      return `📝 Note saved: “${n.title}”. I opened Notes for you.`;
    }

    /* ── Browser search ── */
    if (has("search") && (has("browser", "internet", "web") || has("google"))) {
      const q = text.replace(/search|browser|internet|web|google|for|in|on/g, "").trim() || "Sky OS";
      api.openApp("browser");
      setTimeout(() => globalThis.__skyBrowserSearch && globalThis.__skyBrowserSearch(q), 300);
      return `🧭 Searching Sky Web for “${q}” in the browser.`;
    }

    /* ── Close / minimize windows ── */
    if (has("close all")) { api.closeAllApps(); return "Closed every app. Clean desktop! ✨"; }
    if (has("minimi")) {
      const app = findAppByName(text.replace(/minimi[sz]e/g, ""));
      if (app && api.toggleMinApp(app.id)) return `Minimized ${app.name}. Click its taskbar icon to bring it back.`;
    }
    if (has("close", "exit", "quit")) {
      const app = findAppByName(text.replace(/close|exit|quit|the|app/g, ""));
      if (app) return api.closeApp(app.id) ? `Closed ${app.name}.` : `${app.name} wasn't open.`;
      const open = api.openApps();
      if (open.length) { api.closeApp(open[open.length - 1].id); return `Closed ${open[open.length - 1].name}.`; }
      return "Nothing is open right now.";
    }

    /* ── Routines (multi-action macros) ── */
    if (has("good morning")) {
      api.setTheme("light"); api.setWallpaper(0);
      api.openApp("weather"); api.openApp("calendar"); api.openApp("music");
      setTimeout(() => globalThis.__skyMusic && globalThis.__skyMusic("play"), 500);
      return "🌅 Good morning! Light mode on ☀️, Aurora wallpaper set, Weather + Calendar open, and music is playing. Have a sky-bright day!";
    }
    if (has("good night", "bedtime")) {
      api.setTheme("dark"); api.setNightLight(true); api.setVolume(12);
      setTimeout(() => api.lock(), 900);
      return "🌙 Good night! Dark mode + night light on, volume down to 12% — locking Sky OS in a moment. Sleep well ✦";
    }
    if (has("movie night")) {
      api.setTheme("dark"); api.setNightLight(true);
      api.openApp("browser");
      return "🍿 Movie night mode: dark theme + night light on 🌙 and Sky Browser open. Grab the popcorn!";
    }
    if (has("focus mode", "work mode", "study mode")) {
      api.setToggle("dnd", true);
      api.openApp("editor"); api.openApp("calendar");
      return "🎯 Focus mode on 🔕 — notifications silenced, Notes + Calendar open. Lock in!";
    }
    if (has("notification")) {
      globalThis.SkyOS?.toggleNotifications?.();
      return "🔔 Opening your Notification Center — reminders and system events land there.";
    }
    if (has("back up", "backup")) {
      api.openApp("backup");
      return "☁️ Opening Sky Backup — press “Back up now” to snapshot your settings & notes, or download a .json backup.";
    }

    /* ── Reminders ── */
    const remM = text.match(/remind me in (\d+)\s*(second|minute|hour)s?\s*(?:to\s+)?(.+)?/);
    if (remM) {
      const n = parseInt(remM[1], 10);
      const unitMs = remM[2] === "hour" ? 3600000 : remM[2] === "minute" ? 60000 : 1000;
      const what = remM[3] || "something important";
      setTimeout(() => api.notify && api.notify(`⏰ Reminder: ${what}`), n * unitMs);
      return `⏰ Reminder set: in ${n} ${remM[2]}${n === 1 ? "" : "s"} I'll remind you${remM[3] ? " to " + remM[3] : ""}.`;
    }

    /* ── Open several apps at once: “open Files and Terminal” ── */
    if (has("open", "launch") && text.includes(" and ")) {
      const found = APPS.filter((a) => a.name.toLowerCase() === text || a.aliases.some((al) => text.includes(al) && !text.includes("dark") || a.name.toLowerCase().split(" ").some((w) => w.length > 3 && text.includes(w))));
      const uniq = [...new Map(found.map((a) => [a.id, a])).values()].filter((a) => a.id !== "sky-ai");
      if (uniq.length >= 2) {
        uniq.slice(0, 4).forEach((a) => api.openApp(a.id));
        return `Opening ${uniq.slice(0, 4).map((a) => a.icon + " " + a.name).join(" + ")} for you.`;
      }
    }

    /* ── Combined: “open X and <do Y>” — open first, then apply the extra ── */
    if (has("open", "launch", "start")) {
      const app = findAppByName(text) || APPS.find((a) => a.aliases.some((al) => text.includes(al)));
      if (app) {
        api.openApp(app.id);
        const extras = [];
        if (has("dark mode")) { api.setTheme("dark"); extras.push("turned on dark mode 🌙"); }
        if (has("light mode")) { api.setTheme("light"); extras.push("turned on light mode ☀️"); }
        if (has("wallpaper")) { api.nextWallpaper(); extras.push(`set wallpaper to ${api.wallpaperName()} 🖼️`); }
        if (has("volume up")) { api.adjustVolume(10); extras.push(`volume up to ${s.volume}% 🔊`); }
        if (has("volume down")) { api.adjustVolume(-10); extras.push(`volume down to ${s.volume}% 🔊`); }
        if (has("night light")) { api.setNightLight(!s.nightLight); extras.push(`night light ${s.nightLight ? "on 🌙" : "off ☀️"}`); }
        if (has("wifi off", "wi-fi off")) { api.setToggle("wifi", false); extras.push("Wi-Fi off 📶"); }
        if (has("airplane")) { api.setToggle("airplane", true); extras.push("airplane mode on ✈️"); }
        return `Opening ${app.name} ${app.icon}${extras.length ? " — and " + extras.join(", ") + "." : "."}`;
      }
    }

    /* ── Theme & appearance ── */
    if (has("dark mode")) { api.setTheme("dark"); return "Dark mode on 🌙 Easy on the eyes."; }
    if (has("light mode")) { api.setTheme("light"); return "Light mode on ☀️ Bright and fresh."; }
    if (has("toggle theme", "switch theme", "change theme")) { api.toggleTheme(); return `Theme switched to ${s.theme} mode 🌓.`; }
    if (has("wallpaper")) {
      if (has("next")) { api.nextWallpaper(); return `New wallpaper: ${api.wallpaperName()} 🖼️`; }
      const named = WALLPAPERS.findIndex((w) => text.includes(w.name.toLowerCase().split(" ")[0]));
      const ok = named >= 0 ? api.setWallpaper(named) : (num !== null ? api.setWallpaper(num - 1) : api.nextWallpaper());
      return ok !== false ? `Wallpaper set to ${api.wallpaperName()} 🖼️` : "I couldn't find that wallpaper — try “sunset wallpaper”.";
    }
    if (has("night light")) { const v = has("off") ? false : has("on") ? true : !s.nightLight; api.setNightLight(v); return `Night light ${v ? "on 🌙" : "off ☀️"}.`; }
    const accentM = text.match(/(?:accent|color|colour)\s+(?:to\s+)?(#\w+|\w+)/);
    if (accentM && has("accent", "colour", "color")) {
      const named = { blue: "#38bdf8", purple: "#a78bfa", violet: "#a78bfa", pink: "#f472b6", green: "#34d399", yellow: "#fbbf24", orange: "#fb923c", red: "#fb7185" };
      const c = named[accentM[1]] || (accentM[1].startsWith("#") ? accentM[1] : null);
      if (c) { api.setAccent(c); return `Accent colour set to ${accentM[1]} 🎨.`; }
    }

    /* ── Volume & brightness ── */
    if (has("mute")) { api.setMuted(true); return "Muted 🔇"; }
    if (has("unmute")) { api.setVolume(s.volume || 50); return `Sound back on at ${s.volume}% 🔊`; }
    if (has("volume")) {
      if (has("up", "louder", "increase")) { api.adjustVolume(10); return `Volume up: ${s.volume}% 🔊`; }
      if (has("down", "quieter", "lower", "decrease")) { api.adjustVolume(-10); return `Volume down: ${s.volume}% 🔊`; }
      if (num !== null) { api.setVolume(num); return `Volume set to ${s.volume}% 🔊`; }
      return `Current volume is ${s.muted ? 0 : s.volume}%. Say “volume up” or “volume 50”.`;
    }
    if (has("brightness", "bright")) {
      if (has("up", "increase", "brighter")) { api.adjustBrightness(10); return `Brightness up: ${s.brightness}% ☀️`; }
      if (has("down", "decrease", "dimmer", "darker")) { api.adjustBrightness(-10); return `Brightness down: ${s.brightness}% 🔆`; }
      if (num !== null) { api.setBrightness(num); return `Brightness set to ${s.brightness}% ☀️`; }
      return `Current brightness is ${s.brightness}%.`;
    }

    /* ── Connectivity ── */
    const conn = [
      ["wifi", "📶", "Wi-Fi"], ["wi-fi", "📶", "Wi-Fi"], ["bluetooth", "🔵", "Bluetooth"],
      ["airplane", "✈️", "Airplane mode"], ["focus mode", "🔕", "Focus mode"], ["do not disturb", "🔕", "Focus mode"],
    ];
    for (const [kw, icon, label] of conn) {
      if (text.includes(kw)) {
        const key = kw === "wi-fi" ? "wifi" : kw === "focus mode" || kw === "do not disturb" ? "dnd" : kw;
        if (has("off", "disable")) { api.setToggle(key, false); return `${icon} ${label} off.`; }
        if (has("on", "enable", "turn on", "activate")) { api.setToggle(key, true); return `${icon} ${label} on.`; }
        const v = api.setToggle(key);
        return `${icon} ${label} ${v ? "on" : "off"}.`;
      }
    }

    /* ── Open apps (generic, matches aliases) ── */
    if (has("open", "launch", "start", "show me", "go to", "bring up")) {
      const app = findAppByName(text) || APPS.find((a) => a.aliases.some((al) => text.includes(al)));
      if (app) {
        api.openApp(app.id);
        const extra = [];
        if (text.includes("dark")) { api.setTheme("dark"); extra.push("and dark mode is on 🌙"); }
        if (text.includes("light mode")) { api.setTheme("light"); extra.push("and light mode is on ☀️"); }
        return `Opening ${app.name} ${app.icon}${extra.length ? " — " + extra.join(" ") : ""}. Anything else?`;
      }
      if (has("sky ai", "assistant")) return "I'm right here ✦ — talk or type below!";
    }

    /* ── Fallback: smart suggestions ── */
    const closeMatch = APPS.find((a) => text.includes(a.name.toLowerCase().split(" ")[0]) && a.name.split(" ")[0].length > 3);
    if (has("open", "launch") && closeMatch) { api.openApp(closeMatch.id); return `Opening ${closeMatch.name} for you.`; }
    return `Hmm, I didn't quite get that — but I'm learning fast ✦\nI understood: “${original}”\nTry “open files”, “dark mode”, “search for report”, “what can you do?”, or press 🎙️ and talk to me.`;
  }

  return {
    process,
    skills: [
      "Open/close/focus any app", "Change theme & wallpaper", "Volume & brightness",
      "Wi-Fi / Bluetooth / Airplane", "Search files", "Create notes", "Run terminal commands",
      "Play/pause music", "Calculate", "Screenshot", "Lock / restart / shut down",
    ],
  };
}
