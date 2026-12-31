/* Sky OS — Terminal command interpreter
   Shared by the Terminal app AND Sky AI (“run terminal command …”).
   Mirrors userspace/shell/sky-shell/ natively. */
import { APPS, flattenFiles, FILE_SYSTEM, WALLPAPERS } from "../os/data.js";

export const TERMINAL_HELP = `Sky Shell — type a command:
  help                  show this help
  ls [path]             list files          cd <folder>      change folder
  open <app>            open an app         close <app>      close an app
  apps                  list all apps       skyfetch         system info, Sky style
  theme dark|light      switch theme        wallpaper [n]    change wallpaper
  volume <0-100>        set volume          brightness <n>   set brightness
  wifi|bluetooth|airplane on|off
  note <text>           save a note         search <text>    search files
  say <text>            ask Sky AI          date / time      clock
  whoami                who are you?        echo <text>      print text
  clear                 clear terminal      exit             close terminal`;

export function runTerminalCommand(input, api, cwdRef) {
  const raw = (input || "").trim();
  if (!raw) return "";
  const [cmdRaw, ...rest] = raw.split(/\s+/);
  const cmd = cmdRaw.toLowerCase();
  const arg = rest.join(" ");
  const s = api.state;

  switch (cmd) {
    case "help": case "?": return TERMINAL_HELP;
    case "clear": return "__CLEAR__";
    case "exit": case "quit": setTimeout(() => api.closeApp("terminal"), 150); return "Goodbye. 👋";
    case "echo": return arg;
    case "whoami": return `${s.user} (Sky OS user since boot)`;
    case "date": return new Date().toString();
    case "time": return new Date().toLocaleTimeString();
    case "apps": return APPS.map((a) => `  ${a.icon} ${a.name}  (${a.id})`).join("\n");
    case "ls": {
      let node = FILE_SYSTEM;
      const parts = (arg || cwdRef.path).split("/").filter(Boolean);
      for (const p of parts) {
        if (p === "~" || p === "Sky") continue;
        const next = (node.children || []).find((c) => c.name.toLowerCase() === p.toLowerCase());
        if (!next) return `ls: ${arg}: No such file or folder`;
        node = next;
      }
      if (node.type === "file") return node.name;
      return (node.children || []).map((c) => (c.type === "folder" ? c.name + "/" : c.name)).join("   ") || "(empty)";
    }
    case "cd": {
      if (!arg || arg === "~" || arg === "..") { cwdRef.path = arg === ".." ? cwdRef.path.split("/").slice(0, -1).join("/") : ""; return `~/${cwdRef.path}`; }
      const all = flattenFiles(FILE_SYSTEM);
      const hit = all.find((n) => n.type === "folder" && n.name.toLowerCase() === arg.toLowerCase());
      if (!hit) return `cd: no such folder: ${arg}`;
      cwdRef.path = hit.path.replace(/^Sky\/?/, "");
      return `~/${cwdRef.path}`;
    }
    case "open": {
      const name = api.appName(arg);
      if (!name) return `open: unknown app "${arg}". Try: ${APPS.map((a) => a.id).join(", ")}`;
      api.openApp(arg);
      return `Opening ${name}…`;
    }
    case "close": {
      if (/all/i.test(arg)) { api.closeAllApps(); return "Closed all apps."; }
      return api.closeApp(arg) ? `Closed ${api.appName(arg)}.` : `close: ${arg} is not open.`;
    }
    case "apps-open": return "Open: " + (api.openApps().map((a) => a.name).join(", ") || "(none)");
    case "theme":
      if (arg === "dark" || arg === "light") { api.setTheme(arg); return `Theme set to ${arg}.`; }
      return `Current theme: ${s.theme}. Usage: theme dark|light`;
    case "wallpaper": {
      if (/next/i.test(arg)) { api.nextWallpaper(); return `Wallpaper: ${api.wallpaperName()}`; }
      if (arg) { return api.setWallpaper(arg) ? `Wallpaper: ${api.wallpaperName()}` : `wallpaper: try 1-${WALLPAPERS.length} (${WALLPAPERS.map((w) => w.name).join(", ")})`; }
      return `Wallpapers:\n` + WALLPAPERS.map((w, i) => `  ${i + 1}. ${w.name}`).join("\n");
    }
    case "volume": {
      if (/up/i.test(arg)) api.adjustVolume(10);
      else if (/down/i.test(arg)) api.adjustVolume(-10);
      else if (/mute/i.test(arg)) api.setMuted(true);
      else if (/\d+/.test(arg)) api.setVolume(parseInt(arg, 10));
      else return `Volume: ${s.muted ? 0 : s.volume}%`;
      return `Volume: ${s.muted ? 0 : s.volume}%`;
    }
    case "brightness": {
      if (/up/i.test(arg)) api.adjustBrightness(10);
      else if (/down/i.test(arg)) api.adjustBrightness(-10);
      else if (/\d+/.test(arg)) api.setBrightness(parseInt(arg, 10));
      else return `Brightness: ${s.brightness}%`;
      return `Brightness: ${s.brightness}%`;
    }
    case "wifi": case "bluetooth": case "airplane": case "nightlight": case "night-light": {
      const key = cmd.replace("-", "") === "nightlight" ? "nightLight" : cmd;
      const on = /on/i.test(arg) ? true : /off/i.test(arg) ? false : undefined;
      return `${cmd}: ${api.setToggle(key, on) ? "on" : "off"}`;
    }
    case "note": {
      if (!arg) return "note: usage: note <text>";
      const n = api.createNote(arg);
      return `📝 Saved note: "${n.title}"`;
    }
    case "search": {
      if (!arg) return "search: usage: search <text>";
      const hits = api.searchFiles(arg);
      return hits.length ? hits.map((h) => "  " + h.path).join("\n") : `No files match "${arg}".`;
    }
    case "say": return globalThis.SkyOS?.aiSay ? (window.SkyOS.aiSay(arg), `Sky AI: processing "${arg}"…`) : "Sky AI unavailable.";
    case "lock": api.lock(); return "Locked. 🔒";
    case "skyfetch": {
      const info = api.systemInfo();
      return [
        "        ✦          " + s.user + "@skyos",
        "      ✦  ✦  ✦        ───────────────",
        "    ✦       ✦      OS: Sky OS 1.0 Aurora",
        "        ✦          Theme: " + info.theme + " · Wallpaper: " + info.wallpaper,
        "                   Volume: " + info.volume + "% · Brightness: " + info.brightness + "%",
        "                   Wi-Fi: " + (info.wifi ? "on" : "off") + " · Battery-friendly: yes",
        "                   Open apps: " + (info.openApps.join(", ") || "none"),
      ].join("\n");
    }
    case "about": return "Sky OS 1.0 “Aurora” — the OS that listens. ✦ Sky AI edition.";
    default: return `sky-shell: command not found: ${cmdRaw}. Type "help".`;
  }
}
