/* Sky OS — Essential apps: Files, Browser, Notes/Editor, Terminal, Settings.
   Mirrors native-apps/sky-files, sky-browser, sky-editor, sky-terminal-app,
   sky-settings natively. Each renderer: (bodyEl, ctx{api, app, close}) */
import { FILE_SYSTEM, flattenFiles, iconFor, WALLPAPERS, ACCENTS } from "../os/data.js";
import { runTerminalCommand, TERMINAL_HELP } from "./terminal-core.js";

/* ─────────────────────────── Files ─────────────────────────── */
export function FilesApp(el, { api }) {
  let path = []; // array of folder nodes from root
  let query = api.state.lastFileQuery || "";

  const nodeAt = () => path.reduce((n, name) => (n.children || []).find((c) => c.name === name) || n, FILE_SYSTEM);
  const places = ["Documents", "Pictures", "Music", "Videos", "Downloads", "Projects"];

  function render() {
    const node = nodeAt();
    const results = query ? api.searchFiles(query) : null;
    const items = results || (node.children || []);
    el.innerHTML = `
      <div class="files-layout">
        <aside class="files-side">
          <h4>Places</h4>
          <button data-go="">🏠 Sky Home</button>
          ${places.map((p) => `<button data-go="${p}" class="${path[0] === p ? "sel" : ""}">📁 ${p}</button>`).join("")}
          <h4>Quick actions</h4>
          <button data-place="search">🔍 Search results</button>
          <button id="files-open-store">🛍️ Sky Store</button>
        </aside>
        <div class="files-main">
          <div class="row" style="justify-content:space-between">
            <div class="crumbs">✦ <button data-crumb="-1">Sky</button>${path.map((p, i) => `› <button data-crumb="${i}">${p}</button>`).join("")}</div>
            <input id="files-search" class="field" style="width:190px" placeholder="Search files…" value="${query.replace(/"/g, "&quot;")}" />
          </div>
          ${query ? `<p style="margin-top:8px;opacity:.75;font-size:13px">${results.length} result(s) for “${query}”</p>` : ""}
          <div class="files-grid">
            ${items.map((it) => `
              <button class="file-item" data-name="${it.name.replace(/"/g, "&quot;")}" data-type="${it.type}" data-path="${(it.path || "").replace(/"/g, "&quot;")}">
                <span class="fic">${iconFor(it)}</span><span>${it.name}</span>
              </button>`).join("") || `<p style="opacity:.6">Empty folder</p>`}
          </div>
        </div>
      </div>`;

    el.querySelectorAll("[data-go]").forEach((b) => b.onclick = () => { query = ""; path = b.dataset.go ? [b.dataset.go] : []; render(); });
    el.querySelectorAll("[data-crumb]").forEach((b) => b.onclick = () => { query = ""; path = path.slice(0, +b.dataset.crumb + 1); render(); });
    const s = el.querySelector("#files-search");
    s.oninput = () => { query = s.value.trim(); const pos = s.selectionStart; render(); const n = el.querySelector("#files-search"); n.focus(); n.setSelectionRange(pos, pos); };
    el.querySelector("#files-open-store").onclick = () => api.openApp("store");
    el.querySelectorAll(".file-item").forEach((b) => b.ondblclick = () => {
      if (query) { // jump to parent folder of result
        const parts = b.dataset.path.split("/").slice(1, -1);
        path = parts; query = ""; render();
      } else if (b.dataset.type === "folder") { path = [...path, b.dataset.name]; render(); }
      else if (/\.(mp3)$/i.test(b.dataset.name)) api.openApp("music");
      else if (/\.(jpg|png)$/i.test(b.dataset.name)) api.openApp("photos");
      else api.openApp("editor");
    });
    el.querySelectorAll(".file-item").forEach((b) => b.onclick = () => { el.querySelectorAll(".file-item").forEach((x) => x.style.background = ""); b.style.background = "#ffffff1c"; });
  }
  render();
}

