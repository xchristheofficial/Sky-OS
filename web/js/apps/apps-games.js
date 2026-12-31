/* Sky OS — Games app: Snake + Memory Match.
   Snake: canvas engine, keyboard (arrows/WASD), on-screen D-pad,
   speed ramp, persistent hi-score. Memory: 4x4 card matching with
   move counter and timer. Mirrors native-apps/sky-games/. */

export function GamesApp(el, { api }) {
  el.innerHTML = `
    <h2>🎮 Sky Games</h2>
    <div class="row" style="margin-bottom:12px">
      <button class="btn" data-game="snake">🐍 Snake</button>
      <button class="btn ghost" data-game="memory">🃏 Memory Match</button>
    </div>
    <div id="game-body"></div>`;
  const body = el.querySelector("#game-body");
  let cleanup = () => {};

  /* ───────────────── Snake ───────────────── */
  function mountSnake() {
    cleanup = () => {};
    const CELL = 20, N = 20, SIZE = CELL * N;
    let snake, dir, nextDir, food, score, hi, speed, timer = null, alive = false;

    body.innerHTML = `
      <div class="snake-wrap">
        <div class="row" style="justify-content:space-between;width:${SIZE}px;max-width:100%">
          <b>Score: <span id="sn-score">0</span></b>
          <span style="opacity:.75">Hi-score: <span id="sn-hi">0</span></span>
          <span class="row">
            <button class="btn" id="sn-start">▶ Start</button>
            <button class="btn ghost" id="sn-pause">⏸ Pause</button>
          </span>
        </div>
        <canvas id="sn-canvas" width="${SIZE}" height="${SIZE}" tabindex="0"></canvas>
        <div id="sn-msg" style="min-height:22px;margin-top:6px;font-weight:600">Press Start, then use arrow keys / WASD — or the D-pad.</div>
        <div class="dpad">
          <span></span><button data-dir="up">▲</button><span></span>
          <button data-dir="left">◀</button><button data-dir="down">▼</button><button data-dir="right">▶</button>
        </div>
      </div>`;
    const cv = body.querySelector("#sn-canvas");
    const cx = cv.getContext("2d");
    hi = +(localStorage.getItem("skyos-snake-hi") || 0);
    body.querySelector("#sn-hi").textContent = hi;

    const reset = () => {
      snake = [{ x: 10, y: 10 }, { x: 9, y: 10 }, { x: 8, y: 10 }];
      dir = { x: 1, y: 0 }; nextDir = dir;
      score = 0; speed = 130; alive = true;
      placeFood();
      body.querySelector("#sn-score").textContent = 0;
      draw();
    };
    const placeFood = () => {
      do { food = { x: Math.floor(Math.random() * N), y: Math.floor(Math.random() * N) }; }
      while (snake.some((s) => s.x === food.x && s.y === food.y));
    };
    const draw = () => {
      cx.fillStyle = "#0b1120"; cx.fillRect(0, 0, SIZE, SIZE);
      cx.strokeStyle = "#ffffff10";
      cx.lineWidth = 1;
      for (let i = 0; i <= N; i++) {
        cx.beginPath(); cx.moveTo(i * CELL, 0); cx.lineTo(i * CELL, SIZE); cx.stroke();
        cx.beginPath(); cx.moveTo(0, i * CELL); cx.lineTo(SIZE, i * CELL); cx.stroke();
      }
      cx.fillStyle = "#f43f5e";
      cx.beginPath(); cx.arc(food.x * CELL + CELL / 2, food.y * CELL + CELL / 2, CELL / 2.4, 0, Math.PI * 2); cx.fill();
      snake.forEach((s, i) => {
        cx.fillStyle = i === 0 ? "#38bdf8" : "#34d399";
        cx.beginPath();
        cx.roundRect(s.x * CELL + 1.5, s.y * CELL + 1.5, CELL - 3, CELL - 3, 5);
        cx.fill();
      });
    };
    const step = () => {
      if (!document.body.contains(cv)) { clearInterval(timer); return; }
      dir = nextDir;
      const head = { x: snake[0].x + dir.x, y: snake[0].y + dir.y };
      if (head.x < 0 || head.y < 0 || head.x >= N || head.y >= N || snake.some((s) => s.x === head.x && s.y === head.y)) {
        clearInterval(timer); timer = null; alive = false;
        if (score > hi) { hi = score; localStorage.setItem("skyos-snake-hi", hi); }
        body.querySelector("#sn-hi").textContent = hi;
        body.querySelector("#sn-msg").textContent = `💥 Game over! Score ${score} — press Start to play again.`;
        api.notify && api.notify(`🐍 Snake game over — score ${score}`);
        return;
      }
      snake.unshift(head);
      if (head.x === food.x && head.y === food.y) {
        score += 10;
        body.querySelector("#sn-score").textContent = score;
        placeFood();
        if (score % 50 === 0) {
          speed = Math.max(60, speed - 12);
          clearInterval(timer);
          timer = setInterval(step, speed);
          body.querySelector("#sn-msg").textContent = "⚡ Speed up!";
        }
      } else snake.pop();
      draw();
    };
    const start = () => {
      reset();
      clearInterval(timer);
      timer = setInterval(step, speed);
      cv.focus();
      body.querySelector("#sn-msg").textContent = "🐍 Go! Eat the apples.";
    };
    body.querySelector("#sn-start").onclick = start;
    body.querySelector("#sn-pause").onclick = () => { clearInterval(timer); timer = null; body.querySelector("#sn-msg").textContent = "⏸ Paused — Start resumes fresh."; };
    const setDir = (dx, dy) => { if (dir.x !== -dx || dir.y !== -dy) nextDir = { x: dx, y: dy }; };
    const dirs = { up: [0, -1], down: [0, 1], left: [-1, 0], right: [1, 0] };
    body.querySelectorAll("[data-dir]").forEach((b) => b.onclick = () => { const [dx, dy] = dirs[b.dataset.dir]; setDir(dx, dy); cv.focus(); });
    cv.onkeydown = (e) => {
      const map = { ArrowUp: [0, -1], ArrowDown: [0, 1], ArrowLeft: [-1, 0], ArrowRight: [1, 0], w: [0, -1], s: [0, 1], a: [-1, 0], d: [1, 0], W: [0, -1], S: [0, 1], A: [-1, 0], D: [1, 0] };
      if (map[e.key]) { e.preventDefault(); setDir(...map[e.key]); if (!timer && alive) { timer = setInterval(step, speed); } }
      if (e.key === " " && !timer) { e.preventDefault(); start(); }
    };
    reset();
    cleanup = () => clearInterval(timer);
  }

  /* ───────────────── Memory Match ───────────────── */
  function mountMemory() {
    cleanup = () => {};
    const FACES = ["🍎", "🚀", "🎵", "🌴", "🐢", "⭐", "🎨", "🦁"];
    let deck, open, matched, moves, startedAt, timerId;
    body.innerHTML = `
      <div class="row" style="justify-content:space-between;margin-bottom:12px">
        <span>🃏 Moves: <b id="mem-moves">0</b></span>
        <span>⏱ <b id="mem-time">0:00</b></span>
        <button class="btn" id="mem-restart">🔀 New game</button>
      </div>
      <div class="memory-grid" id="mem-grid"></div>
      <div id="mem-msg" style="min-height:22px;margin-top:10px;font-weight:600">Find all 8 pairs!</div>`;
    const fmt = (s) => `${Math.floor(s / 60)}:${String(s % 60).padStart(2, "0")}`;

    function newGame() {
      clearInterval(timerId);
      deck = [...FACES, ...FACES].sort(() => Math.random() - 0.5).map((f) => ({ f, flipped: false, matched: false }));
      open = []; matched = 0; moves = 0; startedAt = Date.now();
      body.querySelector("#mem-moves").textContent = 0;
      body.querySelector("#mem-time").textContent = "0:00";
      body.querySelector("#mem-msg").textContent = "Find all 8 pairs!";
      timerId = setInterval(() => {
        if (!document.body.contains(body)) { clearInterval(timerId); return; }
        body.querySelector("#mem-time").textContent = fmt(Math.floor((Date.now() - startedAt) / 1000));
      }, 500);
      render();
    }
    function render() {
      body.querySelector("#mem-grid").innerHTML = deck.map((c, i) =>
        `<button class="mem-card ${c.flipped || c.matched ? "open" : ""} ${c.matched ? "matched" : ""}" data-i="${i}">${c.flipped || c.matched ? c.f : "✦"}</button>`).join("");
      body.querySelectorAll(".mem-card").forEach((b) => b.onclick = () => flip(+b.dataset.i));
    }
    function flip(i) {
      const card = deck[i];
      if (card.flipped || card.matched || open.length === 2) return;
      card.flipped = true;
      open.push(i);
      render();
      if (open.length === 2) {
        moves++;
        body.querySelector("#mem-moves").textContent = moves;
        const [a, b] = open;
        if (deck[a].f === deck[b].f) {
          deck[a].matched = deck[b].matched = true;
          matched++;
          open = [];
          if (matched === FACES.length) {
            clearInterval(timerId);
            const secs = Math.floor((Date.now() - startedAt) / 1000);
            body.querySelector("#mem-msg").textContent = `🏆 You win! ${moves} moves in ${fmt(secs)}. Sky AI is impressed.`;
            api.notify && api.notify(`🏆 Memory Match won in ${moves} moves (${fmt(secs)})`);
          }
        } else {
          setTimeout(() => { if (document.body.contains(body)) { deck[a].flipped = deck[b].flipped = false; open = []; render(); } }, 650);
        }
      }
    }
    body.querySelector("#mem-restart").onclick = newGame;
    newGame();
    cleanup = () => clearInterval(timerId);
  }

  el.querySelectorAll("[data-game]").forEach((b) => b.onclick = () => {
    cleanup();
    el.querySelectorAll("[data-game]").forEach((x) => { x.classList.toggle("ghost", x !== b); x.classList.toggle("btn", x === b); });
    if (b.dataset.game === "snake") mountSnake(); else mountMemory();
  });
  mountSnake();
}
