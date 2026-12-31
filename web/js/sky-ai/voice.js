/* Sky OS — Sky AI Voice engine
   Speech-to-text (Web Speech API) + text-to-speech + "Hey Sky" wake word.
   Mirrors sky-ai/voice/ (speech-to-text, text-to-speech, wakeword,
   audio-pipeline) natively. Gracefully degrades where unsupported. */

export function createVoice(hooks = {}) {
  const SR = window.SpeechRecognition || window.webkitSpeechRecognition;
  const supported = !!SR;
  let rec = null;
  let mode = "idle"; // idle | once | wake
  let speakingEnabled = true;

  function makeRec() {
    const r = new SR();
    r.lang = "en-US";
    r.interimResults = true;
    r.continuous = true;
    return r;
  }

  function stopInternal() {
    try { rec && rec.stop(); } catch {}
    rec = null;
  }

  function setStatus(text, state) {
    hooks.onStatus && hooks.onStatus(text, state);
  }

  function handleResult(e, wakeMode) {
    let interim = "", finalText = "";
    for (let i = e.resultIndex; i < e.results.length; i++) {
      const t = e.results[i][0].transcript;
      if (e.results[i].isFinal) finalText += t; else interim += t;
    }
    if (interim) hooks.onInterim && hooks.onInterim(interim);
    if (!finalText.trim()) return;
    const text = finalText.trim();

    if (wakeMode) {
      const m = text.match(/(?:hey|ok|okay|hi)\s+sky\b[\s,.:]?(.*)/i) || text.match(/^sky\b[\s,.:]?(.*)/i);
      if (m) {
        const cmd = (m[1] || "").trim();
        if (cmd) { hooks.onFinal && hooks.onFinal(cmd); }
        else { setStatus("Yes? I'm listening…", "listening"); hooks.onWake && hooks.onWake(); }
        return;
      }
      return; // keep listening for the wake word
    }
    hooks.onFinal && hooks.onFinal(text);
    if (mode === "once") { mode = "idle"; stopInternal(); setStatus("Idle — ask me anything", "idle"); }
  }

  function start(wakeMode) {
    if (!supported) { setStatus("Voice not supported in this browser — type instead", "idle"); return false; }
    stopInternal();
    try { window.speechSynthesis.cancel(); } catch {}
    rec = makeRec();
    mode = wakeMode ? "wake" : "once";
    rec.onresult = (e) => handleResult(e, wakeMode);
    rec.onerror = (e) => {
      if (e.error === "not-allowed") setStatus("Microphone permission denied — type instead", "idle");
      else if (e.error === "no-speech" && mode === "once") setStatus("I didn't hear anything — try again", "idle");
    };
    rec.onend = () => {
      // Wake mode auto-restarts; one-shot mode ends.
      if (mode === "wake") { try { rec = makeRec(); rec.onresult = (ev) => handleResult(ev, true); rec.onerror = () => {}; rec.onend = rec.onend; rec.start(); } catch {} }
      else rec = null;
    };
    try { rec.start(); } catch {}
    setStatus(wakeMode ? "Listening for “Hey Sky”…" : "Listening… speak now", "listening");
    return true;
  }

  return {
    supported,
    get mode() { return mode; },
    get speakingEnabled() { return speakingEnabled; },
    setSpeaking(v) { speakingEnabled = !!v; if (!v) try { window.speechSynthesis.cancel(); } catch {} },
    listenOnce() { return start(false); },
    startWakeWord() { return start(true); },
    stop() { mode = "idle"; stopInternal(); setStatus("Idle — ask me anything", "idle"); },
    toggleOnce() { if (mode === "once") { this.stop(); return false; } return start(false); },
    speak(text) {
      if (!speakingEnabled || !("speechSynthesis" in window)) return;
      try {
        window.speechSynthesis.cancel();
        const u = new SpeechSynthesisUtterance(text.replace(/[*_`#>]/g, ""));
        u.rate = 1.02; u.pitch = 1.05;
        u.onstart = () => setStatus("Speaking…", "speaking");
        u.onend = () => setStatus("Idle — ask me anything", "idle");
        window.speechSynthesis.speak(u);
      } catch {}
    },
  };
}
