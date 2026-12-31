/* Sky OS — Notification Center.
   Collects toasts/app events into a bell-badge + slide-down panel.
   Respects Focus (dnd): notifications are stored silently and the
   badge turns into a moon. Mirrors system/core-services/notification-daemon/. */

export function createNotifications(state) {
  const items = [];
  const panel = () => document.getElementById("notifications-panel");
  const list = () => document.getElementById("notif-list");
  const badge = () => document.getElementById("notif-badge");

  function render() {
    const b = badge();
    if (b) {
      b.textContent = state.dnd ? "🌙" : items.length ? String(Math.min(9, items.length)) : "";
      b.classList.toggle("show", items.length > 0 || state.dnd);
    }
    const el = list();
    if (!el) return;
    el.innerHTML = items.length
      ? items.map((n) => `<div class="notif-item"><span class="notif-icon">${n.icon}</span>
          <span style="flex:1"><b>${n.title}</b><br><small style="opacity:.75">${n.body}</small><br><small style="opacity:.5">${n.time}</small></span></div>`).join("")
      : `<p style="opacity:.65;padding:8px">🔔 No notifications yet.<br>Sky AI actions, reminders and system events will land here.</p>`;
  }

  function push(title, body, icon = "✦") {
    items.unshift({ title, body, icon, time: new Date().toLocaleTimeString([], { hour: "numeric", minute: "2-digit" }) });
    if (items.length > 40) items.pop();
    render();
  }

  function toggle() {
    const p = panel();
    if (!p) return;
    p.classList.toggle("hidden");
    if (!p.classList.contains("hidden")) { items.length = 0; render(); } // opening marks read
  }

  const bell = document.getElementById("tray-bell");
  if (bell) bell.onclick = (e) => { e.stopPropagation(); toggle(); };
  const clear = document.getElementById("notif-clear");
  if (clear) clear.onclick = () => { items.length = 0; render(); };

  render();
  return { push, toggle, render, items };
}
