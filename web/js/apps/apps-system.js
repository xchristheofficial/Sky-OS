/* Sky OS — System apps: Task Manager, Disk Manager, Backup, Help, Contacts.
   Task Manager graphs live CPU/RAM and can end running apps through the
   Control API. Backup exports/imports the full Sky OS user state as JSON.
   Mirrors native-apps/sky-system-monitor, sky-disk-manager, sky-backup,
   sky-help and sky-contacts/ in the blueprint. */
import { flattenFiles, FILE_SYSTEM } from "../os/data.js";

const esc = (s) => String(s ?? "").replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));

/* ─────────────────────── Task Manager ─────────────────────── */
export function TaskManagerApp(el, { api }) {
  let cpu = 24, mem = 46;
  const cpuHist = Array.from({ length: 60 }, () => 20 + Math.random() * 20);
  const memHist = Array.from({ length: 60 }, () => 44 + Math.random() * 6);
  let fakeSeed = {};

  el.innerHTML = `
    <h2>📊 Task Manager</h2>
    <div class="grid2">
      <div><canvas id="tm-cpu" width="320" height="90" class="tm-graph"></canvas><p class="tm-label">CPU <b id="tm-cpu-val">–</b></p></div>
      <div><canvas id="tm-mem" width="320" height="90" class="tm-graph"></canvas><p class="tm-label">Memory <b id="tm-mem-val">–</b></p></div>
    </div>
    <h3 style="margin:16px 0 8px">Processes</h3>
    <div id="tm-list"></div>
    <p style="opacity:.6;font-size:12px;margin-top:10px">Live simulation — values jitter like a real Sky OS under load. “End task” closes the app window.</p>`;

  const drawGraph = (cv, hist, color) => {
    const c = cv.getContext("2d");
    c.clearRect(0, 0, cv.width, cv.height);
    c.fillStyle = "rgba(255,255,255,.05)"; c.fillRect(0, 0, cv.width, cv.height);
    c.strokeStyle = color; c.lineWidth = 2; c.beginPath();
    hist.forEach((v, i) => {
      const x = (i / (hist.length - 1)) * cv.width;
      const y = cv.height - (v / 100) * (cv.height - 8) - 4;
      i === 0 ? c.moveTo(x, y) : c.lineTo(x, y);
    });
    c.stroke();
    c.lineTo(cv.width, cv.height); c.lineTo(0, cv.height); c.closePath();
    c.fillStyle = color.replace(")", ",.18)").replace("rgb", "rgba");
    c.fill();
  };

  const fakeFor = (id) => {
    if (!fakeSeed[id]) fakeSeed[id] = { cpu: 2 + Math.random() * 18, mem: 40 + Math.random() * 260 };
    const f = fakeSeed[id];
    f.cpu = Math.max(0.2, Math.min(60, f.cpu + (Math.random() - 0.5) * 5));
    return f;
  };

  const renderList = () => {
    const running = api.openApps();
    const rows = [
      ...running.map((w) => {
        const f = fakeFor(w.id);
        return `<div class="tm-row"><span style="font-size:18px">${w.icon}</span><b style="flex:1">${esc(w.name)}</b>
          <span class="tm-num">${f.cpu.toFixed(1)}%</span><span class="tm-num">${Math.round(f.mem)} MB</span>
          <button class="btn ghost" data-end="${esc(w.id)}">End task</button></div>`;
      }),
      `<div class="tm-row"><span style="font-size:18px">✦</span><b style="flex:1">Sky AI core</b><span class="tm-num">${(3 + Math.random() * 4).toFixed(1)}%</span><span class="tm-num">128 MB</span><span class="tm-tag">system</span></div>`,
      `<div class="tm-row"><span style="font-size:18px">🪟</span><b style="flex:1">Sky Window Manager</b><span class="tm-num">${(1 + Math.random() * 3).toFixed(1)}%</span><span class="tm-num">86 MB</span><span class="tm-tag">system</span></div>`,
    ];
    el.querySelector("#tm-list").innerHTML = rows.join("");
    el.querySelectorAll("[data-end]").forEach((b) => b.onclick = () => {
      api.closeApp(b.dataset.end);
      api.notify && api.notify(`📊 Ended task: ${b.dataset.end}`);
    });
  };

  const tick = () => {
    if (!document.body.contains(el)) return;
    cpu = Math.max(4, Math.min(92, cpu + (Math.random() - 0.48) * 14));
    mem = Math.max(22, Math.min(88, mem + (Math.random() - 0.5) * 4));
    cpuHist.push(cpu); cpuHist.shift();
    memHist.push(mem); memHist.shift();
    drawGraph(el.querySelector("#tm-cpu"), cpuHist, "rgb(56,189,248)");
    drawGraph(el.querySelector("#tm-mem"), memHist, "rgb(167,139,250)");
    el.querySelector("#tm-cpu-val").textContent = Math.round(cpu) + "%";
    el.querySelector("#tm-mem-val").textContent = Math.round(mem) + "%";
    renderList();
  };
  tick();
  const iv = setInterval(() => { if (document.body.contains(el)) tick(); else clearInterval(iv); }, 900);
}

