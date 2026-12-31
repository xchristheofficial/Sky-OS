/* Sky OS — Window Manager
   Creates, focuses, drags, minimizes, maximizes and closes app windows.
   Mirrors system/core-services/window-manager/ in the native blueprint. */

let zTop = 10;

export function createWindowManager(container, hooks = {}) {
  const wins = new Map(); // id -> { app, el, body, minimized }

  function focus(id) {
    const w = wins.get(id);
    if (!w) return;
    w.minimized = false;
    w.el.classList.remove("minimized");
    w.el.style.zIndex = ++zTop;
    document.querySelectorAll(".window").forEach((el) => el.classList.toggle("inactive", el !== w.el));
    hooks.onChange && hooks.onChange(list(), id);
  }

  function list() {
    return [...wins.values()].map((w) => ({ id: w.app.id, name: w.app.name, icon: w.app.icon, minimized: w.minimized }));
  }

  function open(app, renderer) {
    if (wins.has(app.id)) { focus(app.id); return wins.get(app.id); }

    const el = document.createElement("section");
    el.className = "window enter";
    el.style.zIndex = ++zTop;
    const baseW = Math.min(700, window.innerWidth - 30);
    const baseH = Math.min(480, window.innerHeight - 110);
    el.style.width = baseW + "px";
    el.style.height = baseH + "px";
    const off = (wins.size % 6) * 28;
    el.style.left = Math.max(8, (window.innerWidth - baseW) / 2 + off - 40) + "px";
    el.style.top = Math.max(6, (window.innerHeight - baseH) / 2 - 30 + off) + "px";
    el.innerHTML = `
      <header class="win-head">
        <div class="win-title"><span>${app.icon}</span><span>${app.name}</span></div>
        <div class="win-controls">
          <button class="win-btn" data-act="min" title="Minimize">—</button>
          <button class="win-btn" data-act="max" title="Maximize / restore">▢</button>
          <button class="win-btn close" data-act="close" title="Close">✕</button>
        </div>
      </header>
      <div class="win-body"></div>`;
    container.appendChild(el);
    requestAnimationFrame(() => el.classList.remove("enter"));

    const rec = { app, el, body: el.querySelector(".win-body"), minimized: false };
    wins.set(app.id, rec);

    el.addEventListener("pointerdown", () => focus(app.id));
    el.querySelectorAll(".win-btn").forEach((b) =>
      b.addEventListener("click", (e) => {
        e.stopPropagation();
        const act = b.dataset.act;
        if (act === "close") close(app.id);
        if (act === "min") toggleMin(app.id);
        if (act === "max") { el.classList.toggle("maximized"); focus(app.id); }
      })
    );

    // Dragging by the title bar
    const head = el.querySelector(".win-head");
    head.addEventListener("pointerdown", (e) => {
      if (e.target.closest(".win-btn") || el.classList.contains("maximized")) return;
      focus(app.id);
      const r = el.getBoundingClientRect();
      const dx = e.clientX - r.left, dy = e.clientY - r.top;
      const move = (ev) => {
        el.style.left = Math.min(window.innerWidth - 80, Math.max(-r.width + 120, ev.clientX - dx)) + "px";
        el.style.top = Math.min(window.innerHeight - 90, Math.max(0, ev.clientY - dy)) + "px";
      };
      const up = () => { window.removeEventListener("pointermove", move); window.removeEventListener("pointerup", up); };
      window.addEventListener("pointermove", move);
      window.addEventListener("pointerup", up);
    });
    head.addEventListener("dblclick", () => el.classList.toggle("maximized"));

    if (renderer) renderer(rec.body, { id: app.id, app, close: () => close(app.id), focus: () => focus(app.id), el });
    focus(app.id);
    return rec;
  }

  function close(id) {
    const w = wins.get(id);
    if (!w) return false;
    w.el.remove();
    wins.delete(id);
    hooks.onChange && hooks.onChange(list(), null);
    return true;
  }

  function toggleMin(id) {
    const w = wins.get(id);
    if (!w) return;
    w.minimized = !w.minimized;
    w.el.classList.toggle("minimized", w.minimized);
    if (!w.minimized) focus(id);
    hooks.onChange && hooks.onChange(list(), id);
  }

  function closeAll() { [...wins.keys()].forEach(close); }

  return { open, close, focus, toggleMin, closeAll, list, isOpen: (id) => wins.has(id), has: (id) => wins.has(id) };
}
