/* Sky OS — Paint app (canvas drawing studio).
   Tools: brush, pencil, eraser, line, rectangle, ellipse, flood-fill.
   Colour palette + custom picker, brush size, undo history, PNG export.
   Mirrors native-apps/sky-paint/ in the blueprint. */

const PALETTE = ["#111827", "#ffffff", "#ef4444", "#f97316", "#facc15", "#22c55e", "#38bdf8", "#6366f1", "#a855f7", "#ec4899", "#92400e", "#64748b"];

export function PaintApp(el, { api }) {
  let tool = "brush";
  let color = "#38bdf8";
  let size = 6;
  let drawing = false;
  let last = null;
  let shapeStart = null;
  let snapshot = null;
  const undoStack = [];

  el.innerHTML = `
    <h2>🎨 Sky Paint</h2>
    <div class="paint-toolbar">
      <div class="paint-tools" id="paint-tools">
        ${[["brush", "🖌️ Brush"], ["pencil", "✏️ Pencil"], ["eraser", "🧽 Eraser"], ["line", "╱ Line"], ["rect", "▢ Rect"], ["ellipse", "◯ Ellipse"], ["fill", "🪣 Fill"]].map(([id, label]) =>
          `<button data-tool="${id}" class="${id === tool ? "sel" : ""}" title="${label}">${label}</button>`).join("")}
      </div>
      <div class="paint-colors" id="paint-colors">
        ${PALETTE.map((c) => `<button class="swatch sm ${c === color ? "sel" : ""}" data-color="${c}" style="background:${c}" title="${c}"></button>`).join("")}
        <input type="color" id="paint-custom" value="${color}" title="Custom colour" />
      </div>
      <label class="paint-size">Size <input type="range" id="paint-size" min="1" max="40" value="${size}" /> <span id="paint-size-val">${size}px</span></label>
    </div>
    <div class="paint-canvas-wrap"><canvas id="paint-canvas" width="880" height="520"></canvas></div>
    <div class="row" style="margin-top:12px;justify-content:space-between">
      <span class="row">
        <button class="btn ghost" id="paint-undo">↩ Undo</button>
        <button class="btn ghost" id="paint-clear">Clear</button>
      </span>
      <button class="btn" id="paint-save">💾 Save PNG</button>
    </div>
    <p style="opacity:.6;font-size:12px;margin-top:8px">Tip: ask Sky AI — “open Paint and draw” (it opens the studio; the art is yours!).</p>`;

  const canvas = el.querySelector("#paint-canvas");
  const ctx = canvas.getContext("2d");
  ctx.fillStyle = "#ffffff";
  ctx.fillRect(0, 0, canvas.width, canvas.height);
  ctx.lineCap = "round";
  ctx.lineJoin = "round";

  const posOf = (e) => {
    const r = canvas.getBoundingClientRect();
    return { x: (e.clientX - r.left) * (canvas.width / r.width), y: (e.clientY - r.top) * (canvas.height / r.height) };
  };
  const pushUndo = () => {
    undoStack.push(canvas.toDataURL());
    if (undoStack.length > 24) undoStack.shift();
  };
  const restore = (img) => { ctx.clearRect(0, 0, canvas.width, canvas.height); ctx.drawImage(img, 0, 0); };

  el.querySelectorAll("[data-tool]").forEach((b) => b.onclick = () => {
    tool = b.dataset.tool;
    el.querySelectorAll("[data-tool]").forEach((x) => x.classList.toggle("sel", x === b));
    canvas.style.cursor = tool === "fill" ? "copy" : "crosshair";
  });
  el.querySelectorAll("[data-color]").forEach((b) => b.onclick = () => {
    color = b.dataset.color;
    el.querySelector("#paint-custom").value = color;
    el.querySelectorAll("[data-color]").forEach((x) => x.classList.toggle("sel", x === b));
  });
  el.querySelector("#paint-custom").oninput = (e) => { color = e.target.value; };
  el.querySelector("#paint-size").oninput = (e) => {
    size = +e.target.value;
    el.querySelector("#paint-size-val").textContent = size + "px";
  };

  function floodFill(startX, startY, fillColor) {
    const img = ctx.getImageData(0, 0, canvas.width, canvas.height);
    const d = img.data;
    const hex = (h) => [parseInt(h.slice(1, 3), 16), parseInt(h.slice(3, 5), 16), parseInt(h.slice(5, 7), 16), 255];
    const [fr, fg, fb, fa] = hex(fillColor);
    const sx = Math.floor(startX), sy = Math.floor(startY);
    const si = (sy * canvas.width + sx) * 4;
    const [tr, tg, tb, ta] = [d[si], d[si + 1], d[si + 2], d[si + 3]];
    if (tr === fr && tg === fg && tb === fb && ta === fa) return;
    const match = (i) => d[i] === tr && d[i + 1] === tg && d[i + 2] === tb && d[i + 3] === ta;
    const stack = [[sx, sy]];
    while (stack.length) {
      const [x, y] = stack.pop();
      let cx = x;
      while (cx >= 0 && match((y * canvas.width + cx) * 4)) cx--;
      cx++;
      let spanUp = false, spanDown = false;
      while (cx < canvas.width && match((y * canvas.width + cx) * 4)) {
        const i = (y * canvas.width + cx) * 4;
        d[i] = fr; d[i + 1] = fg; d[i + 2] = fb; d[i + 3] = fa;
        if (y > 0) {
          const up = match(((y - 1) * canvas.width + cx) * 4);
          if (up && !spanUp) { stack.push([cx, y - 1]); spanUp = true; }
          else if (!up) spanUp = false;
        }
        if (y < canvas.height - 1) {
          const dn = match(((y + 1) * canvas.width + cx) * 4);
          if (dn && !spanDown) { stack.push([cx, y + 1]); spanDown = true; }
          else if (!dn) spanDown = false;
        }
        cx++;
      }
    }
    ctx.putImageData(img, 0, 0);
  }

  canvas.addEventListener("pointerdown", (e) => {
    canvas.setPointerCapture(e.pointerId);
    const p = posOf(e);
    if (tool === "fill") { pushUndo(); floodFill(p.x, p.y, color); return; }
    pushUndo();
    drawing = true;
    last = p;
    shapeStart = p;
    snapshot = new Image();
    snapshot.src = canvas.toDataURL();
    if (tool === "brush" || tool === "pencil" || tool === "eraser") {
      ctx.beginPath();
      ctx.moveTo(p.x, p.y);
      ctx.lineTo(p.x + 0.01, p.y + 0.01);
      ctx.stroke();
    }
  });

  canvas.addEventListener("pointermove", (e) => {
    if (!drawing) return;
    const p = posOf(e);
    if (tool === "brush" || tool === "pencil" || tool === "eraser") {
      ctx.strokeStyle = tool === "eraser" ? "#ffffff" : color;
      ctx.lineWidth = tool === "pencil" ? Math.max(1, size / 3) : size;
      ctx.beginPath();
      ctx.moveTo(last.x, last.y);
      ctx.lineTo(p.x, p.y);
      ctx.stroke();
    } else if (snapshot.complete) {
      restore(snapshot);
      ctx.strokeStyle = color;
      ctx.lineWidth = size;
      ctx.beginPath();
      if (tool === "line") { ctx.moveTo(shapeStart.x, shapeStart.y); ctx.lineTo(p.x, p.y); }
      if (tool === "rect") ctx.rect(shapeStart.x, shapeStart.y, p.x - shapeStart.x, p.y - shapeStart.y);
      if (tool === "ellipse") {
        const rx = Math.abs(p.x - shapeStart.x) / 2, ry = Math.abs(p.y - shapeStart.y) / 2;
        ctx.ellipse((p.x + shapeStart.x) / 2, (p.y + shapeStart.y) / 2, rx, ry, 0, 0, Math.PI * 2);
      }
      ctx.stroke();
    }
    last = p;
  });

  const stop = () => { drawing = false; shapeStart = null; snapshot = null; };
  canvas.addEventListener("pointerup", stop);
  canvas.addEventListener("pointerleave", stop);

  el.querySelector("#paint-undo").onclick = () => {
    const prev = undoStack.pop();
    if (!prev) return;
    const img = new Image();
    img.onload = () => restore(img);
    img.src = prev;
  };
  el.querySelector("#paint-clear").onclick = () => {
    pushUndo();
    ctx.fillStyle = "#ffffff";
    ctx.fillRect(0, 0, canvas.width, canvas.height);
  };
  el.querySelector("#paint-save").onclick = () => {
    const a = document.createElement("a");
    a.href = canvas.toDataURL("image/png");
    a.download = "sky-paint.png";
    a.click();
    api.notify && api.notify("🎨 Painting saved as sky-paint.png");
  };
}