/* ─────────────────────────── Browser ─────────────────────────── */
const WEB_PAGES = {
  "sky://home": () => `<h1>✦ Sky Web</h1><p>Welcome to the Sky Browser home page. Try searching above, or visit:</p>
    <p style="margin-top:12px;line-height:2"><a data-go="sky://news">📰 Sky News</a> · <a data-go="sky://weather">⛅ Weather in Mombasa</a> · <a data-go="sky://about">ℹ️ About Sky OS</a></p>
    <p style="margin-top:14px;opacity:.7">Tip: ask Sky AI — “open browser and search for electric cars”.</p>`,
  "sky://news": () => `<h1>📰 Sky News — Today</h1><p><b>Sky OS 1.0 launches:</b> the first OS whose assistant can control the <i>whole system</i> by voice.</p><p style="margin-top:10px">“Hey Sky, turn on dark mode” now dims millions of screens. Analysts call it “Cortana, reborn — and everywhere.”</p><p style="margin-top:10px">In Mombasa, makerspaces are teaching teenagers to build Sky AI skills this weekend.</p>`,
  "sky://weather": () => `<h1>⛅ Mombasa — 29°C</h1><p>Sunny with sea breeze. High 30°, low 24°. Perfect beach weather. 🌊</p>`,
  "sky://about": () => `<h1>ℹ️ About Sky OS</h1><p>Sky OS is a modern operating system with a glass desktop, 14 built-in apps and <b>Sky AI</b> — a voice/text assistant that controls windows, settings, files, sound, network and power.</p><p style="margin-top:10px">Architecture: <span class="kbd">kernel/</span> <span class="kbd">drivers/</span> <span class="kbd">sky-ai/</span> <span class="kbd">native-apps/</span> — see the repo tree.</p>`,
};

export function BrowserApp(el, { api }) {
  const tabs = [{ url: "sky://home", title: "Sky Home" }];
  let active = 0;
  const pageFor = (url) => WEB_PAGES[url] || WEB_PAGES["sky://home"];

  function searchResults(q) {
    const all = flattenFiles(FILE_SYSTEM).filter((n) => n.path.toLowerCase().includes(q.toLowerCase()));
    const fake = [
      { t: `${q} — Sky Search result`, u: `sky://search?q=${encodeURIComponent(q)}`, d: `Everything about “${q}”: guides, news and videos curated by Sky Search.` },
      { t: `${q} | Sky News`, u: "sky://news", d: `Latest Sky News coverage mentioning ${q}.` },
    ];
    return `<h1>🔍 Results for “${q}”</h1>${fake.map((r) => `<div class="result"><a data-go="${r.u}"><b>${r.t}</b></a><p>${r.d}</p></div>`).join("")}
      ${all.length ? `<h3 style="margin-top:14px">📁 On this Sky OS</h3>${all.slice(0, 6).map((f) => `<div class="result"><b>${iconFor(f)} ${f.path}</b></div>`).join("")}` : ""}`;
  }

  function render() {
    const tab = tabs[active];
    const isSearch = tab.url.startsWith("sky://search");
    el.innerHTML = `
      <div class="browser-tabs">${tabs.map((t, i) => `<button class="tab ${i === active ? "sel" : ""}" data-tab="${i}">${t.title}</button>`).join("")}
        <button class="tab" data-tab="new">＋ New tab</button></div>
      <div class="browser-bar">
        <button class="btn ghost" id="br-back">←</button>
        <input class="field" id="br-url" value="${tab.url.replace(/"/g, "&quot;")}" />
        <button class="btn" id="br-go">Go</button>
      </div>
      <div class="webpage">${isSearch ? searchResults(decodeURIComponent(tab.url.split("q=")[1] || "")) : pageFor(tab.url)()}</div>`;
    el.querySelectorAll("[data-tab]").forEach((b) => b.onclick = () => {
      if (b.dataset.tab === "new") { tabs.push({ url: "sky://home", title: "New Tab" }); active = tabs.length - 1; }
      else active = +b.dataset.tab;
      render();
    });
    const go = () => {
      let u = el.querySelector("#br-url").value.trim();
      if (!u.includes("://")) u = u.includes(" ") || !u.includes(".") ? `sky://search?q=${encodeURIComponent(u)}` : `sky://search?q=${encodeURIComponent(u)}`;
      tabs[active] = { url: u, title: u.replace("sky://", "").split(/[/?]/)[0] || "Page" };
      render();
    };
    el.querySelector("#br-go").onclick = go;
    el.querySelector("#br-url").onkeydown = (e) => { if (e.key === "Enter") go(); };
    el.querySelector("#br-back").onclick = () => { tabs[active] = { url: "sky://home", title: "Sky Home" }; render(); };
    el.querySelectorAll("[data-go]").forEach((a) => a.onclick = () => {
      tabs[active] = { url: a.dataset.go, title: a.dataset.go.replace("sky://", "") };
      render();
    });
    el.querySelector("#br-url").focus();
  }
  render();
  // Sky AI: "search for X in browser"
  el._skySearch = (q) => { tabs[active] = { url: `sky://search?q=${encodeURIComponent(q)}`, title: "Search" }; render(); };
  window.__skyBrowserSearch = el._skySearch;
}