/* ─────────────────────── Disk Manager ─────────────────────── */
export function DiskManagerApp(el, { api }) {
  let freed = 0;
  const blocks = [
    ["📄 Documents", 12.4, "#38bdf8"], ["🖼️ Pictures", 28.1, "#a78bfa"],
    ["🎵 Music", 9.6, "#f472b6"], ["🎬 Videos", 84.2, "#fb923c"],
    ["📥 Downloads", 6.3, "#34d399"], ["🗜️ Other / cache", 18.8, "#94a3b8"],
  ];
  const total = 256, usedBase = blocks.reduce((a, b) => a + b[1], 0);
  const render = () => {
    const used = usedBase - freed;
    el.innerHTML = `
      <h2>💾 Disk Manager</h2>
      <p style="opacity:.8">SkyFS volume “Sky” — <b>${used.toFixed(1)} GB</b> used of ${total} GB (${(100 - (used / total) * 100).toFixed(0)}% free)</p>
      <div class="disk-bar">${blocks.map(([n, s, c]) => `<span style="width:${(s / total) * 100}%;background:${c}" title="${n}: ${s} GB"></span>`).join("")}
        ${freed ? `<span style="width:${(freed / total) * 100}%;background:repeating-linear-gradient(45deg,#22c55e,#22c55e 6px,#16a34a 6px,#16a34a 12px)" title="Freed ${freed.toFixed(1)} GB"></span>` : ""}</div>
      <div style="margin-top:14px">${blocks.map(([n, s, c]) => `<div class="set-row"><span><span class="dot" style="background:${c}"></span>${n}</span><b>${s.toFixed(1)} GB</b></div>`).join("")}</div>
      <div class="row" style="margin-top:16px">
        <button class="btn" id="dm-clean">🧹 Clean cache (${freed ? "done ✓" : "free ~2.3 GB"})</button>
        <button class="btn ghost" id="dm-check">Check filesystem</button>
      </div>
      <p id="dm-msg" style="margin-top:12px;font-size:13px;opacity:.8"></p>`;
    el.querySelector("#dm-clean").onclick = () => {
      if (!freed) { freed = 2.3; api.notify && api.notify("🧹 Disk cleanup freed 2.3 GB"); }
      render();
      el.querySelector("#dm-msg").textContent = "Cache cleaned ✓ SkyFS journal verified healthy.";
    };
    el.querySelector("#dm-check").onclick = () => {
      el.querySelector("#dm-msg").textContent = "🔍 fsck.sky: 0 errors · 0 bad blocks · snapshots OK · journal clean.";
    };
  };
  render();
}

