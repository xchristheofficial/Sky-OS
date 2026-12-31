/* Sky OS — main entry point
   Boots the desktop, taskbar, Start menu, Control Center and Sky AI.
   Mirrors system/core-services/ (display-manager, session-manager, …). */
import { APPS, appById, WALLPAPERS } from "./os/data.js";
import { createWindowManager } from "./os/window-manager.js";
import { createControlApi } from "./os/control-api.js";
import { runTerminalCommand } from "./apps/terminal-core.js";
import {
  FilesApp, BrowserApp, EditorApp, TerminalApp, SettingsApp,
} from "./apps/apps-essential.js";
import {
  CalculatorApp, MusicApp, PhotosApp, CalendarApp, MailApp, StoreApp, WeatherApp, ClockApp,
} from "./apps/apps-extra.js";
import { PaintApp } from "./apps/apps-paint.js";
import { GamesApp } from "./apps/apps-games.js";
import { TaskManagerApp, DiskManagerApp, BackupApp, HelpApp, ContactsApp } from "./apps/apps-system.js";
import { createNotifications } from "./os/notifications.js";
import { createSkyAI } from "./sky-ai/brain.js";
import { createVoice } from "./sky-ai/voice.js";
import { mountSkyAIPanel } from "./sky-ai/ui.js";

const $ = (id) => document.getElementById(id);
const cwdRef = { path: "" };
const saved = (() => { try { return JSON.parse(localStorage.getItem("skyos-settings") || "{}"); } catch { return {}; } })();

const state = {
  user: "Sky User", theme: saved.theme || "dark", accent: saved.accent || "#38bdf8",
  wallpaper: saved.wallpaper ?? 0, volume: saved.volume ?? 70, brightness: saved.brightness ?? 100,
  wifi: saved.wifi ?? true, bluetooth: saved.bluetooth ?? true, airplane: saved.airplane ?? false,
  nightLight: saved.nightLight ?? false, dnd: saved.dnd ?? false, muted: false,
  notes: [], lastFileQuery: "", fileResults: [],
};

function saveSettings(s) {
  try {
    localStorage.setItem("skyos-settings", JSON.stringify({
      theme: s.theme, accent: s.accent, wallpaper: s.wallpaper, volume: s.volume,
      brightness: s.brightness, wifi: s.wifi, bluetooth: s.bluetooth,
      airplane: s.airplane, nightLight: s.nightLight, dnd: s.dnd,
    }));
  } catch {}
}

let notif = null; // Notification Center (created after Sky AI panel below)

function toast(text) {
  const t = document.createElement("div");
  t.className = "toast";
  t.textContent = text;
  $("toast-wrap").appendChild(t);
  if (notif) {
    const icon = text.startsWith("⏰") ? "⏰" : text.startsWith("📸") ? "📸" : text.startsWith("☁") ? "☁️" : text.startsWith("🔋") ? "🔋" : "✦";
    notif.push("Sky OS", text.replace(/^(\S+\s*)/, ""), icon);
  }
  setTimeout(() => { t.style.opacity = "0"; t.style.transition = "opacity .3s"; }, 2200);
  setTimeout(() => t.remove(), 2600);
  $("sr-live").textContent = text;
}