/* ─────────────────────────── Notes / Editor ─────────────────────────── */
export function EditorApp(el, { api }) {
  let notes = api.seedNotes([
    { id: 1, title: "Welcome to Sky Notes", body: "This is your Sky OS notebook.\n\n• Ask Sky AI: “create a note buy milk and bread”\n• Or type in the Terminal: note <text>\n• Everything saves automatically on this device.", date: "31 Dec 2026" },
    { id: 2, title: "Sky OS launch ideas", body: "1. Biggest folder structure ever made for an OS\n2. Sky AI controls everything by voice\n3. Glass desktop + 14 built-in apps", date: "31 Dec 2026" },
  ]);
  let sel = notes[0]?.id;

  function render() {
    const cur = notes.find((n) => n.id === sel) || notes[0];
    el.innerHTML = `
      <div class="notes-layout">
        <aside class="notes-side">
          <button class="btn" id="note-new" style="width:100%;margin-bottom:10px">＋ New note</button>
          ${notes.map((n) => `<button class="note-item ${n.id === cur?.id ? "sel" : ""}" data-id="${n.id}"><b>${n.title}</b><br><small style="opacity:.6">${n.date}</small></button>`).join("")}
        </aside>
        <div class="notes-main">
          <input class="field" id="note-title" value="${(cur?.title || "").replace(/"/g, "&quot;")}" placeholder="Note title" />
          <textarea id="note-body" placeholder="Write something brilliant…">${cur?.body || ""}</textarea>
          <div class="row" style="justify-content:space-between">
            <span style="font-size:12px;opacity:.6" id="note-saved">Saved ✓</span>
            <span class="row"><button class="btn ghost" id="note-del">Delete</button><button class="btn" id="note-save">Save</button></span>
          </div>
        </div>
      </div>`;
    const save = () => {
      const title = el.querySelector("#note-title").value.trim() || "Untitled";
      const body = el.querySelector("#note-body").value;
      if (cur) { cur.title = title; cur.body = body; }
      else { const n = { id: Date.now(), title, body, date: new Date().toLocaleDateString() }; notes.unshift(n); sel = n.id; }
      api.saveNotes(notes);
      el.querySelector("#note-saved").textContent = "Saved ✓ " + new Date().toLocaleTimeString();
    };
    el.querySelector("#note-save").onclick = () => { save(); render(); };
    el.querySelector("#note-new").onclick = () => { save(); const n = { id: Date.now(), title: "", body: "", date: new Date().toLocaleDateString() }; notes.unshift(n); sel = n.id; api.saveNotes(notes); render(); el.querySelector("#note-body").focus(); };
    el.querySelector("#note-del").onclick = () => { notes = notes.filter((n) => n.id !== cur?.id); sel = notes[0]?.id; api.saveNotes(notes); render(); };
    el.querySelectorAll(".note-item").forEach((b) => b.onclick = () => { save(); sel = +b.dataset.id; render(); });
  }
  render();
}