/* ─────────────────────── Backup ─────────────────────── */
export function BackupApp(el, { api }) {
  const KEY = "skyos-snapshots";
  const loadSnaps = () => { try { return JSON.parse(localStorage.getItem(KEY) || "[]"); } catch { return []; } };

  const render = (msg = "") => {
    const snaps = loadSnaps();
    const files = flattenFiles(FILE_SYSTEM).filter((f) => f.type === "file").length;
    el.innerHTML = `
      <h2>☁️ Sky Backup</h2>
      <p style="opacity:.8">Back up your Sky OS personalisation, notes and settings — or restore from a snapshot.</p>
      <div class="spec-row"><span style="opacity:.7">Files on SkyFS</span><b>${files} files</b></div>
      <div class="spec-row"><span style="opacity:.7">Notes</span><b>${api.state.notes?.length || 0}</b></div>
      <div class="spec-row"><span style="opacity:.7">Last backup</span><b>${snaps[0] ? new Date(snaps[0].at).toLocaleString() : "never"}</b></div>
      <div class="row" style="margin:16px 0;flex-wrap:wrap">
        <button class="btn" id="bk-now">☁️ Back up now</button>
        <button class="btn ghost" id="bk-download">⬇ Download backup (.json)</button>
        <label class="btn ghost" style="cursor:pointer">⬆ Restore file<input type="file" id="bk-file" accept=".json,application/json" hidden /></label>
      </div>
      <h3 style="margin-bottom:8px">Snapshots</h3>
      ${snaps.length ? snaps.map((s, i) => `<div class="set-row"><span>📸 ${esc(s.name)}<br><small style="opacity:.6">${new Date(s.at).toLocaleString()}</small></span>
        <span class="row"><button class="btn ghost" data-restore="${i}">Restore</button><button class="btn ghost" data-del="${i}">Delete</button></span></div>`).join("") : `<p style="opacity:.65">No snapshots yet — press “Back up now”.</p>`}
      ${msg ? `<p style="margin-top:12px;font-weight:600">${esc(msg)}</p>` : ""}`;

    const collect = () => ({
      app: "Sky OS backup", version: 1, exportedAt: new Date().toISOString(),
      settings: { theme: api.state.theme, accent: api.state.accent, wallpaper: api.state.wallpaper, volume: api.state.volume, brightness: api.state.brightness, wifi: api.state.wifi, bluetooth: api.state.bluetooth, airplane: api.state.airplane, nightLight: api.state.nightLight },
      notes: api.state.notes || [],
    });
    const apply = (data) => {
      const s = data.settings || {};
      if (s.theme) api.setTheme(s.theme);
      if (s.accent) api.setAccent(s.accent);
      if (typeof s.wallpaper === "number") api.setWallpaper(s.wallpaper);
      if (typeof s.volume === "number") api.setVolume(s.volume);
      if (typeof s.brightness === "number") api.setBrightness(s.brightness);
      if (Array.isArray(data.notes)) api.saveNotes(data.notes);
    };
    const saveSnap = (data, name) => {
      const snaps2 = loadSnaps();
      snaps2.unshift({ at: Date.now(), name, data });
      try { localStorage.setItem(KEY, JSON.stringify(snaps2.slice(0, 8))); } catch {}
    };

    el.querySelector("#bk-now").onclick = () => {
      saveSnap(collect(), "Manual backup");
      api.notify && api.notify("☁️ Sky backup completed");
      render("✅ Backup completed — snapshot saved.");
    };
    el.querySelector("#bk-download").onclick = () => {
      const blob = new Blob([JSON.stringify(collect(), null, 2)], { type: "application/json" });
      const a = document.createElement("a");
      a.href = URL.createObjectURL(blob);
      a.download = `sky-os-backup-${new Date().toISOString().slice(0, 10)}.json`;
      a.click();
      URL.revokeObjectURL(a.href);
    };
    el.querySelector("#bk-file").onchange = (e) => {
      const f = e.target.files[0];
      if (!f) return;
      f.text().then((txt) => {
        try { apply(JSON.parse(txt)); render("✅ Backup restored — settings & notes applied."); api.notify && api.notify("☁️ Sky backup restored"); }
        catch { render("⚠️ That file is not a valid Sky OS backup."); }
      });
    };
    el.querySelectorAll("[data-restore]").forEach((b) => b.onclick = () => {
      apply(snaps[+b.dataset.restore].data);
      render("✅ Snapshot restored.");
    });
    el.querySelectorAll("[data-del]").forEach((b) => b.onclick = () => {
      const s2 = loadSnaps(); s2.splice(+b.dataset.del, 1);
      localStorage.setItem(KEY, JSON.stringify(s2));
      render("Snapshot deleted.");
    });
  };
  render();
}

/* ─────────────────────── Help ─────────────────────── */
const FAQ = [
  ["How do I talk to Sky AI?", "Click the ✦ Sky AI orb in the taskbar, press 🎙️ and speak (Chrome/Edge), enable the “Hey Sky” wake word, or just type a command like “open Files” — Sky AI controls the whole OS."],
  ["What can Sky AI do?", "Open/close/minimize apps, change theme & wallpaper, volume & brightness, Wi-Fi/Bluetooth/airplane toggles, search your files, create notes, run terminal commands, play music, calculate, take screenshots, and lock/restart/shut down. Ask it “what can you do?” for the list."],
  ["How do I change my wallpaper?", "Settings → Personalization, Photos app (click a photo), or just tell Sky AI: “change wallpaper” / “sunset wallpaper”."],
  ["How do I run Sky OS in QEMU?", "Build the native kernel: `make kernel`, then `make qemu` for a graphical boot, or `make qemu-test` for a headless serial test. See docs/QEMU.md."],
  ["Where are my notes saved?", "Notes are saved automatically in this browser's local storage, and Backup → Download exports everything as JSON."],
  ["Which keyboard shortcuts exist?", "Ctrl/Cmd+K toggles Sky AI. Esc closes menus. In Snake: arrows/WASD. In Terminal: ↑/↓ for history."],
  ["Does voice work in every browser?", "Voice recognition needs Chrome or Edge (Web Speech API). Text commands work everywhere, and the speaker toggle turns spoken replies off."],
  ["How do I add a new Sky AI skill?", "Add an intent in web/js/sky-ai/brain.js, expose the action in web/js/os/control-api.js, and follow examples/sky-ai-plugin/."],
];

