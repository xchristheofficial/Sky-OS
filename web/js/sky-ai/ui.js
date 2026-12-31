/* Sky OS — Sky AI panel UI (chat + voice controls)
   Mirrors sky-ai/ui/ (orb-avatar, waveform, chat-panel, voice-panel). */

const SUGGESTIONS = [
  "Open Files", "Turn on dark mode", "Change wallpaper", "Play music",
  "Search for report", "Volume up", "What time is it?", "Tell me a joke",
  "Create a note: buy milk", "Run terminal command: skyfetch", "What can you do?",
];

export function mountSkyAIPanel({ ai, voice }) {
  const panel = document.getElementById("ai-panel");
  const msgs = document.getElementById("ai-messages");
  const form = document.getElementById("ai-form");
  const input = document.getElementById("ai-input");
  const orb = document.getElementById("ai-orb");
  const status = document.getElementById("ai-status");
  const micBtn = document.getElementById("ai-mic");
  const live = document.getElementById("ai-live");
  const chips = document.getElementById("ai-chips");
  const speakBtn = document.getElementById("ai-speak-toggle");
  const wakeBtn = document.getElementById("ai-wake-toggle");
  const widgetSub = document.getElementById("ai-widget-sub");

  function setStatus(text, stateName) {
    status.textContent = text;
    orb.className = "ai-orb" + (stateName && stateName !== "idle" ? " " + stateName : "");
    micBtn.classList.toggle("listening", voice.mode !== "idle");
    speakBtn.classList.toggle("active", voice.speakingEnabled);
    wakeBtn.classList.toggle("active", voice.mode === "wake");
    if (widgetSub && stateName && stateName !== "idle") widgetSub.textContent = text;
  }

  function addMsg(text, who) {
    const d = document.createElement("div");
    d.className = "msg " + who;
    d.textContent = text;
    msgs.appendChild(d);
    msgs.scrollTop = msgs.scrollHeight;
    return d;
  }

  async function handleUserText(text, source = "text") {
    if (!text.trim()) return;
    openPanel();
    addMsg(text, "user");
    setStatus("Thinking…", "thinking");
    const typing = document.createElement("div");
    typing.className = "msg ai";
    typing.innerHTML = `<span class="typing"><i></i><i></i><i></i></span>`;
    msgs.appendChild(typing);
    msgs.scrollTop = msgs.scrollHeight;
    const t0 = Date.now();
    const reply = await ai.process(text);
    const wait = Math.max(0, 550 - (Date.now() - t0));
    setTimeout(() => {
      typing.remove();
      addMsg(reply, "ai");
      setStatus(voice.mode === "wake" ? "Listening for “Hey Sky”…" : "Idle — ask me anything", voice.mode === "wake" ? "listening" : "idle");
      voice.speak(reply.split("\n")[0].length > 180 ? reply.slice(0, 180) + "…" : reply);
    }, wait);
  }

  // Wire voice hooks (voice object created before panel)
  voice._bind = ({ onFinal, onInterim, onStatus }) => {
    // hooks were passed at creation; panel re-binds via callbacks below
  };

  chips.innerHTML = SUGGESTIONS.map((s) => `<button class="chip" type="button">${s}</button>`).join("");
  chips.querySelectorAll(".chip").forEach((c) => c.onclick = () => handleUserText(c.textContent));

  form.onsubmit = (e) => {
    e.preventDefault();
    const v = input.value;
    input.value = "";
    handleUserText(v);
  };
  micBtn.onclick = () => {
    openPanel();
    if (voice.mode !== "idle") { voice.stop(); }
    else voice.listenOnce();
    setTimeout(() => setStatus(status.textContent, voice.mode === "idle" ? "idle" : "listening"), 50);
  };
  speakBtn.onclick = () => { voice.setSpeaking(!voice.speakingEnabled); setStatus(status.textContent, "idle"); };
  wakeBtn.onclick = () => {
    openPanel();
    if (voice.mode === "wake") voice.stop();
    else if (voice.startWakeWord()) addMsg("🎙️ Wake word on — say “Hey Sky, open Files” from anywhere. (Chrome/Edge microphone permission required.)", "system");
    setTimeout(() => setStatus(status.textContent, voice.mode === "idle" ? "idle" : "listening"), 50);
  };
  document.getElementById("ai-close").onclick = () => { panel.classList.add("hidden"); if (voice.mode === "once") voice.stop(); };

  function openPanel() { panel.classList.remove("hidden"); setTimeout(() => input.focus(), 60); }
  function togglePanel() { panel.classList.toggle("hidden"); if (!panel.classList.contains("hidden")) setTimeout(() => input.focus(), 60); }

  addMsg("Jambo! ✦ I'm Sky AI — I control this whole OS by voice or text.\n\nTry tapping the microphone and saying “Hey Sky, open the terminal”, or type a command below. I can open apps, change themes & wallpapers, adjust volume, search files, take notes, play music and much more.", "ai");
  if (!voice.supported)
    addMsg("ℹ️ This browser doesn't support speech recognition — typing works perfectly. For voice, try Chrome or Edge.", "system");

  return { openPanel, togglePanel, handleUserText, setStatus, setLive: (t) => (live.textContent = t) };
}