/* ─────────────────────────── Terminal app ─────────────────────────── */
export function TerminalApp(el, { api }) {
  const cwdRef = { path: "" };
  const history = [];
  let histIdx = -1;
  el.innerHTML = `
    <div class="terminal">
      <pre id="term-out"></pre>
      <div class="term-line"><span id="term-prompt">sky@skyos:~$</span><input id="term-in" autocomplete="off" spellcheck="false" /></div>
    </div>`;
  const out = el.querySelector("#term-out");
  const input = el.querySelector("#term-in");
  const print = (t) => { out.textContent += t + "\n"; out.scrollTop = out.scrollHeight; };
  print("Sky Shell 1.0 — Sky OS Terminal. Type \"help\" (or ask Sky AI to use the terminal).");
  const run = (cmd) => {
    print(`sky@skyos:~/${cwdRef.path}$ ${cmd}`);
    const res = runTerminalCommand(cmd, api, cwdRef);
    if (res === "__CLEAR__") out.textContent = "";
    else if (res) print(res);
    el.querySelector("#term-prompt").textContent = `sky@skyos:~/${cwdRef.path}$`;
  };
  el._run = run;
  window.__skyTerminalRun = run;
  input.onkeydown = (e) => {
    if (e.key === "Enter") { const v = input.value; history.unshift(v); histIdx = -1; input.value = ""; run(v); }
    if (e.key === "ArrowUp") { e.preventDefault(); histIdx = Math.min(history.length - 1, histIdx + 1); input.value = history[histIdx] || ""; }
    if (e.key === "ArrowDown") { e.preventDefault(); histIdx = Math.max(-1, histIdx - 1); input.value = history[histIdx] || ""; }
  };
  el.onclick = () => input.focus();
  setTimeout(() => input.focus(), 60);
}