export function HelpApp(el) {
  let q = "";
  const render = () => {
    const list = FAQ.filter(([a, b]) => (a + b).toLowerCase().includes(q.toLowerCase()));
    el.innerHTML = `
      <div style="text-align:center"><div class="about-logo">✦</div><h2>Sky OS Help</h2>
      <p style="opacity:.75;margin-bottom:14px">Answers about Sky OS, Sky AI, QEMU testing and more.</p></div>
      <input class="field" id="help-search" placeholder="Search help…" value="${esc(q)}" />
      <div style="margin-top:14px">${list.map(([a, b]) => `<details class="faq-item"><summary>${esc(a)}</summary><p style="margin-top:8px">${esc(b)}</p></details>`).join("") || "<p style='opacity:.65'>No topics match.</p>"}</div>
      <p style="margin-top:16px;text-align:center">Still stuck? Ask Sky AI: <i>“what can you do?”</i></p>`;
    const inp = el.querySelector("#help-search");
    inp.oninput = () => { q = inp.value; const pos = inp.selectionStart; render(); const n = el.querySelector("#help-search"); n.focus(); n.setSelectionRange(pos, pos); };
  };
  render();
}

/* ─────────────────────── Contacts ─────────────────────── */
export function ContactsApp(el, { api }) {
  const KEY = "skyos-contacts";
  const seed = [
    { id: 1, name: "Amina Odhiambo", phone: "+254 712 345 678", email: "amina@example.co.ke", note: "Sky OS launch partner" },
    { id: 2, name: "Brian Mwangi", phone: "+254 733 987 654", email: "brian@example.co.ke", note: "Makerspace Saturdays" },
    { id: 3, name: "Zuri Otieno", phone: "+254 701 555 010", email: "zuri@example.co.ke", note: "Design & wallpapers" },
  ];
  let contacts = (() => { try { const s = JSON.parse(localStorage.getItem(KEY) || "null"); return s?.length ? s : seed; } catch { return seed; } })();
  let q = "";
  const save = () => { try { localStorage.setItem(KEY, JSON.stringify(contacts)); } catch {} };

  const render = () => {
    const list = contacts.filter((c) => (c.name + c.phone + c.email).toLowerCase().includes(q.toLowerCase()));
    el.innerHTML = `
      <h2>👥 Contacts</h2>
      <input class="field" id="ct-search" placeholder="Search contacts…" value="${esc(q)}" style="margin:10px 0" />
      <div class="grid2" style="margin-bottom:14px">
        <input class="field" id="ct-name" placeholder="Name" />
        <input class="field" id="ct-phone" placeholder="Phone (+254 …)" />
        <input class="field" id="ct-email" placeholder="Email" />
        <input class="field" id="ct-note" placeholder="Note (optional)" />
      </div>
      <button class="btn" id="ct-add" style="margin-bottom:14px">➕ Add contact</button>
      ${list.map((c) => `<div class="store-item"><span class="tile" style="background:linear-gradient(135deg,#38bdf8,#6366f1)">${esc(c.name.trim()[0] || "?")}</span>
        <span style="flex:1"><b>${esc(c.name)}</b><br><small style="opacity:.7">${esc(c.phone)} · ${esc(c.email)}${c.note ? " · " + esc(c.note) : ""}</small></span>
        <button class="btn ghost" data-call="${esc(c.name)}">📞 Call</button>
        <button class="btn ghost" data-del="${c.id}">✕</button></div>`).join("") || `<p style="opacity:.65">No contacts found.</p>`}`;

    const inp = el.querySelector("#ct-search");
    inp.oninput = () => { q = inp.value; const pos = inp.selectionStart; render(); const n = el.querySelector("#ct-search"); n.focus(); n.setSelectionRange(pos, pos); };
    el.querySelector("#ct-add").onclick = () => {
      const name = el.querySelector("#ct-name").value.trim();
      if (!name) { api.notify && api.notify("👥 Give the contact a name first"); return; }
      contacts.unshift({ id: Date.now(), name, phone: el.querySelector("#ct-phone").value.trim(), email: el.querySelector("#ct-email").value.trim(), note: el.querySelector("#ct-note").value.trim() });
      save(); render();
      api.notify && api.notify(`👥 Contact added: ${name}`);
    };
    el.querySelectorAll("[data-del]").forEach((b) => b.onclick = () => { contacts = contacts.filter((c) => c.id !== +b.dataset.del); save(); render(); });
    el.querySelectorAll("[data-call]").forEach((b) => b.onclick = () => api.notify && api.notify(`📞 Calling ${b.dataset.call}… (demo)`));
  };
  render();
}
