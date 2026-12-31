/* Sky OS — application registry, mock filesystem & content data.
   Mirrors native-apps/ in the repo root. */

export const APPS = [
  { id: "sky-ai",     name: "Sky AI",       icon: "✦",  color: "linear-gradient(135deg,#38bdf8,#a78bfa,#f472b6)", aliases: ["sky ai", "assistant", "cortana", "voice assistant"], desc: "Your voice & text assistant" },
  { id: "files",      name: "Files",        icon: "📁", color: "linear-gradient(135deg,#fbbf24,#f97316)", aliases: ["file manager", "files", "folder", "explorer"], desc: "Browse your files" },
  { id: "browser",    name: "Sky Browser",  icon: "🧭", color: "linear-gradient(135deg,#38bdf8,#2563eb)", aliases: ["browser", "internet", "web", "surf"], desc: "Browse the web" },
  { id: "editor",     name: "Notes",        icon: "📝", color: "linear-gradient(135deg,#fde68a,#f59e0b)", aliases: ["notes", "editor", "notepad", "text editor", "write"], desc: "Write & save notes" },
  { id: "terminal",   name: "Terminal",     icon: "⌨️", color: "linear-gradient(135deg,#334155,#0f172a)", aliases: ["terminal", "console", "shell", "command prompt", "cmd"], desc: "Command line" },
  { id: "settings",   name: "Settings",     icon: "⚙️", color: "linear-gradient(135deg,#94a3b8,#475569)", aliases: ["settings", "preferences", "control panel"], desc: "System settings" },
  { id: "calculator", name: "Calculator",   icon: "🧮", color: "linear-gradient(135deg,#fb7185,#e11d48)", aliases: ["calculator", "calc"], desc: "Do the maths" },
  { id: "music",      name: "Music",        icon: "🎵", color: "linear-gradient(135deg,#a78bfa,#7c3aed)", aliases: ["music", "player", "songs", "spotify"], desc: "Play music" },
  { id: "photos",     name: "Photos",       icon: "🖼️", color: "linear-gradient(135deg,#34d399,#059669)", aliases: ["photos", "gallery", "pictures", "images"], desc: "Your photo gallery" },
  { id: "calendar",   name: "Calendar",     icon: "📅", color: "linear-gradient(135deg,#f87171,#dc2626)", aliases: ["calendar", "schedule", "date"], desc: "Dates & events" },
  { id: "mail",       name: "Mail",         icon: "✉️", color: "linear-gradient(135deg,#60a5fa,#1d4ed8)", aliases: ["mail", "email", "inbox"], desc: "Your inbox" },
  { id: "store",      name: "Sky Store",    icon: "🛍️", color: "linear-gradient(135deg,#f0abfc,#a21caf)", aliases: ["store", "app store", "shop", "market"], desc: "Get new apps" },
  { id: "weather",    name: "Weather",      icon: "⛅", color: "linear-gradient(135deg,#7dd3fc,#0284c7)", aliases: ["weather", "forecast"], desc: "Weather forecast" },
  { id: "clock",      name: "Clock",        icon: "🕐", color: "linear-gradient(135deg,#e2e8f0,#64748b)", aliases: ["clock", "stopwatch", "timer"], desc: "Time & stopwatch" },
  { id: "paint",      name: "Sky Paint",    icon: "🎨", color: "linear-gradient(135deg,#f472b6,#9333ea)", aliases: ["paint", "drawing", "draw", "canvas", "art"], desc: "Draw & paint" },
  { id: "games",      name: "Games",        icon: "🎮", color: "linear-gradient(135deg,#34d399,#047857)", aliases: ["games", "snake", "memory", "play game", "play snake"], desc: "Snake & Memory Match" },
  { id: "task-manager", name: "Task Manager", icon: "📊", color: "linear-gradient(135deg,#fb7185,#9f1239)", aliases: ["task manager", "performance", "system monitor", "processes"], desc: "CPU, memory & running apps" },
  { id: "contacts",   name: "Contacts",     icon: "👥", color: "linear-gradient(135deg,#2dd4bf,#0f766e)", aliases: ["contacts", "address book", "people"], desc: "Your people" },
  { id: "disk-manager", name: "Disk Manager", icon: "💾", color: "linear-gradient(135deg,#a5b4fc,#4338ca)", aliases: ["disk manager", "storage", "disk", "space"], desc: "SkyFS storage & cleanup" },
  { id: "backup",     name: "Sky Backup",   icon: "☁️", color: "linear-gradient(135deg,#7dd3fc,#0369a1)", aliases: ["backup", "restore", "snapshots"], desc: "Back up & restore Sky OS" },
  { id: "help",       name: "Sky Help",     icon: "❓", color: "linear-gradient(135deg,#fde68a,#d97706)", aliases: ["help", "support", "faq", "questions"], desc: "Help & FAQ" },
];

