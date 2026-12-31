/* Sky OS — More built-in apps: Calculator, Music, Photos, Calendar,
   Mail, Store, Weather, Clock. Mirrors native-apps/* natively. */
import { TRACKS, PHOTOS, MAILS, STORE_APPS } from "../os/data.js";

/* ── Calculator ── */
export function CalculatorApp(el) {
  let expr = "", shown = "0";
  const keys = ["C", "⌫", "(", ")", "7", "8", "9", "÷", "4", "5", "6", "×", "1", "2", "3", "−", "0", ".", "=", "+"];
  el.innerHTML = `<h2>🧮 Calculator</h2><div class="calc"><div class="calc-display" id="calc-disp">0</div>
    ${keys.map((k) => `<button data-k="${k}" class="${["÷", "×", "−", "+", "="].includes(k) ? (k === "=" ? "eq" : "op") : ""}">${k}</button>`).join("")}</div>
    <p style="text-align:center;opacity:.6;font-size:12px;margin-top:8px">Tip: ask Sky AI — “calculate 128 times 46”</p>`;
  const disp = el.querySelector("#calc-disp");
  const render = () => (disp.textContent = shown);
  el.querySelectorAll("[data-k]").forEach((b) => b.onclick = () => {
    const k = b.dataset.k;
    if (k === "C") { expr = ""; shown = "0"; }
    else if (k === "⌫") { expr = expr.slice(0, -1); shown = expr || "0"; }
    else if (k === "=") {
      try {
        const js = expr.replace(/÷/g, "/").replace(/×/g, "*").replace(/−/g, "-").replace(/[^0-9+\-*/.() ]/g, "");
        const v = Function(`"use strict"; return (${js})`)();
        shown = Number.isFinite(v) ? String(Math.round(v * 1e10) / 1e10) : "Error";
        expr = String(v);
      } catch { shown = "Error"; expr = ""; }
    } else { expr += k; shown = expr; }
    render();
  });
  el._calcExpr = (e) => { expr = e; shown = e; render(); };
  window.__skyCalc = (e) => { expr = e; shown = e; render(); };
}

/* ── Music ── */
export function MusicApp(el, { api }) {
  let idx = 0, playing = false, timer = null, pos = 0;
  function render() {
    const t = TRACKS[idx];
    el.innerHTML = `
      <div class="music-now">
        <div class="music-art ${playing ? "playing" : ""}">🎵</div>
        <h2>${t.title}</h2><p style="opacity:.7">${t.artist}</p>
        <div class="eq">${playing ? "<i></i>".repeat(9) : ""}</div>
        <div style="opacity:.6;font-size:13px" id="music-pos">${pos}s / ${t.dur}</div>
        <div class="music-controls">
          <button id="mu-prev" title="Previous">⏮</button>
          <button id="mu-play" class="main" title="Play/Pause">${playing ? "⏸" : "▶"}</button>
          <button id="mu-next" title="Next">⏭</button>
        </div>
        <div class="row" style="justify-content:center">🔊 <input id="mu-vol" type="range" min="0" max="100" value="${api.state.volume}" style="accent-color:var(--accent)" /></div>
      </div>
      <h3 style="margin:14px 0 8px">Playlist</h3>
      ${TRACKS.map((tr, i) => `<button class="track ${i === idx ? "sel" : ""}" data-tr="${i}"><span>${i === idx && playing ? "🎶" : "🎵"}</span><span style="flex:1"><b>${tr.title}</b><br><small style="opacity:.65">${tr.artist}</small></span><span style="opacity:.6">${tr.dur}</span></button>`).join("")}`;
    const tick = () => { pos++; const p = el.querySelector("#music-pos"); if (p) p.textContent = `${pos}s / ${TRACKS[idx].dur}`; };
    const setPlay = (v) => { playing = v; clearInterval(timer); if (playing) timer = setInterval(tick, 1000); render(); };
    el.querySelector("#mu-play").onclick = () => setPlay(!playing);
    el.querySelector("#mu-next").onclick = () => { idx = (idx + 1) % TRACKS.length; pos = 0; render(); };
    el.querySelector("#mu-prev").onclick = () => { idx = (idx - 1 + TRACKS.length) % TRACKS.length; pos = 0; render(); };
    el.querySelectorAll("[data-tr]").forEach((b) => b.onclick = () => { idx = +b.dataset.tr; pos = 0; setPlay(true); });
    el.querySelector("#mu-vol").oninput = (e) => api.setVolume(+e.target.value);
    el._musicCmd = (c) => {
      if (c === "play") setPlay(true);
      if (c === "pause") setPlay(false);
      if (c === "next") { idx = (idx + 1) % TRACKS.length; pos = 0; render(); }
      if (c === "prev") { idx = (idx - 1 + TRACKS.length) % TRACKS.length; pos = 0; render(); }
    };
    window.__skyMusic = el._musicCmd;
  }
  render();
}

