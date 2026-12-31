/* Sky OS — Central Control API
   THE api Sky AI (and Settings/Terminal/apps) use to control the whole OS:
   windows, appearance, sound, network, power, files and notes.
   Mirrors sky-ai/skills/system-control/ + system/core-services/ natively. */
import { appById, findAppByName, WALLPAPERS, flattenFiles, FILE_SYSTEM } from "./data.js";

export function createControlApi({ wm, state, renderers, saveSettings, terminalRun, toast }) {
  const listeners = [];
  const emit = () => { listeners.forEach((f) => f(state)); saveSettings && saveSettings(state); };
  const onChange = (fn) => listeners.push(fn);

  const api = {
    state,
    onChange,

    /* ── Apps & windows ── */
    openApp(idOrName) {
      const app = appById(idOrName) || findAppByName(idOrName);
      if (!app) return false;
      wm.open(app, renderers[app.id]);
      return true;
    },
    appExists(idOrName) { return !!(appById(idOrName) || findAppByName(idOrName)); },
    appName(idOrName) { const a = appById(idOrName) || findAppByName(idOrName); return a ? a.name : null; },
    closeApp(idOrName) {
      const app = appById(idOrName) || findAppByName(idOrName);
      if (!app) return false;
      return wm.close(app.id);
    },
    focusApp(idOrName) {
      const app = appById(idOrName) || findAppByName(idOrName);
      if (!app || !wm.isOpen(app.id)) return false;
      wm.focus(app.id);
      return true;
    },
    toggleMinApp(idOrName) {
      const app = appById(idOrName) || findAppByName(idOrName);
      if (!app || !wm.isOpen(app.id)) return false;
      wm.toggleMin(app.id);
      return true;
    },
    closeAllApps() { wm.closeAll(); },
    openApps() { return wm.list(); },

    /* ── Appearance ── */
    setTheme(mode) { // "dark" | "light"
      state.theme = mode === "light" ? "light" : "dark";
      document.body.classList.toggle("theme-dark", state.theme === "dark");
      document.body.classList.toggle("theme-light", state.theme === "light");
      emit();
    },
    toggleTheme() { api.setTheme(state.theme === "dark" ? "light" : "dark"); },
    setWallpaper(idxOrName) {
      let i = -1;
      if (typeof idxOrName === "number") i = idxOrName;
      else if (typeof idxOrName === "string") {
        const m = idxOrName.match(/\d+/);
        const byName = WALLPAPERS.findIndex((w) => w.name.toLowerCase().includes(idxOrName.toLowerCase()));
        i = byName >= 0 ? byName : (m ? parseInt(m[0], 10) - 1 : -1);
      }
      if (i < 0 || i >= WALLPAPERS.length) return false;
      state.wallpaper = i;
      document.body.className = document.body.className.replace(/wp-\d+/, `wp-${i}`);
      emit();
      return true;
    },
    nextWallpaper() { return api.setWallpaper((state.wallpaper + 1) % WALLPAPERS.length); },
    wallpaperName() { return WALLPAPERS[state.wallpaper].name; },
    setAccent(color) {
      state.accent = color;
      document.documentElement.style.setProperty("--accent", color);
      emit();
    },
    setNightLight(on) {
      state.nightLight = !!on;
      document.body.classList.toggle("night-light", state.nightLight);
      emit();
    },

    /* ── Sound & display ── */
    setVolume(v) {
      state.volume = Math.max(0, Math.min(100, Math.round(v)));
      if (state.volume > 0) state.muted = false;
      emit();
    },
    adjustVolume(delta) { api.setVolume(state.volume + delta); },
    setMuted(m) { state.muted = !!m; emit(); },
    setBrightness(pct) {
      state.brightness = Math.max(30, Math.min(100, Math.round(pct)));
      const veil = document.getElementById("brightness-veil");
      if (veil) veil.style.opacity = String((100 - state.brightness) / 130);
      emit();
    },
    adjustBrightness(delta) { api.setBrightness(state.brightness + delta); },

    /* ── Connectivity ── */
    setToggle(key, on) {
      state[key] = on === undefined ? !state[key] : !!on;
      if (key === "airplane" && state.airplane) { state.wifi = false; state.bluetooth = false; }
      if ((key === "wifi" || key === "bluetooth") && state[key]) state.airplane = false;
      emit();
      return state[key];
    },

    /* ── Files, notes, search ── */
    searchFiles(q) {
      const all = flattenFiles(FILE_SYSTEM);
      state.lastFileQuery = q || "";
      state.fileResults = q ? all.filter((n) => n.path.toLowerCase().includes(q.toLowerCase())) : [];
      return state.fileResults;
    },
    seedNotes(seed) {
      const key = "skyos-notes";
      try {
        const saved = JSON.parse(localStorage.getItem(key) || "null");
        return saved && saved.length ? saved : seed;
      } catch { return seed; }
    },
    saveNotes(notes) {
      state.notes = notes;
      try { localStorage.setItem("skyos-notes", JSON.stringify(notes)); } catch {}
    },
    createNote(text) {
      const notes = [...(state.notes || [])];
      notes.unshift({ id: Date.now(), title: text.slice(0, 42) || "New note", body: text, date: new Date().toLocaleDateString() });
      api.saveNotes(notes);
      return notes[0];
    },

    /* ── Power & session ── */
    lock() { document.getElementById("lock-screen")?.classList.remove("hidden"); },
    unlock() { document.getElementById("lock-screen")?.classList.add("hidden"); },
    restart() {
      api.closeAllApps();
      const boot = document.getElementById("boot-screen");
      const desk = document.getElementById("desktop");
      const bar = document.getElementById("taskbar");
      desk?.classList.add("hidden"); bar?.classList.add("hidden"); boot?.classList.remove("hidden");
      window.dispatchEvent(new CustomEvent("sky:boot"));
    },
    shutdown() {
      api.closeAllApps();
      document.getElementById("desktop")?.classList.add("hidden");
      document.getElementById("taskbar")?.classList.add("hidden");
      document.getElementById("shutdown-screen")?.classList.remove("hidden");
    },
    powerOn() {
      document.getElementById("shutdown-screen")?.classList.add("hidden");
      api.restart();
    },
    /* Post a notification (toast + Notification Center entry). */
    notify(text) { if (toast) toast(text); },
    flashScreen() {
      const f = document.getElementById("flash");
      if (!f) return;
      f.style.transition = "none"; f.style.opacity = ".85";
      requestAnimationFrame(() => { f.style.transition = "opacity .45s"; f.style.opacity = "0"; });
      toast && toast("📸 Screenshot saved to Pictures/Screenshots");
    },

    /* ── Terminal (delegated, wired by main) ── */
    runTerminal(cmd) { return terminalRun ? terminalRun(cmd, api) : "Terminal unavailable."; },

    systemInfo() {
      return {
        os: "Sky OS 1.0 (Aurora)",
        theme: state.theme, wallpaper: api.wallpaperName(),
        volume: state.muted ? 0 : state.volume, brightness: state.brightness,
        wifi: state.wifi, bluetooth: state.bluetooth, airplane: state.airplane,
        openApps: wm.list().map((w) => w.name),
        userAgent: navigator.userAgent,
      };
    },
  };
  return api;
}