export const appById = (id) => APPS.find((a) => a.id === id);
export const findAppByName = (q) => {
  if (!q) return null;
  const s = q.toLowerCase().trim();
  return APPS.find((a) => a.name.toLowerCase() === s || a.aliases.some((al) => al === s || s.includes(al))) || null;
};

export const WALLPAPERS = [
  { name: "Aurora Sky", css: "" },
  { name: "Sunset Glow", css: "" },
  { name: "Emerald", css: "" },
  { name: "Graphite", css: "" },
  { name: "Midnight", css: "" },
  { name: "Nebula", css: "" },
];

export const ACCENTS = ["#38bdf8", "#a78bfa", "#f472b6", "#34d399", "#fbbf24", "#fb7185"];

const f = (name, size = "—", date = "31 Dec 2026") => ({ name, type: "file", size, date });
const folder = (name, children = []) => ({ name, type: "folder", children, date: "31 Dec 2026" });

export const FILE_SYSTEM = folder("Sky", [
  folder("Documents", [
    f("Sky OS Vision.docx", "128 KB"), f("Roadmap 2027.pdf", "2.4 MB"),
    f("Family Budget.xlsx", "96 KB"), f("Ideas.txt", "4 KB"),
    folder("Work", [f("Q1 Report.pdf", "1.1 MB"), f("Meeting Notes.txt", "12 KB"), f("Design Brief.fig", "8.9 MB")]),
    folder("Personal", [f("Diary.txt", "30 KB"), f("Recipes.txt", "18 KB")]),
  ]),
  folder("Pictures", [
    f("Beach Sunset.jpg", "3.2 MB"), f("Mombasa Skyline.png", "5.1 MB"),
    f("Mount Kenya.jpg", "4.4 MB"), f("Family Trip 2026.jpg", "6.0 MB"),
    folder("Screenshots", [f("Screenshot 001.png", "890 KB"), f("Screenshot 002.png", "1.2 MB")]),
  ]),
  folder("Music", [
    f("Skyline Dreams.mp3", "7.8 MB"), f("Coastal Breeze.mp3", "6.5 MB"),
    f("Midnight Drive.mp3", "8.1 MB"), f("Morning Rain.mp3", "5.9 MB"),
  ]),
  folder("Videos", [f("Sky OS Launch Trailer.mp4", "84 MB"), f("Family Holiday.mp4", "210 MB")]),
  folder("Downloads", [f("sky-os-wallpaper-pack.zip", "12 MB"), f("invoice-december.pdf", "240 KB")]),
  folder("Projects", [
    folder("sky-ai-demo", [f("main.js", "14 KB"), f("README.md", "3 KB")]),
    folder("personal-website", [f("index.html", "9 KB"), f("style.css", "6 KB"), f("app.js", "11 KB")]),
  ]),
  f("Welcome to Sky OS.txt", "2 KB"),
  f("Passwords (use Vault!).txt", "1 KB"),
]);

export function flattenFiles(node, path = "", out = []) {
  const p = path ? `${path}/${node.name}` : node.name;
  out.push({ ...node, path: p });
  (node.children || []).forEach((c) => flattenFiles(c, p, out));
  return out;
}