/* ── Photos ── */
export function PhotosApp(el, { api }) {
  const bgs = [
    "linear-gradient(135deg,#123a6d,#7c3aed)", "linear-gradient(135deg,#831843,#ea580c)",
    "linear-gradient(135deg,#065f46,#0ea5e9)", "linear-gradient(135deg,#374151,#92400e)",
    "linear-gradient(135deg,#0f172a,#1e1b4b)", "linear-gradient(135deg,#155e75,#701a75)",
  ];
  el.innerHTML = `<h2>🖼️ Photos</h2><p style="opacity:.75;font-size:13px">Click a photo to set it as your wallpaper.</p>
    <div class="photos-grid">${PHOTOS.map((p) => `<button class="photo" data-wp="${p.wp}" style="background:${bgs[p.wp]}"><span>${p.name}</span></button>`).join("")}</div>`;
  el.querySelectorAll("[data-wp]").forEach((b) => b.onclick = () => { api.setWallpaper(+b.dataset.wp); });
}

/* ── Calendar ── */
export function CalendarApp(el) {
  const now = new Date();
  const y = now.getFullYear(), m = now.getMonth();
  const first = new Date(y, m, 1).getDay();
  const days = new Date(y, m + 1, 0).getDate();
  const cells = [];
  for (let i = 0; i < first; i++) cells.push(`<div class="cal-day dim"></div>`);
  for (let d = 1; d <= days; d++) cells.push(`<div class="cal-day ${d === now.getDate() ? "today" : ""}">${d}</div>`);
  el.innerHTML = `<h2>📅 ${now.toLocaleString(undefined, { month: "long" })} ${y}</h2>
    <div class="cal-grid">${["Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"].map((d) => `<div class="cal-dow">${d}</div>`).join("")}${cells.join("")}</div>
    <p style="margin-top:14px;font-size:13px;opacity:.8">📍 Today: Sky OS launch party — say “Hey Sky, what can you do?”</p>`;
}

/* ── Mail ── */
export function MailApp(el) {
  let sel = -1;
  function render() {
    el.innerHTML = sel < 0 ? `<h2>✉️ Inbox</h2><p style="opacity:.7;font-size:13px;margin-bottom:12px">${MAILS.filter((m) => m.unread).length} unread</p>` +
      MAILS.map((m, i) => `<button class="mail-item" data-i="${i}"><b>${m.unread ? "● " : ""}${m.from}</b> <small style="opacity:.6">· ${m.time}</small><br><b>${m.subject}</b><br><span style="opacity:.7;font-size:13px">${m.preview}</span></button>`).join("")
      : `<button class="btn ghost" id="mail-back">← Inbox</button><h2 style="margin-top:12px">${MAILS[sel].subject}</h2>
         <p style="opacity:.7;font-size:13px">From ${MAILS[sel].from} · ${MAILS[sel].time}</p>
         <div style="white-space:pre-wrap;margin-top:14px;line-height:1.6">${MAILS[sel].body}</div>`;
    el.querySelectorAll("[data-i]").forEach((b) => b.onclick = () => { sel = +b.dataset.i; MAILS[sel].unread = false; render(); });
    const back = el.querySelector("#mail-back");
    if (back) back.onclick = () => { sel = -1; render(); };
  }
  render();
}