/* ── App renderers (api wired after wm creation) ── */
let api = null;
const renderers = {
  "sky-ai": (el) => {
    el.innerHTML = `<div style="text-align:center;padding-top:8px">
      <div class="ai-orb" style="width:92px;height:92px;font-size:46px;margin:8px auto">✦</div>
      <h2>Sky AI — your OS assistant</h2>
      <p style="opacity:.8">I control the whole of Sky OS by <b>voice or text</b>: apps, windows, themes, wallpaper, volume, brightness, Wi-Fi, files, notes, music, terminal and power.</p>
      <p style="margin-top:14px">Tap a suggestion or use the Sky AI panel (✦ in the taskbar):</p>
      <div class="ai-chips" style="justify-content:center;padding:14px 0" id="skyai-app-chips"></div>
      <button class="btn" id="skyai-app-talk" style="padding:13px 26px;font-size:16px">🎙️ Talk to Sky AI</button>
      <button class="btn ghost" id="skyai-app-wake" style="padding:13px 20px">Wake word: “Hey Sky”</button>
      <p style="margin-top:16px;font-size:12px;opacity:.6">Voice needs Chrome/Edge + microphone permission. Typing always works.</p></div>`;
    const chips = el.querySelector("#skyai-app-chips");
    ["Open Files", "Dark mode", "Change wallpaper", "Play music", "What can you do?"].forEach((c) => {
      const b = document.createElement("button");
      b.className = "chip"; b.textContent = c;
      b.onclick = () => window.SkyOS?.aiSay(c);
      chips.appendChild(b);
    });
    el.querySelector("#skyai-app-talk").onclick = () => window.SkyOS?.aiListen();
    el.querySelector("#skyai-app-wake").onclick = () => window.SkyOS?.aiWake();
  },
  files: FilesApp, browser: BrowserApp, editor: EditorApp, terminal: TerminalApp, settings: SettingsApp,
  calculator: CalculatorApp, music: MusicApp, photos: PhotosApp, calendar: CalendarApp,
  mail: MailApp, store: StoreApp, weather: WeatherApp, clock: ClockApp,
  paint: PaintApp, games: GamesApp, "task-manager": TaskManagerApp,
  "disk-manager": DiskManagerApp, backup: BackupApp, help: HelpApp, contacts: ContactsApp,
};

/* ── Window manager + taskbar ── */
const wm = createWindowManager($("windows"), {
  onChange: (list, activeId) => renderTaskbar(list, activeId),
});

function renderTaskbar(running = wm.list(), activeId = null) {
  const runningIds = new Set(running.map((w) => w.id));
  $("task-pinned").innerHTML = APPS.slice(0, 6).map((a) =>
    `<button class="task-app ${runningIds.has(a.id) ? "running" : ""}" data-open="${a.id}" title="${a.name}">${a.icon}</button>`).join("");
  $("task-running").innerHTML = running.filter((w) => !APPS.slice(0, 6).some((a) => a.id === w.id)).map((w) =>
    `<button class="task-app running ${w.id === activeId && !w.minimized ? "active" : ""}" data-focus="${w.id}" title="${w.name}">${w.icon}</button>`).join("");
  document.querySelectorAll("[data-open]").forEach((b) => b.onclick = () => api.openApp(b.dataset.open));
  document.querySelectorAll("[data-focus]").forEach((b) => b.onclick = () => {
    const w = running.find((x) => x.id === b.dataset.focus);
    if (w && w.minimized) wm.toggleMin(w.id); else wm.focus(w.id);
  });
}

/* ── Control API (the API Sky AI drives) ── */
api = createControlApi({
  wm, state, renderers, saveSettings,
  terminalRun: (cmd, a) => runTerminalCommand(cmd, a, cwdRef),
  toast,
});

/* ── Sky AI: brain + voice + panel ── */
const ai = createSkyAI({ api });
let aiPanel = null;
const voice = createVoice({
  onFinal: (t) => { aiPanel && aiPanel.handleUserText(t, "voice"); },
  onInterim: (t) => { aiPanel && aiPanel.setLive("🎙️ “" + t + "”"); if (t) setTimeout(() => aiPanel && aiPanel.setLive(""), 2500); },
  onStatus: (t, st) => { aiPanel && aiPanel.setStatus(t, st); },
  onWake: () => { aiPanel && aiPanel.openPanel(); },
});
aiPanel = mountSkyAIPanel({ ai, voice });
notif = createNotifications(state);

window.SkyOS = {
  api, state, wm, ai, voice,
  aiSay: (text) => aiPanel.handleUserText(text),
  aiListen: () => { aiPanel.openPanel(); voice.listenOnce(); },
  aiWake: () => { aiPanel.openPanel(); voice.startWakeWord(); },
  toggleNotifications: () => notif && notif.toggle(),
  notify: (text) => toast(text),
};

/* ── Desktop icons ── */
function renderDesktop() {
  $("desktop-icons").innerHTML = APPS.map((a) =>
    `<button class="desk-icon" data-open="${a.id}" title="${a.desc}"><span class="tile" style="background:${a.color}">${a.icon}</span><span>${a.name}</span></button>`).join("");
  document.querySelectorAll(".desk-icon").forEach((b) => {
    b.ondblclick = () => api.openApp(b.dataset.open);
    b.onclick = () => { if (b.dataset.open === "sky-ai") aiPanel.togglePanel(); };
  });
}