export const iconFor = (node) =>
  node.type === "folder" ? "📁" :
  /\.(mp3|wav)$/i.test(node.name) ? "🎵" :
  /\.(mp4|mov)$/i.test(node.name) ? "🎬" :
  /\.(jpg|png|gif|webp|svg)$/i.test(node.name) ? "🖼️" :
  /\.pdf$/i.test(node.name) ? "📕" :
  /\.zip$/i.test(node.name) ? "🗜️" :
  /\.(js|html|css|py|ts)$/i.test(node.name) ? "💻" :
  /\.(xlsx|csv)$/i.test(node.name) ? "📊" :
  /\.(docx)$/i.test(node.name) ? "📘" : "📄";

export const PHOTOS = [
  { name: "Aurora Sky", wp: 0 }, { name: "Sunset Glow", wp: 1 }, { name: "Emerald Hills", wp: 2 },
  { name: "Graphite Dusk", wp: 3 }, { name: "Midnight", wp: 4 }, { name: "Nebula", wp: 5 },
  { name: "Coast Light", wp: 5 }, { name: "Sky Garden", wp: 2 },
];

export const MAILS = [
  { from: "Sky Team", subject: "Welcome to Sky OS ✦", preview: "Your new OS is ready. Meet Sky AI — say “Hey Sky” and ask it to do anything.", body: "Welcome to Sky OS!\n\nSky AI lives in your taskbar. Click the ✦ orb, press the microphone, or type a command like “open music” or “turn on dark mode” and Sky AI will do it for you.\n\n— The Sky Team", time: "09:00", unread: true },
  { from: "Design Weekly", subject: "The future of desktop design", preview: "Glass, voice and AI-first interfaces are reshaping how we use computers…", body: "This week: glassmorphism grows up, voice joins the taskbar, and assistants stop being chatbots and start controlling the whole system.\n\nSky OS is a great example of the trend.", time: "08:15", unread: true },
  { from: "Mombasa Makerspace", subject: "Workshop: Build your first Sky app", preview: "Join us Saturday 10:00 — bring a laptop, leave with a working Sky OS app.", body: "Hello maker!\n\nWorkshop this Saturday at 10:00, Mombasa Makerspace.\n\nBring a laptop — we will build a Sky AI plugin together.", time: "Yesterday", unread: false },
  { from: "Cloud Backup", subject: "Your backup completed successfully", preview: "All documents, photos and notes were backed up to Sky Cloud.", body: "Backup completed.\n\n2,418 files · 1.9 GB · encrypted with your Sky key.", time: "Yesterday", unread: false },
];

export const TRACKS = [
  { title: "Skyline Dreams", artist: "Coastal Breeze Band", dur: "3:42" },
  { title: "Midnight Drive", artist: "Neon Coast", dur: "4:05" },
  { title: "Morning Rain", artist: "Luna Fields", dur: "3:18" },
  { title: "Aurora", artist: "Skyline Orchestra", dur: "5:01" },
  { title: "Ocean Eyes", artist: "Mombasa Sound", dur: "3:57" },
];

export const STORE_APPS = [
  { name: "Sky Paint Studio", icon: "🎨", color: "linear-gradient(135deg,#f472b6,#ec4899)", cat: "Creativity", rating: "4.9", size: "18 MB" },
  { name: "Focus Timer Pro", icon: "🎯", color: "linear-gradient(135deg,#34d399,#059669)", cat: "Productivity", rating: "4.8", size: "4 MB" },
  { name: "Sky VPN Shield", icon: "🛡️", color: "linear-gradient(135deg,#60a5fa,#2563eb)", cat: "Security", rating: "4.7", size: "9 MB" },
  { name: "Pixel Racing", icon: "🏎️", color: "linear-gradient(135deg,#fbbf24,#d97706)", cat: "Games", rating: "4.6", size: "240 MB" },
  { name: "CodePad Sky", icon: "👨‍💻", color: "linear-gradient(135deg,#a78bfa,#7c3aed)", cat: "Developer", rating: "4.9", size: "31 MB" },
  { name: "Smart Home Hub", icon: "🏠", color: "linear-gradient(135deg,#2dd4bf,#0d9488)", cat: "Smart Home", rating: "4.5", size: "12 MB" },
];