/* ── Store ── */
export function StoreApp(el, { api }) {
  const installed = new Set();
  el.innerHTML = `<h2>🛍️ Sky Store</h2><p style="opacity:.75;font-size:13px;margin-bottom:14px">Featured apps for Sky OS</p>` +
    STORE_APPS.map((a, i) => `<div class="store-item">
      <span class="tile" style="background:${a.color}">${a.icon}</span>
      <span style="flex:1"><b>${a.name}</b><br><small style="opacity:.65">${a.cat} · ⭐ ${a.rating} · ${a.size}</small></span>
      <button class="btn" data-store="${i}">Get</button></div>`).join("");
  el.querySelectorAll("[data-store]").forEach((b) => b.onclick = () => {
    const a = STORE_APPS[+b.dataset.store];
    installed.add(a.name);
    b.textContent = "Installed ✓"; b.disabled = true; b.classList.add("ghost");
  });
}

/* ── Weather ── */
export function WeatherApp(el) {
  const days = [["Today", "⛅", "29°"], ["Tue", "☀️", "30°"], ["Wed", "🌦️", "28°"], ["Thu", "☀️", "31°"], ["Fri", "⛈️", "27°"]];
  el.innerHTML = `<div class="weather-big"><div style="font-size:28px">📍 Mombasa, Kenya</div>
    <div class="temp">29°</div><p>Partly cloudy · Feels like 32° · Humidity 78% · Wind 14 km/h</p></div>
    <div class="weather-days">${days.map(([d, i, t]) => `<div><b>${d}</b><div style="font-size:24px;margin:6px 0">${i}</div>${t}</div>`).join("")}</div>
    <p style="text-align:center;margin-top:14px;opacity:.7;font-size:13px">Demo data — a live build would use the Sky Weather service.</p>`;
}

/* ── Clock ── */
export function ClockApp(el) {
  let sec = 0, running = false, timer = null;
  el.innerHTML = `<div class="clock-big" id="clock-big">--:--</div>
    <p style="text-align:center;opacity:.7" id="clock-day"></p>
    <hr style="border:none;border-top:1px solid #ffffff1c;margin:18px 0" />
    <h3 style="text-align:center">⏱ Stopwatch</h3>
    <div class="stopwatch" id="sw-disp">00:00.0</div>
    <div class="row" style="justify-content:center">
      <button class="btn" id="sw-toggle">Start</button>
      <button class="btn ghost" id="sw-reset">Reset</button>
    </div>`;
  const tickClock = () => {
    const n = new Date();
    el.querySelector("#clock-big").textContent = n.toLocaleTimeString([], { hour: "2-digit", minute: "2-digit" });
    el.querySelector("#clock-day").textContent = n.toLocaleDateString(undefined, { weekday: "long", year: "numeric", month: "long", day: "numeric" });
  };
  tickClock();
  const ct = setInterval(() => { if (document.body.contains(el)) tickClock(); else clearInterval(ct); }, 1000);
  const disp = el.querySelector("#sw-disp");
  const fmt = () => `${String(Math.floor(sec / 600)).padStart(2, "0")}:${String(Math.floor(sec / 10) % 60).padStart(2, "0")}.${sec % 10}`;
  el.querySelector("#sw-toggle").onclick = (e) => {
    running = !running;
    e.target.textContent = running ? "Pause" : "Start";
    clearInterval(timer);
    if (running) timer = setInterval(() => { sec++; disp.textContent = fmt(); }, 100);
  };
  el.querySelector("#sw-reset").onclick = () => { sec = 0; disp.textContent = fmt(); };
}