/* ─────────────────────────── Settings ─────────────────────────── */
export function SettingsApp(el, { api }) {
  const s = api.state;
  let pane = "personalization";
  const panes = [
    ["personalization", "🎨 Personalization"], ["system", "💻 System"],
    ["sound-display", "🔊 Sound & Display"], ["network", "📶 Network"], ["about", "ℹ️ About"],
  ];

  function toggleRow(key, label, desc) {
    const on = key === "dark" ? s.theme === "dark" : !!s[key];
    return `<div class="set-row"><div><b>${label}</b><br><small style="opacity:.65">${desc}</small></div>
      <button class="toggle ${on ? "on" : ""}" data-set="${key}"></button></div>`;
  }

  function render() {
    let main = "";
    if (pane === "personalization") {
      main = `<h2>🎨 Personalization</h2><p style="opacity:.75">Wallpaper, theme & accent — Sky AI can change these too: <i>“set wallpaper to sunset”</i>.</p>
        <h3 style="margin-top:16px">Wallpaper</h3>
        <div class="wp-picker">${WALLPAPERS.map((w, i) => `<button class="wp-thumb ${s.wallpaper === i ? "sel" : ""}" data-wp="${i}" style="background:${["linear-gradient(135deg,#123a6d,#7c3aed)","linear-gradient(135deg,#831843,#ea580c)","linear-gradient(135deg,#065f46,#0ea5e9)","linear-gradient(135deg,#374151,#92400e)","linear-gradient(135deg,#0f172a,#1e1b4b)","linear-gradient(135deg,#155e75,#701a75)"][i]}"><span>${w.name}</span></button>`).join("")}</div>
        <h3>Accent colour</h3><div class="row" style="margin-top:10px">${ACCENTS.map((c) => `<button class="swatch ${s.accent === c ? "sel" : ""}" data-accent="${c}" style="background:${c}" title="${c}"></button>`).join("")}</div>
        ${toggleRow("dark", "Dark mode", "Easy on the eyes, day or night")}`;
    } else if (pane === "system") {
      main = `<h2>💻 System</h2>${toggleRow("nightLight", "Night light", "Warmer colours in the evening")}
        <div class="set-row"><div><b>Lock screen</b><br><small style="opacity:.65">Lock this Sky OS session</small></div><button class="btn ghost" id="set-lock">Lock 🔒</button></div>
        <div class="set-row"><div><b>Storage</b><br><small style="opacity:.65">SkyFS · 48 GB free of 256 GB</small></div><button class="btn ghost" id="set-clean">Clean up</button></div>`;
    } else if (pane === "sound-display") {
      main = `<h2>🔊 Sound & Display</h2>
        <div class="set-row"><div><b>Volume</b> <span id="set-vol-val">${s.muted ? 0 : s.volume}%</span></div>
          <input id="set-vol" type="range" min="0" max="100" value="${s.volume}" style="width:190px;accent-color:var(--accent)" /></div>
        <div class="set-row"><div><b>Brightness</b> <span id="set-br-val">${s.brightness}%</span></div>
          <input id="set-br" type="range" min="30" max="100" value="${s.brightness}" style="width:190px;accent-color:var(--accent)" /></div>
        ${toggleRow("muted", "Mute sound", "Silence all audio output")}`;
    } else if (pane === "network") {
      main = `<h2>📶 Network</h2>${toggleRow("wifi", "Wi-Fi", s.wifi ? "Connected to SkyHome-5G" : "Off")}
        ${toggleRow("bluetooth", "Bluetooth", s.bluetooth ? "On — discoverable" : "Off")}
        ${toggleRow("airplane", "Airplane mode", "All radios off")}`;
    } else {
      const i = api.systemInfo();
      main = `<div class="about-logo">✦</div><h2 style="text-align:center">Sky OS 1.0 “Aurora”</h2>
        <p style="text-align:center;opacity:.75">The OS that listens.</p>
        ${[["OS", i.os], ["User", s.user], ["Theme", i.theme], ["Wallpaper", i.wallpaper], ["Brightness", i.brightness + "%"], ["Kernel", "SkyKernel 1.0 · web reference build"], ["Sky AI", "Brain + Voice + Skills (sky-ai/)"]].map(([k, v]) => `<div class="spec-row"><span style="opacity:.7">${k}</span><b>${v}</b></div>`).join("")}`;
    }

    el.innerHTML = `<div class="set-layout">
      <aside class="set-side">${panes.map(([id, label]) => `<button data-pane="${id}" class="${pane === id ? "sel" : ""}">${label}</button>`).join("")}</aside>
      <div class="set-main">${main}</div></div>`;

    el.querySelectorAll("[data-pane]").forEach((b) => b.onclick = () => { pane = b.dataset.pane; render(); });
    el.querySelectorAll("[data-wp]").forEach((b) => b.onclick = () => { api.setWallpaper(+b.dataset.wp); render(); });
    el.querySelectorAll("[data-accent]").forEach((b) => b.onclick = () => { api.setAccent(b.dataset.accent); render(); });
    el.querySelectorAll("[data-set]").forEach((b) => b.onclick = () => {
      const k = b.dataset.set;
      if (k === "dark") api.toggleTheme();
      else api.setToggle(k);
      render();
    });
    const vol = el.querySelector("#set-vol");
    if (vol) vol.oninput = () => { api.setVolume(+vol.value); el.querySelector("#set-vol-val").textContent = vol.value + "%"; };
    const br = el.querySelector("#set-br");
    if (br) br.oninput = () => { api.setBrightness(+br.value); el.querySelector("#set-br-val").textContent = br.value + "%"; };
    el.querySelector("#set-lock") && (el.querySelector("#set-lock").onclick = () => api.lock());
    el.querySelector("#set-clean") && (el.querySelector("#set-clean").onclick = (e) => { e.target.textContent = "Cleaned ✓ 2.3 GB freed"; });
  }
  render();
}