/* ── Start menu ── */
function renderStart(filter = "") {
  const q = filter.toLowerCase();
  const list = APPS.filter((a) => a.name.toLowerCase().includes(q) || a.aliases.some((x) => x.includes(q)));
  $("start-apps").innerHTML = list.map((a) =>
    `<button class="start-app" data-open="${a.id}"><span class="tile" style="background:${a.color}">${a.icon}</span>${a.name}</button>`).join("")
    || `<p style="opacity:.6;padding:12px">No apps match “${filter}”</p>`;
  document.querySelectorAll("#start-apps [data-open]").forEach((b) => b.onclick = () => {
    api.openApp(b.dataset.open);
    $("start-menu").classList.add("hidden");
  });
}
$("task-start").onclick = () => {
  const m = $("start-menu");
  m.classList.toggle("hidden");
  $("control-center").classList.add("hidden");
  if (!m.classList.contains("hidden")) { renderStart($("start-search-input").value); setTimeout(() => $("start-search-input").focus(), 50); }
};
$("start-search-input").oninput = (e) => renderStart(e.target.value);
$("start-lock").onclick = () => { $("start-menu").classList.add("hidden"); api.lock(); };
$("start-restart").onclick = () => { $("start-menu").classList.add("hidden"); api.restart(); };
$("start-shutdown").onclick = () => { $("start-menu").classList.add("hidden"); api.shutdown(); };

/* ── Control Center ── */
function renderControlCenter() {
  const map = { wifi: ["📶", "Wi-Fi"], bluetooth: ["🔵", "Bluetooth"], airplane: ["✈️", "Airplane"], nightLight: ["🌙", "Night light"], dark: ["🌓", "Dark mode"], dnd: ["🔕", "Focus"] };
  document.querySelectorAll(".cc-toggle").forEach((b) => {
    const k = b.dataset.toggle;
    const on = k === "dark" ? state.theme === "dark" : !!state[k];
    b.classList.toggle("on", on);
    b.querySelector("small").textContent = on ? "On" : "Off";
  });
  $("cc-volume").value = state.volume;
  $("cc-volume-val").textContent = (state.muted ? 0 : state.volume) + "%";
  $("cc-brightness").value = state.brightness;
  $("tray-wifi").textContent = state.airplane ? "✈️" : state.wifi ? "📶" : "🚫";
  $("tray-volume").textContent = state.muted || state.volume === 0 ? "🔇" : state.volume < 50 ? "🔉" : "🔊";
  $("cc-battery").textContent = "Battery — Sky OS power OK";
  if (navigator.getBattery) navigator.getBattery().then((b) => {
    const batt = `Battery ${Math.round(b.level * 100)}%${b.charging ? " · Charging ⚡" : ""}`;
    $("cc-battery").textContent = batt;
    const wv = $("widget-battery-val");
    if (wv) { wv.textContent = Math.round(b.level * 100) + "%"; $("widget-battery-sub").textContent = b.charging ? "Charging ⚡" : "Sky power management"; }
  }).catch(() => {});
}
document.querySelectorAll(".cc-toggle").forEach((b) => b.onclick = () => {
  const k = b.dataset.toggle;
  if (k === "dark") api.toggleTheme(); else api.setToggle(k);
});
$("cc-volume").oninput = (e) => api.setVolume(+e.target.value);
$("cc-brightness").oninput = (e) => api.setBrightness(+e.target.value);
$("tray-cc").onclick = () => {
  $("control-center").classList.toggle("hidden");
  $("start-menu").classList.add("hidden");
  renderControlCenter();
};
api.onChange(() => { renderControlCenter(); notif && notif.render(); });

/* ── Clock ── */
function tickClocks() {
  const n = new Date();
  const t = n.toLocaleTimeString([], { hour: "numeric", minute: "2-digit" });
  $("clock-time").textContent = t;
  $("clock-date").textContent = n.toLocaleDateString(undefined, { month: "numeric", day: "numeric", year: "numeric" });
  $("lock-time").textContent = t;
  $("lock-date").textContent = n.toLocaleDateString(undefined, { weekday: "long", month: "long", day: "numeric" });
  const wt = $("widget-time");
  if (wt) {
    wt.textContent = t;
    $("widget-date").textContent = n.toLocaleDateString(undefined, { weekday: "long", month: "short", day: "numeric" });
    $("widget-cal-month").textContent = n.toLocaleDateString(undefined, { month: "long" }).toUpperCase();
    $("widget-cal-day").textContent = n.getDate();
  }
}
setInterval(tickClocks, 10000);

