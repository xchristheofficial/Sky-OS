/* Sky AI smoke tests — run: node testing/sky-ai-tests/smoke.mjs
   Mocks the Control API and asserts Sky AI takes the right OS actions. */
import { createSkyAI } from "../../web/js/sky-ai/brain.js";
import { flattenFiles, FILE_SYSTEM } from "../../web/js/os/data.js";

const calls = [];
const state = { theme: "light", volume: 70, brightness: 100, wifi: true, bluetooth: true, airplane: false, nightLight: false, notes: [], user: "Sky User", wallpaper: 0 };
const api = {
  state,
  openApp: (id) => { calls.push("open:" + id); return true; },
  closeApp: (id) => { calls.push("close:" + id); return true; },
  closeAllApps: () => calls.push("closeAll"),
  toggleMinApp: (id) => { calls.push("min:" + id); return true; },
  openApps: () => [],
  setTheme: (m) => { state.theme = m; calls.push("theme:" + m); },
  toggleTheme: () => calls.push("themeToggle"),
  setWallpaper: (i) => { state.wallpaper = i; calls.push("wp:" + i); return true; },
  nextWallpaper: () => { state.wallpaper = (state.wallpaper + 1) % 6; calls.push("wpNext"); },
  wallpaperName: () => "Aurora Sky",
  setAccent: (c) => calls.push("accent:" + c),
  setNightLight: (v) => { state.nightLight = v; calls.push("night:" + v); },
  setVolume: (v) => { state.volume = v; calls.push("vol:" + v); },
  adjustVolume: (d) => { state.volume += d; calls.push("vol:" + state.volume); },
  setMuted: (m) => calls.push("mute:" + m),
  setBrightness: (v) => { state.brightness = v; calls.push("bright:" + v); },
  adjustBrightness: (d) => calls.push("brightAdj:" + d),
  setToggle: (k, v) => { state[k] = v === undefined ? !state[k] : v; calls.push(`toggle:${k}=${state[k]}`); return state[k]; },
  searchFiles: (q) => flattenFiles(FILE_SYSTEM).filter((n) => n.path.toLowerCase().includes(q.toLowerCase())),
  createNote: (t) => { const n = { title: t }; state.notes.push(n); calls.push("note:" + t); return n; },
  runTerminal: (c) => "ran:" + c,
  lock: () => calls.push("lock"), unlock: () => calls.push("unlock"),
  restart: () => calls.push("restart"), shutdown: () => calls.push("shutdown"),
  flashScreen: () => calls.push("screenshot"),
  notify: (msg) => calls.push("notify:" + msg),
  systemInfo: () => ({ theme: state.theme, wallpaper: "Aurora", volume: state.volume, brightness: state.brightness, wifi: state.wifi, bluetooth: state.bluetooth, airplane: false, openApps: [] }),
};

const ai = createSkyAI({ api });
let pass = 0, fail = 0;
async function check(input, expectCall, expectReplyIncludes) {
  calls.length = 0;
  const reply = await ai.process(input);
  const okCall = !expectCall || calls.includes(expectCall);
  const okReply = !expectReplyIncludes || reply.toLowerCase().includes(expectReplyIncludes.toLowerCase());
  if (okCall && okReply) { pass++; console.log(`  ✓ "${input}" → ${calls.join(", ") || reply.slice(0, 50)}`); }
  else { fail++; console.log(`  ✗ "${input}" calls=[${calls}] reply="${reply.slice(0, 80)}" (expected call ${expectCall}, reply ~${expectReplyIncludes})`); }
}

await check("open files", "open:files", "Opening Files");
await check("open the terminal and turn on dark mode", "open:terminal", "dark mode");
await check("dark mode", "theme:dark", "Dark mode");
await check("change wallpaper", "wpNext", "Wallpaper");
await check("volume up", "vol:80", "Volume");
await check("search for budget in my files", "open:files", "Family Budget");
await check("create a note: buy milk", "note:buy milk", "Note saved");
await check("play music", "open:music", "Playing music");
await check("calculate 128 times 46", "open:calculator", "5888");
await check("close calculator", "close:calculator", "Closed");
await check("turn wifi off", "toggle:wifi=false", "Wi-Fi off");
await check("take a screenshot", "screenshot", "Screenshot");
await check("good morning", "open:weather", "Good morning");
await check("open Files and Terminal", "open:terminal", "Terminal");
await check("open paint", "open:paint", "Paint");
await check("back up my notes", "open:backup", "Backup");
await check("open task manager", "open:task-manager", "Task Manager");
{ // reminder fires after its delay
  calls.length = 0;
  const r = await ai.process("remind me in 1 seconds to stretch");
  await new Promise((res) => setTimeout(res, 1300));
  if (r.includes("Reminder set") && calls.some((c) => c.startsWith("notify:") && c.includes("stretch"))) { pass++; console.log('  ✓ "remind me in 1 seconds…" → notify fired'); }
  else { fail++; console.log(`  ✗ reminder calls=[${calls}] reply="${r}"`); }
}

console.log(`\nSky AI smoke tests: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