/* ── Sky AI entry points ── */
$("task-ai").onclick = () => aiPanel.togglePanel();
$("ai-widget").onclick = () => aiPanel.openPanel();
$("ai-widget").onkeydown = (e) => { if (e.key === "Enter") aiPanel.openPanel(); };
$("widget-weather").onclick = () => api.openApp("weather");
$("widget-calendar").onclick = () => api.openApp("calendar");
$("task-search").onclick = () => {
  $("start-menu").classList.remove("hidden");
  setTimeout(() => $("start-search-input").focus(), 50);
  renderStart($("start-search-input").value);
};
$("show-desktop").onclick = () => { wm.list().forEach((w) => { const r = wm.list().find((x) => x.id === w.id); if (r && !r.minimized) wm.toggleMin(w.id); }); toast("Desktop shown — click a taskbar icon to restore a window"); };

/* Close panels when clicking the desktop */
$("desktop").addEventListener("pointerdown", (e) => {
  if (!e.target.closest("#start-menu") && !e.target.closest("#taskbar")) $("start-menu").classList.add("hidden");
  if (!e.target.closest("#control-center") && !e.target.closest("#taskbar")) $("control-center").classList.add("hidden");
});
document.addEventListener("keydown", (e) => {
  if (e.key === "Escape") { $("start-menu").classList.add("hidden"); $("control-center").classList.add("hidden"); }
  if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === "k") { e.preventDefault(); aiPanel.togglePanel(); }
  if (!e.target.closest("input,textarea") && !/^[a-zA-Z0-9 ]$/.test(e.key)) api.unlock();
});

/* ── Boot → desktop ── */
let booted = false;
function enterDesktop() {
  if (booted) return;
  booted = true;
  $("boot-screen").classList.add("hidden");
  $("lock-screen").classList.add("hidden");
  $("shutdown-screen").classList.add("hidden");
  $("desktop").classList.remove("hidden");
  $("taskbar").classList.remove("hidden");
  toast("Welcome to Sky OS ✦ Press the ✦ Sky AI orb and say “Hey Sky, open Files”");
}
const bootMessages = ["Starting Sky kernel…", "Loading SkyFS filesystem…", "Starting window manager…", "Waking up Sky AI ✦…", "Ready."];
let bp = 0;
const bootTimer = setInterval(() => {
  bp += 20 + Math.random() * 18;
  if (bp >= 100) { bp = 100; clearInterval(bootTimer); setTimeout(enterDesktop, 350); }
  $("boot-progress") && ($("boot-progress").style.width = bp + "%");
  $("boot-status") && ($("boot-status").textContent = bootMessages[Math.min(bootMessages.length - 1, Math.floor(bp / 25))]);
}, 280);
$("boot-skip").onclick = () => { clearInterval(bootTimer); enterDesktop(); };
window.addEventListener("sky:boot", () => {
  booted = false; bp = 0;
  const t = setInterval(() => {
    bp += 26;
    $("boot-progress") && ($("boot-progress").style.width = bp + "%");
    if (bp >= 100) { clearInterval(t); setTimeout(enterDesktop, 350); }
  }, 260);
  setTimeout(() => { if (!booted) enterDesktop(); }, 3200);
});
$("lock-unlock").onclick = () => api.unlock();
$("power-on").onclick = () => api.powerOn();

/* ── Init ── */
document.body.classList.toggle("theme-dark", state.theme === "dark");
document.body.classList.toggle("theme-light", state.theme === "light");
document.body.className = document.body.className.replace(/wp-\d+/g, "") + ` wp-${state.wallpaper}`;
document.documentElement.style.setProperty("--accent", state.accent);
if (state.nightLight) document.body.classList.add("night-light");
renderDesktop();
renderStart();
renderTaskbar();
renderControlCenter();
tickClocks();
api.setBrightness(state.brightness);
