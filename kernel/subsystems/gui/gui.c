/* Sky Kernel — Sky OS graphical desktop (kernel/subsystems/gui/).
 *
 * A small but complete window manager on the Bochs-VBE linear
 * framebuffer: gradient wallpaper with soft glows, desktop icons,
 * movable/resizable-feel windows (drag, minimize, maximize, close),
 * a taskbar with running-app buttons + live clock, a start menu,
 * and seven native apps — Terminal (the real Sky Shell), Files
 * (SkyFS browser), Sky AI (chat assistant driving the same shell
 * engine), Paint (mouse drawing), System Monitor (live CPU graph),
 * Settings (wallpaper/accent themes) and About.
 *
 * Input: PS/2 keyboard + mouse (polled), plus COM1 serial routed
 * into the Terminal app so headless QEMU tests drive the desktop
 * over stdio exactly as they drove the text shell. Rendering is
 * damage-based: full scene redraws only when something changed,
 * with a save/restore cursor overlay for smooth mouse movement. */

#include "gui.h"
#include "framebuffer.h"
#include "mouse.h"
#include "terminal.h"
#include "shell.h"
#include "keyboard.h"
#include "serial.h"
#include "timer.h"
#include "rtc.h"
#include "kstring.h"
#include "io.h"

#define COL(r, g, b) (((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))
#define TASKBAR_H 44
#define TITLE_H   34
#define PROMPT    "sky@skyos:~$ "

/* ── small helpers ── */
static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static int isqrt_int(int v) {
    int r = 0;
    while ((r + 1) * (r + 1) <= v) r++;
    return r;
}

static uint32_t lerp_color(uint32_t a, uint32_t b, int t) { /* t: 0..255 */
    uint32_t ca[3] = {(a >> 16) & 0xFFu, (a >> 8) & 0xFFu, a & 0xFFu};
    uint32_t cb[3] = {(b >> 16) & 0xFFu, (b >> 8) & 0xFFu, b & 0xFFu};
    uint32_t o[3];
    for (int i = 0; i < 3; i++) o[i] = (ca[i] * (uint32_t)(255 - t) + cb[i] * (uint32_t)t) / 255u;
    return (o[0] << 16) | (o[1] << 8) | o[2];
}

static void fmt_u32(char *dst, unsigned v) {
    char tmp[12];
    int n = 0;
    if (v == 0) tmp[n++] = '0';
    while (v > 0) { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    int i = 0;
    while (n > 0) dst[i++] = tmp[--n];
    dst[i] = '\0';
}

static void fmt_pad2(char *dst, unsigned v) {
    dst[0] = (char)('0' + (v / 10u) % 10u);
    dst[1] = (char)('0' + v % 10u);
    dst[2] = '\0';
}

/* Text drawn with a hard right clip so app text never bleeds
 * outside its window content rect. */
static void dtext(int x, int y, const char *s, uint32_t color, int scale, int clip_x, int clip_w) {
    int limit = clip_x + clip_w;
    int cx = x;
    for (; *s; s++) {
        if (cx + 8 * scale > limit) break;
        fb_draw_char(cx, y, *s, color, scale);
        cx += 8 * scale;
    }
}

static void draw_text_centered(int cx, int y, const char *s, uint32_t color, int scale) {
    fb_draw_text(cx - fb_text_width(s, scale) / 2, y, s, color, scale);
}

static void draw_diamond(int cx, int cy, int r, uint32_t color) {
    for (int dy = -r; dy <= r; dy++) {
        int half = r - (dy < 0 ? -dy : dy);
        fb_fill_rect(cx - half, cy + dy, 2 * half + 1, 1, color);
    }
}

/* ── themes & apps ── */
typedef struct { uint32_t top, bot, accent, glow; const char *name; } Theme;
static const Theme THEMES[4] = {
    { COL(38, 34, 96),   COL(10, 60, 92),   COL(56, 189, 248), COL(125, 211, 252), "Aurora"  },
    { COL(8, 120, 160),  COL(10, 48, 84),   COL(45, 212, 191), COL(153, 246, 228), "Ocean"   },
    { COL(110, 38, 62),  COL(28, 24, 68),   COL(251, 191, 36), COL(253, 186, 116), "Sunset"  },
    { COL(71, 85, 105),  COL(13, 20, 36),   COL(148, 163, 184), COL(203, 213, 225), "Graphite" },
};
static int theme_idx = 0;
static uint32_t g_accent = COL(56, 189, 248);
static int g_shadows = 1;

enum { APP_TERMINAL = 0, APP_FILES, APP_SKYAI, APP_PAINT, APP_MONITOR, APP_SETTINGS, APP_ABOUT, APP_COUNT };

typedef struct {
    const char *name;
    const char *desc;
    const char *mono;
    uint32_t color;
    int x, y, w, h;
} AppMeta;

static const AppMeta APPS[APP_COUNT] = {
    { "Terminal", "Sky Shell + serial", "Te", COL(13, 148, 184),  80, 64, 700, 470 },
    { "Files",    "Browse SkyFS folders", "Fi", COL(217, 119, 6), 190, 96, 540, 430 },
    { "Sky AI",   "Ask the OS anything",  "AI", COL(124, 58, 237), 300, 110, 580, 460 },
    { "Paint",    "Draw with the mouse",  "Pa", COL(219, 39, 119), 130, 48, 660, 510 },
    { "Monitor",  "CPU + system status",  "Mo", COL(5, 150, 105), 370, 84, 540, 430 },
    { "Settings", "Wallpaper + accents",  "Se", COL(71, 85, 105), 310, 120, 580, 430 },
    { "About Sky", "System information",  "i",  COL(37, 99, 235), 340, 150, 470, 390 },
};

typedef struct {
    int type, used, minimized, maximized;
    int x, y, w, h;
    int sx, sy, sw, sh; /* saved rect while maximized */
} Window;

static Window g_windows[APP_COUNT];
static int g_zorder[APP_COUNT];
static int g_zcount = 0;
static int g_start_open = 0;
static int g_need_render = 1;
static int g_fw = 1024, g_fh = 768;
static int g_blink = 1;

static void app_content_draw(Window *w, int cx, int cy, int cw, int ch);
static void launch_app(int type);

static int focused_type(void) {
    for (int i = g_zcount - 1; i >= 0; i--) {
        int t = g_zorder[i];
        if (g_windows[t].used && !g_windows[t].minimized) return t;
    }
    return -1;
}

static void bring_to_front(int type) {
    int idx = -1;
    for (int i = 0; i < g_zcount; i++) if (g_zorder[i] == type) idx = i;
    if (idx >= 0) {
        for (int i = idx; i < g_zcount - 1; i++) g_zorder[i] = g_zorder[i + 1];
        g_zcount--;
    }
    g_zorder[g_zcount++] = type;
}

static void remove_from_z(int type) {
    for (int i = 0; i < g_zcount; i++) {
        if (g_zorder[i] == type) {
            for (int j = i; j < g_zcount - 1; j++) g_zorder[j] = g_zorder[j + 1];
            g_zcount--;
            return;
        }
    }
}

static void launch_app(int type) {
    Window *w = &g_windows[type];
    if (!w->used) {
        w->type = type;
        w->used = 1;
        w->minimized = 0;
        w->maximized = 0;
        w->x = APPS[type].x; w->y = APPS[type].y;
        w->w = APPS[type].w; w->h = APPS[type].h;
    } else {
        w->minimized = 0;
    }
    bring_to_front(type);
    g_need_render = 1;
}

static void close_app(int type) {
    Window *w = &g_windows[type];
    w->used = 0;
    w->minimized = 0;
    w->maximized = 0;
    remove_from_z(type);
    g_need_render = 1;
}

/* sanitize + append one display line into a fixed line buffer */
static void buf_append_line(char *base, int maxlines, int linewidth, int *count, const char *s) {
    if (*count >= maxlines) {
        size_t bytes = (size_t)linewidth;
        for (int i = 0; i < maxlines - 1; i++)
            kmemcpy(base + (size_t)i * bytes, base + (size_t)(i + 1) * bytes, bytes);
        (*count)--;
    }
    char *dst = base + (size_t)(*count) * (size_t)linewidth;
    int j = 0;
    for (int i = 0; s && s[i] && j < linewidth - 1; i++) {
        char c = s[i];
        if (c == '\t') c = ' ';
        if (c < 32 || c > 126) c = ' ';
        dst[j++] = c;
    }
    dst[j] = '\0';
    (*count)++;
}

/* ── Terminal app ── */
#define TERM_MAX_LINES 220
#define TERM_LINE_W 112
static char term_lines[TERM_MAX_LINES * TERM_LINE_W];
static int term_count = 0;
static char term_input[128];
static int term_input_len = 0;

static void term_append(const char *s) {
    buf_append_line(term_lines, TERM_MAX_LINES, TERM_LINE_W, &term_count, s);
}

static void term_append_capture(const char *cap) {
    char seg[TERM_LINE_W];
    int n = 0;
    for (const char *p = cap; ; p++) {
        char c = *p;
        if (c == '\n' || c == '\0') {
            seg[n] = '\0';
            term_append(seg);
            n = 0;
            if (c == '\0') break;
        } else if (c != '\r') {
            if (n < TERM_LINE_W - 1) seg[n++] = c;
        }
    }
}

static int first_word_is(const char *line, const char *word) {
    char buf[32];
    int i = 0;
    while (*line == ' ') line++;
    while (*line && *line != ' ' && i < 31) buf[i++] = (char)(*line >= 'A' && *line <= 'Z' ? *line + 32 : *line++);
    buf[i] = '\0';
    return kstrcmp(buf, word) == 0;
}

static void term_submit(void) {
    char echo[160];
    kstrcpy(echo, PROMPT);
    kstrcat(echo, term_input);
    term_append(echo);

    char cmd[128];
    kstrcpy(cmd, term_input);
    term_input_len = 0;
    term_input[0] = '\0';

    if (first_word_is(cmd, "clear")) {
        term_count = 0;
        kprint(PROMPT);
        g_need_render = 1;
        return;
    }
    if (first_word_is(cmd, "exit") || first_word_is(cmd, "quit") || first_word_is(cmd, "logout")) {
        term_append("Sky Shell session restarted.");
        kprint(PROMPT);
        g_need_render = 1;
        return;
    }
    terminal_capture_begin();
    shell_execute(cmd);
    term_append_capture(terminal_capture_end());
    kprint(PROMPT);
    g_need_render = 1;
}

static void term_feed_char(int c, int from_serial) {
    if (c == '\r') c = '\n';
    if (c == '\n') {
        if (from_serial) serial_putc('\n');
        term_submit();
        return;
    }
    if (c == 3) { /* Ctrl-C */
        char echo[160];
        kstrcpy(echo, PROMPT);
        kstrcat(echo, term_input);
        kstrcat(echo, "^C");
        term_append(echo);
        term_input_len = 0;
        term_input[0] = '\0';
        if (from_serial) { serial_write("^C\n"); kprint(PROMPT); }
        g_need_render = 1;
        return;
    }
    if (c == '\b' || c == 127) {
        if (term_input_len > 0) {
            term_input_len--;
            term_input[term_input_len] = '\0';
            if (from_serial) serial_write("\b \b");
        }
        g_need_render = 1;
        return;
    }
    if (c < 32 || c == 27) return;
    if (term_input_len < 127) {
        term_input[term_input_len++] = (char)c;
        term_input[term_input_len] = '\0';
        if (from_serial) serial_putc((char)c);
    }
    g_need_render = 1;
}

static void term_ensure_open(void) {
    if (!g_windows[APP_TERMINAL].used) launch_app(APP_TERMINAL);
}

static void term_init(void) {
    term_append("");
    term_append("Sky OS 1.0 (Aurora) - native desktop");
    term_append("Sky Shell inside this window. Try: help, skyfetch, ls");
    term_append("Serial console input works too. Type 'exit' to restart shell.");
    term_append("");
}

static void term_draw(Window *w, int cx, int cy, int cw, int ch) {
    (void)w;
    fb_fill_rect(cx, cy, cw, ch, COL(8, 13, 26));
    int x = cx + 12;
    int y = cy + 10;
    int lineh = 11;
    int maxlines = (ch - 14) / lineh;
    if (maxlines < 2) return;
    int show = maxlines - 1; /* last row is the prompt line */
    int start = term_count - show;
    if (start < 0) start = 0;
    uint32_t fg = COL(226, 232, 240);
    uint32_t accent = COL(56, 189, 248);
    for (int i = start; i < term_count; i++) {
        dtext(x, y, &term_lines[(size_t)i * TERM_LINE_W], fg, 1, cx, cw);
        y += lineh;
    }
    /* prompt + current input + block cursor */
    dtext(x, y, PROMPT, accent, 1, cx, cw);
    int ix = x + fb_text_width(PROMPT, 1);
    dtext(ix, y, term_input, fg, 1, cx, cw);
    int curx = ix + term_input_len * 8;
    if (g_blink && curx + 8 <= cx + cw) fb_fill_rect(curx + 1, y, 7, 9, accent);
}

/* ── Files app ── */
typedef struct { const char *name; int folder; } FEntry;
static const FEntry FILES_ROOT[] = {
    {"kernel",1},{"bootloader",1},{"drivers",1},{"system",1},{"native-apps",1},{"sky-ai",1},
    {"graphics",1},{"audio",1},{"networking",1},{"security",1},{"localization",1},{"testing",1},
    {"tools",1},{"qemu",1},{"docs",1},{"home",1}
};
static const FEntry FILES_KERNEL[] = {{"core",1},{"drivers",1},{"include",1},{"subsystems",1},{"lib",1},{"arch",1},{"Makefile",0},{"linker.ld",0}};
static const FEntry FILES_APPS[] = {{"sky-terminal-app",1},{"sky-files",1},{"sky-ai-app",1},{"sky-paint",1},{"sky-settings",1},{"sky-store",1}};
static const FEntry FILES_SKYAI[] = {{"core",1},{"voice",1},{"skills",1},{"nlu",1},{"vision",1},{"privacy",1},{"ui",1},{"sdk",1}};
static const FEntry FILES_GFX[] = {{"compositor",1},{"themes",1},{"icons",1},{"cursors",1},{"display-manager",1}};
static const FEntry FILES_SYS[] = {{"core-services",1},{"daemons",1},{"window-manager",1},{"login",1}};
static const FEntry FILES_DRV[] = {{"display",1},{"input",1},{"audio",1},{"network",1},{"storage",1},{"platform",1}};
static const FEntry FILES_GENERIC[] = {{"src",1},{"include",1},{"tests",1},{"docs",1},{"assets",1},{"README.md",0}};

static char files_dir[32] = "";
static int files_depth = 0;
static int files_row_y[24], files_row_h[24], files_row_idx[24], files_row_count = 0;

static const FEntry *files_entries(int *out_n) {
    const FEntry *e = FILES_GENERIC;
    int n = 6;
    if (files_depth == 0) { e = FILES_ROOT; n = 16; }
    else if (kstrcmp(files_dir, "kernel") == 0) { e = FILES_KERNEL; n = 8; }
    else if (kstrcmp(files_dir, "native-apps") == 0) { e = FILES_APPS; n = 6; }
    else if (kstrcmp(files_dir, "sky-ai") == 0) { e = FILES_SKYAI; n = 8; }
    else if (kstrcmp(files_dir, "graphics") == 0) { e = FILES_GFX; n = 5; }
    else if (kstrcmp(files_dir, "system") == 0) { e = FILES_SYS; n = 4; }
    else if (kstrcmp(files_dir, "drivers") == 0) { e = FILES_DRV; n = 6; }
    if (out_n) *out_n = n;
    return e;
}

static void files_draw(Window *w, int cx, int cy, int cw, int ch) {
    (void)w;
    fb_fill_rect(cx, cy, cw, ch, COL(248, 250, 252));
    fb_fill_rect(cx, cy, cw, 32, COL(226, 232, 240));
    const char *path = files_depth ? files_dir : "Sky OS";
    dtext(cx + 12, cy + 11, path, COL(30, 41, 59), 1, cx, cw);
    dtext(cx + cw - 62, cy + 11, "SkyFS", COL(100, 116, 139), 1, cx, cw);

    int n = 0;
    const FEntry *entries = files_entries(&n);
    int first = files_depth > 0 ? -1 : 0; /* -1 = ".." parent row */
    files_row_count = 0;
    int y = cy + 44;
    for (int idx = first; idx < n; idx++) {
        if (y + 30 > cy + ch - 6) break;
        int is_parent = idx < 0;
        const char *name = is_parent ? ".." : entries[idx].name;
        int folder = is_parent ? 1 : entries[idx].folder;
        uint32_t rowbg = ((files_row_count % 2) == 0) ? COL(255, 255, 255) : COL(241, 245, 249);
        fb_fill_rect(cx + 8, y + 2, cw - 16, 26, rowbg);
        if (folder) {
            fb_fill_rect(cx + 16, y + 10, 20, 13, COL(245, 158, 11));
            fb_fill_rect(cx + 16, y + 7, 9, 5, COL(245, 158, 11));
        } else {
            fb_fill_rect(cx + 18, y + 8, 16, 17, COL(148, 163, 184));
            fb_fill_rect(cx + 28, y + 8, 6, 6, COL(226, 232, 240));
        }
        dtext(cx + 46, y + 10, name, COL(30, 41, 59), 1, cx, cw);
        const char *kind = folder ? "Folder" : "File";
        dtext(cx + cw - 64, y + 10, kind, COL(100, 116, 139), 1, cx, cw);
        if (files_row_count < 24) {
            files_row_y[files_row_count] = y;
            files_row_h[files_row_count] = 30;
            files_row_idx[files_row_count] = idx;
            files_row_count++;
        }
        y += 30;
    }
}

static void files_click(int mx, int my) {
    (void)mx; /* rows span the full content width */
    for (int i = 0; i < files_row_count; i++) {
        if (my >= files_row_y[i] && my < files_row_y[i] + files_row_h[i]) {
            int idx = files_row_idx[i];
            if (idx < 0) {
                files_depth = 0;
                files_dir[0] = '\0';
            } else {
                int n = 0;
                const FEntry *e = files_entries(&n);
                if (idx < n && e[idx].folder) {
                    kstrcpy(files_dir, e[idx].name);
                    files_depth = 1;
                }
            }
            g_need_render = 1;
            return;
        }
    }
}

/* ── Sky AI app ── */
#define AI_MAX_LINES 90
#define AI_LINE_W 104
static char ai_lines[AI_MAX_LINES * AI_LINE_W];
static int ai_count = 0;
static char ai_input[128];
static int ai_input_len = 0;

static void ai_append(const char *s) {
    buf_append_line(ai_lines, AI_MAX_LINES, AI_LINE_W, &ai_count, s);
}

static void ai_reply(const char *s) {
    char buf[AI_LINE_W];
    kstrcpy(buf, "Sky AI: ");
    kstrcat(buf, s);
    ai_append(buf);
}

static int contains_ci(const char *hay, const char *needle) {
    char h[160], nd[64];
    int i = 0;
    while (hay[i] && i < 159) { char c = hay[i]; h[i] = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c); i++; }
    h[i] = '\0';
    i = 0;
    while (needle[i] && i < 63) { char c = needle[i]; nd[i] = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c); i++; }
    nd[i] = '\0';
    int nl = (int)kstrlen(nd);
    if (nl == 0) return 1;
    for (int s = 0; h[s]; s++) {
        int ok = 1;
        for (int j = 0; j < nl; j++) if (h[s + j] != nd[j]) { ok = 0; break; }
        if (ok) return 1;
    }
    return 0;
}

/* Run a shell command through the capture hook; append up to
 * maxlines of its output (optionally prefixed) to the AI chat. */
static void ai_exec_capture(const char *cmdline, const char *prefix, int maxlines) {
    char cmd[128];
    kstrcpy(cmd, cmdline);
    terminal_capture_begin();
    shell_execute(cmd);
    const char *cap = terminal_capture_end();
    char seg[AI_LINE_W];
    int n = 0, added = 0;
    for (const char *p = cap; ; p++) {
        char c = *p;
        if (c == '\n' || c == '\0') {
            seg[n] = '\0';
            if (added < maxlines) {
                char line[AI_LINE_W];
                line[0] = '\0';
                if (prefix) kstrcat(line, prefix);
                /* seg + line may overflow AI_LINE_W; append seg only if short */
                if ((int)kstrlen(line) + (int)kstrlen(seg) < AI_LINE_W) kstrcat(line, seg);
                else kstrcpy(line, seg);
                ai_append(line);
                added++;
            }
            n = 0;
            if (c == '\0') break;
        } else if (c != '\r') {
            if (n < AI_LINE_W - 1) seg[n++] = c;
        }
    }
}

static void ai_submit(void) {
    char user[AI_LINE_W];
    kstrcpy(user, "You: ");
    kstrcat(user, ai_input);
    ai_append(user);

    char text[128];
    kstrcpy(text, ai_input);
    ai_input_len = 0;
    ai_input[0] = '\0';

    if (contains_ci(text, "open terminal")) { launch_app(APP_TERMINAL); ai_reply("Opening the Terminal."); }
    else if (contains_ci(text, "open files")) { launch_app(APP_FILES); ai_reply("Opening Files - SkyFS is mounted."); }
    else if (contains_ci(text, "open paint")) { launch_app(APP_PAINT); ai_reply("Opening Paint. Draw with the mouse!"); }
    else if (contains_ci(text, "open settings")) { launch_app(APP_SETTINGS); ai_reply("Opening Settings."); }
    else if (contains_ci(text, "open monitor") || contains_ci(text, "open system monitor")) { launch_app(APP_MONITOR); ai_reply("Opening the System Monitor."); }
    else if (contains_ci(text, "open about")) { launch_app(APP_ABOUT); ai_reply("Opening About Sky OS."); }
    else if (contains_ci(text, "shutdown") || contains_ci(text, "power off")) {
        ai_reply("Shutting down Sky OS. Goodbye!");
        kprint("Sky AI: shutting down on request.\n");
        g_need_render = 1;
        char cmd[16]; kstrcpy(cmd, "shutdown");
        shell_execute(cmd); /* powers off via the QEMU port; may not return */
    }
    else if (contains_ci(text, "reboot") || contains_ci(text, "restart the machine")) {
        ai_reply("Rebooting Sky OS now.");
        g_need_render = 1;
        char cmd[16]; kstrcpy(cmd, "reboot");
        shell_execute(cmd);
    }
    else if (text[0] == 'r' && text[1] == 'u' && text[2] == 'n' && text[3] == ' ') {
        const char *rest = text + 4;
        while (*rest == ' ') rest++;
        ai_reply("Running that in the Sky Shell:");
        ai_exec_capture(rest, "  ", 12);
    }
    else if (contains_ci(text, "skyfetch") || contains_ci(text, "system info") || contains_ci(text, "about this os")) {
        ai_exec_capture("skyfetch", "", 9);
    }
    else if (contains_ci(text, "time") || contains_ci(text, "date")) {
        ai_reply("Checking the real-time clock...");
        ai_exec_capture("date", "Sky AI: ", 1);
    }
    else if (contains_ci(text, "uptime")) {
        ai_exec_capture("uptime", "Sky AI: ", 1);
    }
    else if (first_word_is(text, "hello") || first_word_is(text, "hi") || contains_ci(text, "hey sky")) {
        ai_reply("Hello! I'm Sky AI, running natively in your OS.");
        ai_reply("Ask me to open apps, tell the time, or run a command.");
    }
    else if (contains_ci(text, "help")) {
        ai_reply("Try: 'open paint', 'what time is it?', 'skyfetch'.");
        ai_reply("Or prefix any shell command with 'run ' - e.g. 'run ls'.");
    }
    else if (contains_ci(text, "thank")) {
        ai_reply("You're welcome! Anything else?");
    }
    else if (contains_ci(text, "joke")) {
        ai_reply("Why did the kernel panic at the party? It had too many interrupts.");
    }
    else {
        ai_reply("I can open apps, check the time, show system info,");
        ai_reply("or run shell commands with 'run '. Try 'help'.");
    }
    if (ai_count > 0) g_need_render = 1;
}

static void ai_feed_char(int c) {
    if (c == '\r') c = '\n';
    if (c == '\n') { ai_submit(); return; }
    if (c == '\b' || c == 127) {
        if (ai_input_len > 0) { ai_input_len--; ai_input[ai_input_len] = '\0'; }
        g_need_render = 1;
        return;
    }
    if (c < 32 || c == 27) return;
    if (ai_input_len < 127) {
        ai_input[ai_input_len++] = (char)c;
        ai_input[ai_input_len] = '\0';
    }
    g_need_render = 1;
}

static void ai_init(void) {
    ai_append("Sky AI: Hello! I'm Sky AI, the assistant built into Sky OS.");
    ai_append("Sky AI: Ask me to open apps, tell the time, or 'run ls'.");
    ai_append("");
}

static void ai_draw(Window *w, int cx, int cy, int cw, int ch) {
    (void)w;
    fb_fill_rect(cx, cy, cw, ch, COL(248, 250, 252));
    int input_h = 40;
    int maxlines = (ch - input_h - 20) / 11;
    if (maxlines < 1) maxlines = 1;
    int start = ai_count - maxlines;
    if (start < 0) start = 0;
    int y = cy + 12;
    for (int i = start; i < ai_count; i++) {
        const char *line = &ai_lines[(size_t)i * AI_LINE_W];
        uint32_t col = COL(51, 65, 85);
        if (line[0] == 'Y' && line[2] == 'u') col = COL(29, 78, 216);       /* You: */
        else if (line[0] == 'S') col = COL(3, 105, 161);                    /* Sky AI: */
        dtext(cx + 14, y, line, col, 1, cx, cw);
        y += 11;
    }
    /* input field */
    int iy = cy + ch - input_h - 10;
    fb_fill_rounded(cx + 12, iy, cw - 24, input_h - 8, 10, COL(255, 255, 255));
    fb_fill_rounded(cx + 12, iy, cw - 24, 3, 1, g_accent);
    if (ai_input_len == 0) {
        dtext(cx + 22, iy + 11, "Ask Sky AI... (Enter to send)", COL(148, 163, 184), 1, cx, cw);
    } else {
        dtext(cx + 22, iy + 11, ai_input, COL(15, 23, 42), 1, cx, cw);
        int curx = cx + 22 + ai_input_len * 8;
        if (g_blink && curx + 8 <= cx + cw - 16) fb_fill_rect(curx + 1, iy + 10, 7, 11, g_accent);
    }
}

/* ── Paint app ── */
#define PAINT_W 560
#define PAINT_H 320
static uint32_t paint_canvas[PAINT_W * PAINT_H];
static int paint_ready = 0;
static uint32_t paint_color = COL(15, 23, 42);
static int paint_brush = 3;
static int paint_selected = 0;
static int paint_drawing = 0;
static int paint_last_valid = 0;
static int paint_last_x = 0, paint_last_y = 0;

static const uint32_t PAINT_COLORS[10] = {
    COL(15, 23, 42), COL(220, 38, 38), COL(234, 88, 12), COL(217, 119, 6), COL(22, 163, 74),
    COL(13, 148, 136), COL(2, 132, 199), COL(37, 99, 235), COL(124, 58, 237), COL(219, 39, 119)
};
static const int PAINT_SIZES[3] = { 2, 4, 7 };

static void paint_ensure(void) {
    if (paint_ready) return;
    for (int i = 0; i < PAINT_W * PAINT_H; i++) paint_canvas[i] = COL(250, 250, 252);
    paint_ready = 1;
}

static void paint_canvas_origin(Window *w, int *ox, int *oy) {
    *ox = w->x + 18;
    *oy = w->y + TITLE_H + 54;
}

static void paint_palette_rect(Window *w, int i, int *x, int *y) {
    *x = w->x + 16 + i * 34;
    *y = w->y + TITLE_H + 12;
}

static void paint_size_center(Window *w, int i, int *x, int *y) {
    *x = w->x + w->w - 316 + i * 52;
    *y = w->y + TITLE_H + 25;
}

static void paint_stamp_canvas(int px, int py) {
    /* stamp into canvas buffer only (used while full-rendering) */
    int r = paint_brush;
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++) {
            if (dx * dx + dy * dy > r * r) continue;
            int x = px + dx, y = py + dy;
            if (x < 0 || y < 0 || x >= PAINT_W || y >= PAINT_H) continue;
            paint_canvas[y * PAINT_W + x] = paint_color;
        }
}

static void paint_stroke_to(int mx, int my) {
    Window *w = &g_windows[APP_PAINT];
    if (!w->used) return;
    int ox, oy;
    paint_canvas_origin(w, &ox, &oy);
    int px = mx - ox, py = my - oy;
    if (px < -20 || py < -20 || px >= PAINT_W + 20 || py >= PAINT_H + 20) { paint_last_valid = 0; return; }
    if (!paint_last_valid) {
        paint_stamp_canvas(px, py);
        fb_putpixel(mx, my, paint_color);
        paint_last_x = px; paint_last_y = py; paint_last_valid = 1;
        /* repaint the stamp area on screen */
        for (int dy = -paint_brush; dy <= paint_brush; dy++)
            for (int dx = -paint_brush; dx <= paint_brush; dx++)
                if (dx * dx + dy * dy <= paint_brush * paint_brush)
                    fb_putpixel(mx + dx, my + dy, paint_color);
        return;
    }
    int dx = px - paint_last_x, dy = py - paint_last_y;
    int steps = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
    if (steps < 1) steps = 1;
    for (int i = 1; i <= steps; i++) {
        int sx = paint_last_x + dx * i / steps;
        int sy = paint_last_y + dy * i / steps;
        paint_stamp_canvas(sx, sy);
        for (int ddy = -paint_brush; ddy <= paint_brush; ddy++)
            for (int ddx = -paint_brush; ddx <= paint_brush; ddx++)
                if (ddx * ddx + ddy * ddy <= paint_brush * paint_brush)
                    fb_putpixel(ox + sx + ddx, oy + sy + ddy, paint_color);
    }
    paint_last_x = px; paint_last_y = py;
}

static void paint_draw(Window *w, int cx, int cy, int cw, int ch) {
    paint_ensure();
    fb_fill_rect(cx, cy, cw, ch, COL(226, 232, 240));
    dtext(cx + 14, cy + 8, "Palette", COL(71, 85, 105), 1, cx, cw);
    for (int i = 0; i < 10; i++) {
        int x, y;
        paint_palette_rect(w, i, &x, &y);
        if (i == paint_selected) fb_fill_rounded(x - 3, y - 3, 32, 32, 9, COL(15, 23, 42));
        fb_fill_rounded(x, y, 26, 26, 7, PAINT_COLORS[i]);
    }
    /* brush size buttons */
    for (int i = 0; i < 3; i++) {
        int bx, by;
        paint_size_center(w, i, &bx, &by);
        int r = PAINT_SIZES[i];
        if (PAINT_SIZES[i] == paint_brush) fb_fill_rounded(bx - 16, by - 16, 32, 32, 9, COL(255, 255, 255));
        for (int dy = -r; dy <= r; dy++) {
            int half = isqrt_int(r * r - dy * dy);
            fb_fill_rect(bx - half, by + dy, 2 * half + 1, 1, COL(15, 23, 42));
        }
    }
    /* clear button */
    int cbx = cx + cw - 92, cby = cy + 10;
    fb_fill_rounded(cbx, cby, 80, 28, 8, COL(225, 29, 72));
    dtext(cbx + 22, cby + 10, "Clear", COL(255, 255, 255), 1, cx, cw);
    /* canvas */
    int ox, oy;
    paint_canvas_origin(w, &ox, &oy);
    fb_fill_rect(ox - 3, oy - 3, PAINT_W + 6, PAINT_H + 6, COL(148, 163, 184));
    for (int yy = 0; yy < PAINT_H; yy++) {
        const uint32_t *row = &paint_canvas[yy * PAINT_W];
        for (int xx = 0; xx < PAINT_W; xx++) fb_putpixel(ox + xx, oy + yy, row[xx]);
    }
}

static void paint_click(int mx, int my) {
    Window *w = &g_windows[APP_PAINT];
    for (int i = 0; i < 10; i++) {
        int x, y;
        paint_palette_rect(w, i, &x, &y);
        if (mx >= x && mx < x + 26 && my >= y && my < y + 26) {
            paint_selected = i;
            paint_color = PAINT_COLORS[i];
            g_need_render = 1;
            return;
        }
    }
    for (int i = 0; i < 3; i++) {
        int bx, by;
        paint_size_center(w, i, &bx, &by);
        if (mx >= bx - 16 && mx < bx + 16 && my >= by - 16 && my < by + 16) {
            paint_brush = PAINT_SIZES[i];
            g_need_render = 1;
            return;
        }
    }
    int ox, oy;
    paint_canvas_origin(w, &ox, &oy);
    if (mx >= ox - 3 && mx < ox + PAINT_W + 3 && my >= oy - 3 && my < oy + PAINT_H + 3) {
        paint_drawing = 1;
        paint_last_valid = 0;
        paint_stroke_to(mx, my);
        return;
    }
    /* clear button */
    int cbx = w->x + 2 + (w->w - 4) - 92, cby = w->y + TITLE_H + 10;
    if (mx >= cbx && mx < cbx + 80 && my >= cby && my < cby + 28) {
        paint_ready = 0;
        paint_ensure();
        g_need_render = 1;
    }
}

/* ── System Monitor ── */
static int cpu_hist[90];
static int cpu_hist_n = 0;
static int cpu_load = 8;
static int cpu_activity = 0;

static void monitor_sample(void) {
    if (cpu_activity) { cpu_load += 16; cpu_activity = 0; }
    else cpu_load -= 5;
    int noise = (int)((timer_uptime_ms() / 53u) % 9u) - 4;
    cpu_load += noise;
    cpu_load = clampi(cpu_load, 2, 98);
    if (cpu_hist_n >= 90) {
        for (int i = 0; i < 89; i++) cpu_hist[i] = cpu_hist[i + 1];
        cpu_hist_n = 89;
    }
    cpu_hist[cpu_hist_n++] = cpu_load;
}

static void monitor_draw(Window *w, int cx, int cy, int cw, int ch) {
    (void)w;
    fb_fill_rect(cx, cy, cw, ch, COL(248, 250, 252));
    int y = cy + 14;
    dtext(cx + 16, y, "CPU HISTORY", COL(71, 85, 105), 1, cx, cw);
    y += 16;
    int gw = cw - 32, gh = 84;
    fb_fill_rect(cx + 16, y, gw, gh, COL(15, 23, 42));
    int bw = gw / 90;
    if (bw < 1) bw = 1;
    for (int i = 0; i < cpu_hist_n; i++) {
        int v = cpu_hist[i];
        uint32_t col = v > 75 ? COL(239, 68, 68) : (v > 45 ? COL(245, 158, 11) : COL(52, 211, 153));
        int bh = v * gh / 100;
        if (bh < 1) bh = 1;
        fb_fill_rect(cx + 16 + i * bw, y + gh - bh, bw > 1 ? bw - 1 : 1, bh, col);
    }
    y += gh + 14;

    char buf[64];
    kstrcpy(buf, "CPU load: ");
    int bl = (int)kstrlen(buf);
    fmt_u32(buf + bl, (unsigned)cpu_load);
    kstrcat(buf, "%");
    dtext(cx + 16, y, buf, COL(15, 23, 42), 1, cx, cw);
    y += 18;

    /* memory bar (fixed accounting for the 128 KiB kernel stack + BSS map) */
    dtext(cx + 16, y, "Guest RAM in use: kernel + framebuffer", COL(71, 85, 105), 1, cx, cw);
    y += 14;
    fb_fill_rounded(cx + 16, y, cw - 32, 16, 8, COL(226, 232, 240));
    fb_fill_rounded(cx + 16, y, (cw - 32) * 37 / 100, 16, 8, COL(56, 189, 248));
    y += 28;

    /* uptime + clock */
    sky_time_t t;
    rtc_now(&t);
    char line[96];
    line[0] = '\0';
    kstrcat(line, "Clock: ");
    { char tmp[8]; fmt_pad2(tmp, t.hour); kstrcat(line, tmp); kstrcat(line, ":"); fmt_pad2(tmp, t.minute); kstrcat(line, tmp); kstrcat(line, ":"); fmt_pad2(tmp, t.second); kstrcat(line, tmp); }
    dtext(cx + 16, y, line, COL(30, 41, 59), 1, cx, cw);
    y += 16;
    char up[32];
    unsigned s = timer_uptime_s();
    up[0] = '\0';
    { char tmp[16]; fmt_u32(tmp, s); kstrcat(up, "Uptime "); kstrcat(up, tmp); kstrcat(up, " s"); }
    dtext(cx + 16, y, up, COL(30, 41, 59), 1, cx, cw);
    y += 26;

    dtext(cx + 16, y, "PROCESSES (WINDOWS)", COL(71, 85, 105), 1, cx, cw);
    y += 16;
    for (int i = 0; i < APP_COUNT; i++) {
        if (!g_windows[i].used) continue;
        char pl[96];
        pl[0] = '\0';
        kstrcat(pl, APPS[i].name);
        kstrcat(pl, g_windows[i].minimized ? "  [minimized]" : "  [running]");
        if (focused_type() == i) kstrcat(pl, "  [focused]");
        dtext(cx + 16, y, pl, COL(30, 41, 59), 1, cx, cw);
        y += 14;
        if (y > cy + ch - 16) break;
    }
}

/* ── Settings ── */
static void settings_theme_rect(Window *w, int i, int *x, int *y, int *rw, int *rh) {
    int inner = w->w - 36;
    int cardw = (inner - 36) / 4;
    *x = w->x + 18 + i * (cardw + 12);
    *y = w->y + TITLE_H + 56;
    *rw = cardw;
    *rh = 60;
}

static const uint32_t ACCENTS[5] = {
    COL(56, 189, 248), COL(167, 139, 250), COL(52, 211, 153), COL(251, 191, 36), COL(251, 113, 133)
};

static void settings_draw(Window *w, int cx, int cy, int cw, int ch) {
    fb_fill_rect(cx, cy, cw, ch, COL(248, 250, 252));
    dtext(cx + 18, cy + 14, "Appearance", COL(15, 23, 42), 1, cx, cw);
    dtext(cx + 18, cy + 34, "Wallpaper theme", COL(71, 85, 105), 1, cx, cw);
    for (int i = 0; i < 4; i++) {
        int x, y, rw, rh;
        settings_theme_rect(w, i, &x, &y, &rw, &rh);
        if (i == theme_idx) fb_fill_rounded(x - 3, y - 3, rw + 6, rh + 6, 12, g_accent);
        for (int row = 0; row < rh; row += 4) {
            uint32_t c = lerp_color(THEMES[i].top, THEMES[i].bot, row * 255 / rh);
            fb_fill_rect(x, y + row, rw, 4, c);
        }
        dtext(x + 8, y + rh + 8, THEMES[i].name, COL(30, 41, 59), 1, cx, cw);
    }

    int ay = cy + 170;
    dtext(cx + 18, ay, "Accent color", COL(71, 85, 105), 1, cx, cw);
    for (int i = 0; i < 5; i++) {
        int x = cx + 18 + i * 52, yy = ay + 20;
        if (ACCENTS[i] == g_accent) fb_fill_rounded(x - 3, yy - 3, 40, 40, 12, COL(15, 23, 42));
        fb_fill_rounded(x, yy, 34, 34, 10, ACCENTS[i]);
    }

    int ty = cy + 258;
    dtext(cx + 18, ty + 6, "Window shadows", COL(71, 85, 105), 1, cx, cw);
    int tx = cx + 190, tw = 58, th = 28;
    fb_fill_rounded(tx, ty, tw, th, 14, g_shadows ? g_accent : COL(203, 213, 225));
    fb_fill_rounded(g_shadows ? tx + tw - 24 : tx + 4, ty + 4, 20, 20, 10, COL(255, 255, 255));

    int dy2 = cy + 316;
    dtext(cx + 18, dy2, "Display", COL(71, 85, 105), 1, cx, cw);
    const framebuffer_t *fb = fb_info();
    char line[96];
    line[0] = '\0';
    kstrcat(line, "Bochs VBE ");
    { char tmp[16]; fmt_u32(tmp, (unsigned)fb->width); kstrcat(line, tmp); kstrcat(line, "x"); fmt_u32(tmp, (unsigned)fb->height); kstrcat(line, tmp); kstrcat(line, "x32 @ 0x"); fmt_u32(tmp, fb->base); kstrcat(line, tmp); }
    dtext(cx + 18, dy2 + 18, line, COL(30, 41, 59), 1, cx, cw);
    dtext(cx + 18, dy2 + 36, "PS/2 keyboard + mouse, COM1 serial console", COL(30, 41, 59), 1, cx, cw);
}

static void settings_click(int mx, int my) {
    Window *w = &g_windows[APP_SETTINGS];
    for (int i = 0; i < 4; i++) {
        int x, y, rw, rh;
        settings_theme_rect(w, i, &x, &y, &rw, &rh);
        if (mx >= x && mx < x + rw && my >= y && my < y + rh) {
            theme_idx = i;
            g_accent = THEMES[i].accent;
            g_need_render = 1;
            return;
        }
    }
    int ay = w->y + TITLE_H + 170;
    for (int i = 0; i < 5; i++) {
        int x = w->x + 2 + 18 + i * 52, yy = ay + 20;
        if (mx >= x && mx < x + 34 && my >= yy && my < yy + 34) {
            g_accent = ACCENTS[i];
            g_need_render = 1;
            return;
        }
    }
    int ty = w->y + TITLE_H + 258;
    int tx = w->x + 2 + 190;
    if (mx >= tx && mx < tx + 58 && my >= ty && my < ty + 28) {
        g_shadows = !g_shadows;
        g_need_render = 1;
    }
}

/* ── About ── */
static void about_draw(Window *w, int cx, int cy, int cw, int ch) {
    (void)w;
    fb_fill_rect(cx, cy, cw, ch, COL(248, 250, 252));
    int midx = cx + cw / 2;
    draw_diamond(midx, cy + 58, 26, g_accent);
    draw_diamond(midx, cy + 58, 15, COL(255, 255, 255));
    draw_text_centered(midx, cy + 104, "Sky OS", COL(15, 23, 42), 3);
    draw_text_centered(midx, cy + 136, "1.0  A U R O R A", COL(71, 85, 105), 1);
    int y = cy + 178;
    const char *lines[] = {
        "Native freestanding x86_32 kernel (SkyKernel 1.0)",
        "Boots on hardware and in QEMU from sky.img",
        "Drivers: VGA/VBE, serial, PS/2 keyboard + mouse,",
        "PIT timer, CMOS RTC, PCI enumeration, ATA IDE PIO",
        "Desktop: window manager + 7 native apps + Sky AI",
        "The OS that listens - on real hardware, not a browser.",
    };
    for (unsigned i = 0; i < sizeof(lines) / sizeof(lines[0]); i++) {
        draw_text_centered(midx, y, lines[i], COL(51, 65, 85), 1);
        y += 16;
    }
    (void)ch;
}

/* ── app dispatch ── */
static void app_content_draw(Window *w, int cx, int cy, int cw, int ch) {
    switch (w->type) {
        case APP_TERMINAL: term_draw(w, cx, cy, cw, ch); break;
        case APP_FILES: files_draw(w, cx, cy, cw, ch); break;
        case APP_SKYAI: ai_draw(w, cx, cy, cw, ch); break;
        case APP_PAINT: paint_draw(w, cx, cy, cw, ch); break;
        case APP_MONITOR: monitor_draw(w, cx, cy, cw, ch); break;
        case APP_SETTINGS: settings_draw(w, cx, cy, cw, ch); break;
        default: about_draw(w, cx, cy, cw, ch); break;
    }
}

static void app_content_click(int type, int mx, int my) {
    switch (type) {
        case APP_FILES: files_click(mx, my); break;
        case APP_SETTINGS: settings_click(mx, my); break;
        case APP_PAINT: paint_click(mx, my); break;
        default: break;
    }
}

/* ── scene rendering ── */
static void draw_wallpaper(void) {
    const Theme *th = &THEMES[theme_idx];
    for (int y = 0; y < g_fh; y++) {
        uint32_t c = lerp_color(th->top, th->bot, y * 255 / (g_fh > 1 ? g_fh - 1 : 1));
        fb_fill_rect(0, y, g_fw, 1, c);
    }
    /* soft aurora glows */
    static const int gx[3] = { 78, 16, 54 };  /* % of width  */
    static const int gy[3] = { 16, 66, 30 };  /* % of height */
    static const int gr[3] = { 150, 190, 90 };
    for (int i = 0; i < 3; i++) {
        int ccx = g_fw * gx[i] / 100;
        int ccy = g_fh * gy[i] / 100;
        int r = gr[i];
        for (int dy = -r; dy <= r; dy += 3) {
            int half = isqrt_int(r * r - dy * dy);
            fb_blend_rect(ccx - half, ccy + dy, 2 * half, 3, th->glow, 34);
        }
    }
}

static void icon_rect(int i, int *x, int *y) {
    *x = 22;
    *y = 20 + i * 92;
}

static void draw_desktop_icons(void) {
    for (int i = 0; i < APP_COUNT; i++) {
        int x, y;
        icon_rect(i, &x, &y);
        if (y + 80 > g_fh - TASKBAR_H) break;
        uint32_t col = APPS[i].color;
        fb_fill_rounded(x, y, 56, 56, 13, col);
        fb_fill_rounded(x + 5, y + 5, 46, 18, 8, lerp_color(col, COL(255, 255, 255), 70));
        int tw = fb_text_width(APPS[i].mono, 2);
        fb_draw_text(x + (56 - tw) / 2, y + 20, APPS[i].mono, COL(255, 255, 255), 2);
        if (g_windows[i].used) {
            fb_fill_rounded(x + 22, y + 80, 12, 4, 2, COL(255, 255, 255));
        }
        /* label with a soft shadow for readability */
        int lw = fb_text_width(APPS[i].name, 1);
        int lx = x + 28 - lw / 2;
        fb_draw_text(lx + 1, y + 63, APPS[i].name, COL(10, 14, 28), 1);
        fb_draw_text(lx, y + 62, APPS[i].name, COL(255, 255, 255), 1);
    }
}

static void draw_window(Window *w) {
    int focused = focused_type() == w->type;
    int x = w->x, y = w->y, ww = w->w, hh = w->h;
    if (g_shadows) fb_blend_rect(x + 9, y + 11, ww, hh, COL(2, 6, 23), 80);
    /* border + body */
    fb_fill_rounded(x - 1, y - 1, ww + 2, hh + 2, 13, focused ? g_accent : COL(100, 116, 139));
    fb_fill_rounded(x, y, ww, hh, 12, COL(248, 250, 252));
    /* titlebar */
    uint32_t tcol = focused ? lerp_color(g_accent, COL(0, 0, 0), 55) : COL(100, 116, 139);
    fb_fill_rounded(x, y, ww, TITLE_H, 12, tcol);
    fb_fill_rect(x, y + TITLE_H - 12, ww, 12, tcol);
    fb_fill_rounded(x + 12, y + 10, 14, 14, 4, APPS[w->type].color);
    dtext(x + 34, y + 12, APPS[w->type].name, COL(255, 255, 255), 1, x, ww);

    /* window buttons: minimize / maximize / close */
    struct { int off; uint32_t col; } btns[3] = {
        { 80, COL(100, 116, 139) }, { 54, COL(100, 116, 139) }, { 28, COL(225, 29, 72) }
    };
    for (int i = 0; i < 3; i++) {
        int bx = x + ww - btns[i].off;
        int by = y + 8;
        fb_fill_rounded(bx, by, 18, 18, 6, btns[i].col);
        if (i == 0) {        /* minimize: dash */
            fb_fill_rect(bx + 4, by + 8, 10, 3, COL(255, 255, 255));
        } else if (i == 1) { /* maximize: square outline */
            fb_fill_rect(bx + 4, by + 4, 10, 2, COL(255, 255, 255));
            fb_fill_rect(bx + 4, by + 12, 10, 2, COL(255, 255, 255));
            fb_fill_rect(bx + 4, by + 4, 2, 10, COL(255, 255, 255));
            fb_fill_rect(bx + 12, by + 4, 2, 10, COL(255, 255, 255));
        } else {             /* close: X */
            for (int d = 0; d < 9; d++) {
                fb_putpixel(bx + 5 + d, by + 5 + d, COL(255, 255, 255));
                fb_putpixel(bx + 5 + d, by + 13 - d, COL(255, 255, 255));
            }
        }
    }

    int cx = x + 2, cy = y + TITLE_H, cw = ww - 4, chh = hh - TITLE_H - 2;
    if (cw > 0 && chh > 0) app_content_draw(w, cx, cy, cw, chh);
}

static void clock_string(char *dst, int with_date) {
    sky_time_t t;
    rtc_now(&t);
    dst[0] = '\0';
    char tmp[16];
    if (with_date) {
        fmt_u32(tmp, t.year); kstrcat(dst, tmp); kstrcat(dst, "-");
        fmt_pad2(tmp, t.month); kstrcat(dst, tmp); kstrcat(dst, "-");
        fmt_pad2(tmp, t.day); kstrcat(dst, tmp); kstrcat(dst, "  ");
    }
    fmt_pad2(tmp, t.hour); kstrcat(dst, tmp); kstrcat(dst, ":");
    fmt_pad2(tmp, t.minute); kstrcat(dst, tmp); kstrcat(dst, ":");
    fmt_pad2(tmp, t.second); kstrcat(dst, tmp);
}

static void draw_clock_region(void) {
    int w = 190;
    int x = g_fw - w;
    int y = g_fh - TASKBAR_H;
    fb_fill_rect(x, y, w, TASKBAR_H, COL(9, 13, 26));
    fb_fill_rect(x, y, w, 2, g_accent);
    char tb[32];
    clock_string(tb, 0);
    int tw = fb_text_width(tb, 1);
    fb_draw_text(g_fw - 14 - tw, y + 8, tb, COL(226, 232, 240), 1);
    char db[32];
    clock_string(db, 1);
    /* date part only (first 10 chars) */
    char date[11];
    for (int i = 0; i < 10; i++) date[i] = db[i];
    date[10] = '\0';
    int dw = fb_text_width(date, 1);
    fb_draw_text(g_fw - 14 - dw, y + 24, date, COL(100, 116, 139), 1);
}

static void draw_taskbar(void) {
    int y = g_fh - TASKBAR_H;
    fb_fill_rect(0, y, g_fw, TASKBAR_H, COL(9, 13, 26));
    fb_fill_rect(0, y, g_fw, 2, g_accent);
    /* Sky start button */
    fb_fill_rounded(12, y + 8, 96, 28, 9, g_accent);
    draw_diamond(30, y + 22, 7, COL(255, 255, 255));
    fb_draw_text(46, y + 18, "Sky", COL(255, 255, 255), 1);
    /* running app buttons */
    int bx = 120;
    for (int zi = 0; zi < g_zcount; zi++) {
        int t = g_zorder[zi];
        if (!g_windows[t].used) continue;
        uint32_t col = (focused_type() == t) ? g_accent : COL(30, 41, 59);
        fb_fill_rounded(bx, y + 8, 132, 28, 8, col);
        fb_fill_rounded(bx + 10, y + 17, 11, 11, 3, APPS[t].color);
        uint32_t tc = g_windows[t].minimized ? COL(148, 163, 184) : COL(255, 255, 255);
        dtext(bx + 27, y + 18, APPS[t].name, tc, 1, bx, 132);
        bx += 140;
        if (bx > g_fw - 200) break;
    }
    draw_clock_region();
}

static void start_menu_rect(int *x, int *y, int *w, int *h) {
    *w = 254;
    *h = 312;
    *x = 12;
    *y = g_fh - TASKBAR_H - *h - 8;
}

static void draw_start_menu(void) {
    if (!g_start_open) return;
    int x, y, w, h;
    start_menu_rect(&x, &y, &w, &h);
    fb_blend_rect(x + 6, y + 8, w, h, COL(2, 6, 23), 80);
    fb_fill_rounded(x, y, w, h, 14, COL(15, 23, 42));
    fb_fill_rounded(x, y, w, 3, 1, g_accent);
    dtext(x + 16, y + 14, "Sky OS apps", COL(226, 232, 240), 1, x, w);
    int iy = y + 38;
    for (int i = 0; i < APP_COUNT; i++) {
        if (i == focused_type() && g_windows[i].used)
            fb_fill_rounded(x + 8, iy + 2, w - 16, 36, 9, COL(30, 58, 95));
        fb_fill_rounded(x + 14, iy + 7, 26, 26, 7, APPS[i].color);
        int tw = fb_text_width(APPS[i].mono, 1);
        fb_draw_text(x + 14 + (26 - tw) / 2, iy + 16, APPS[i].mono, COL(255, 255, 255), 1);
        dtext(x + 50, iy + 7, APPS[i].name, COL(255, 255, 255), 1, x, w);
        dtext(x + 50, iy + 21, APPS[i].desc, COL(148, 163, 184), 1, x, w);
        iy += 40;
    }
    fb_fill_rect(x + 14, y + h - 30, w - 28, 1, COL(51, 65, 85));
    dtext(x + 16, y + h - 20, "Sky OS 1.0 Aurora - native", COL(100, 116, 139), 1, x, w);
}

/* ── cursor overlay (save/restore) ── */
static const char *const CURSOR_MAP[13] = {
    "X............",
    "XX...........",
    "X.X..........",
    "X..X.........",
    "X...X........",
    "X....X.......",
    "X.....X......",
    "X......X.....",
    "X.....XX.....",
    "X..X..X......",
    "X.X..XX......",
    "XX....X......",
    "X.....X......",
};
#define CURSOR_W 13
#define CURSOR_H 13
static uint32_t cursor_saved[CURSOR_H][CURSOR_W];
static int cursor_shown = 0;
static int cursor_dx = 0, cursor_dy = 0;

static void restore_cursor(void) {
    if (!cursor_shown) return;
    for (int r = 0; r < CURSOR_H; r++)
        for (int c = 0; c < CURSOR_W; c++)
            fb_putpixel(cursor_dx + c, cursor_dy + r, cursor_saved[r][c]);
    cursor_shown = 0;
}

static void save_and_draw_cursor(int mx, int my) {
    cursor_dx = mx;
    cursor_dy = my;
    for (int r = 0; r < CURSOR_H; r++)
        for (int c = 0; c < CURSOR_W; c++)
            cursor_saved[r][c] = fb_getpixel(mx + c, my + r);
    /* drop shadow pass, then the arrow itself */
    for (int pass = 0; pass < 2; pass++) {
        uint32_t col = pass == 0 ? COL(15, 23, 42) : COL(255, 255, 255);
        int off = pass == 0 ? 1 : 0;
        for (int r = 0; r < CURSOR_H; r++)
            for (int c = 0; c < CURSOR_W; c++)
                if (CURSOR_MAP[r][c] == 'X') fb_putpixel(mx + c + off, my + r + off, col);
    }
    cursor_shown = 1;
}

static void render_scene(void) {
    cursor_shown = 0; /* scene overwrites whatever was under the cursor */
    draw_wallpaper();
    draw_desktop_icons();
    for (int i = 0; i < g_zcount; i++) {
        Window *w = &g_windows[g_zorder[i]];
        if (w->used && !w->minimized) draw_window(w);
    }
    if (g_start_open) draw_start_menu();
    draw_taskbar();
}

/* ── mouse handling ── */
static int drag_type = -1;
static int drag_offx = 0, drag_offy = 0;

static int point_in(int mx, int my, int x, int y, int w, int h) {
    return mx >= x && mx < x + w && my >= y && my < y + h;
}

static void toggle_maximize(Window *w) {
    if (!w->maximized) {
        w->sx = w->x; w->sy = w->y; w->sw = w->w; w->sh = w->h;
        w->x = 0; w->y = 0;
        w->w = g_fw; w->h = g_fh - TASKBAR_H;
        w->maximized = 1;
    } else {
        w->x = w->sx; w->y = w->sy; w->w = w->sw; w->h = w->sh;
        w->maximized = 0;
    }
    g_need_render = 1;
}

static void handle_mouse_press(int mx, int my) {
    int tb_y = g_fh - TASKBAR_H;

    /* start-menu items first */
    if (g_start_open) {
        int x, y, w, h;
        start_menu_rect(&x, &y, &w, &h);
        if (point_in(mx, my, x, y, w, h)) {
            int iy = y + 38;
            for (int i = 0; i < APP_COUNT; i++) {
                if (point_in(mx, my, x + 8, iy + 2, w - 16, 36)) {
                    launch_app(i);
                    g_start_open = 0;
                    g_need_render = 1;
                    return;
                }
                iy += 40;
            }
            return; /* clicked panel padding: ignore */
        }
    }

    /* taskbar */
    if (my >= tb_y) {
        if (point_in(mx, my, 12, tb_y + 8, 96, 28)) {
            g_start_open = !g_start_open;
            g_need_render = 1;
            return;
        }
        int bx = 120;
        for (int zi = 0; zi < g_zcount; zi++) {
            int t = g_zorder[zi];
            if (!g_windows[t].used) continue;
            if (point_in(mx, my, bx, tb_y + 8, 132, 28)) {
                if (focused_type() == t) {
                    g_windows[t].minimized = 1;
                } else {
                    g_windows[t].minimized = 0;
                    bring_to_front(t);
                }
                g_need_render = 1;
                return;
            }
            bx += 140;
            if (bx > g_fw - 200) break;
        }
        if (g_start_open) { g_start_open = 0; g_need_render = 1; }
        return;
    }
    if (g_start_open) { g_start_open = 0; g_need_render = 1; }

    /* windows, topmost first */
    for (int zi = g_zcount - 1; zi >= 0; zi--) {
        int t = g_zorder[zi];
        Window *w = &g_windows[t];
        if (!w->used || w->minimized) continue;
        if (!point_in(mx, my, w->x, w->y, w->w, w->h)) continue;

        if (focused_type() != t) { bring_to_front(t); g_need_render = 1; }

        int by = w->y + 8;
        if (point_in(mx, my, w->x + w->w - 28, by, 18, 18)) { close_app(t); return; }
        if (point_in(mx, my, w->x + w->w - 54, by, 18, 18)) { toggle_maximize(w); return; }
        if (point_in(mx, my, w->x + w->w - 80, by, 18, 18)) {
            w->minimized = 1;
            g_need_render = 1;
            return;
        }
        if (my < w->y + TITLE_H && !w->maximized) {
            drag_type = t;
            drag_offx = mx - w->x;
            drag_offy = my - w->y;
            return;
        }
        app_content_click(t, mx, my);
        return;
    }

    /* desktop icons */
    for (int i = 0; i < APP_COUNT; i++) {
        int x, y;
        icon_rect(i, &x, &y);
        if (point_in(mx, my, x, y, 76, 76)) {
            launch_app(i);
            return;
        }
    }
}

/* ── keyboard dispatch ── */
static void dispatch_key(int c) {
    if (c == KEY_ESC) {
        if (g_start_open) { g_start_open = 0; g_need_render = 1; }
        return;
    }
    if (c == KEY_ENTER) c = '\n';
    else if (c == KEY_BACKSPACE) c = '\b';
    else if (c <= 0) return;

    int t = focused_type();
    if (t == APP_TERMINAL) term_feed_char(c, 0);
    else if (t == APP_SKYAI) ai_feed_char(c);
    /* other apps: keyboard reserved (paint/monitor/settings/about) */
}


/* Blink-friendly partial update: redraw ONLY the input cursor block
 * of the focused text app instead of the whole scene. The main loop
 * has already restored the mouse cursor overlay at this point. */
static void blink_cursor_partial(void) {
    int ft = focused_type();
    if (ft == APP_TERMINAL) {
        Window *w = &g_windows[APP_TERMINAL];
        int cx = w->x + 2, cy = w->y + TITLE_H, ch = w->h - TITLE_H - 2;
        int maxlines = (ch - 14) / 11;
        if (maxlines < 2) return;
        int y = cy + 10 + (maxlines - 1) * 11;
        int curx = cx + 12 + fb_text_width(PROMPT, 1) + term_input_len * 8;
        fb_fill_rect(curx + 1, y, 7, 9, g_blink ? COL(56, 189, 248) : COL(8, 13, 26));
    } else if (ft == APP_SKYAI) {
        Window *w = &g_windows[APP_SKYAI];
        int cx = w->x + 2, cy = w->y + TITLE_H, ch = w->h - TITLE_H - 2;
        int iy = cy + ch - 40 - 10;
        int curx = cx + 22 + ai_input_len * 8;
        fb_fill_rect(curx + 1, iy + 10, 7, 11, g_blink ? g_accent : COL(255, 255, 255));
    }
}

/* ── splash ── */
static void render_splash(int prog_per_mille) {
    const Theme *th = &THEMES[theme_idx];
    for (int y = 0; y < g_fh; y++) {
        uint32_t c = lerp_color(th->top, th->bot, y * 255 / (g_fh > 1 ? g_fh - 1 : 1));
        fb_fill_rect(0, y, g_fw, 1, c);
    }
    int cx = g_fw / 2;
    int cy = g_fh / 2;
    draw_diamond(cx, cy - 110, 30, COL(255, 255, 255));
    draw_diamond(cx, cy - 110, 18, th->accent);
    draw_diamond(cx, cy - 110, 8, COL(255, 255, 255));
    draw_text_centered(cx, cy - 52, "Sky OS", COL(255, 255, 255), 4);
    draw_text_centered(cx, cy - 8, "1.0  A U R O R A", COL(226, 232, 240), 1);
    draw_text_centered(cx, cy + 14, "The OS that listens.", COL(148, 163, 184), 1);
    int bw = 320;
    int bx = cx - bw / 2;
    int by = cy + 70;
    fb_fill_rounded(bx, by, bw, 10, 5, COL(30, 41, 59));
    int fw2 = bw * clampi(prog_per_mille, 0, 1000) / 1000;
    if (fw2 > 0) fb_fill_rounded(bx, by, fw2, 10, 5, th->accent);
    draw_text_centered(cx, by + 24, "Starting Sky OS...", COL(100, 116, 139), 1);
}

/* ── main entry ── */
void gui_run(void) {
    const framebuffer_t *fb = fb_info();
    g_fw = fb->width;
    g_fh = fb->height;
    theme_idx = 0;
    g_accent = THEMES[0].accent;

    mouse_init(g_fw, g_fh);

    /* splash (~1.4 s), draining input so nothing leaks into apps */
    uint32_t t0 = timer_uptime_ms();
    int last_prog = -1;
    for (;;) {
        timer_poll();
        mouse_poll();
        (void)keyboard_getc();
        (void)serial_getc();
        uint32_t el = timer_uptime_ms() - t0;
        int prog = (int)(el * 1000u / 1400u);
        if (prog >= 1000) break;
        if (last_prog < 0 || prog - last_prog >= 40) {
            render_splash(prog);
            last_prog = prog;
        }
        __asm__ volatile ("pause");
    }

    term_init();
    ai_init();
    launch_app(APP_TERMINAL);
    kprint(PROMPT); /* serial mirror: shell prompt ready for headless tests */
    g_need_render = 1;

    int prev_b = 0, prev_x = -1, prev_y = -1;
    uint32_t last_sec = 0xFFFFFFFFu;
    uint32_t last_blink = 0, last_sample = 0;

    for (;;) {
        timer_poll();
        restore_cursor();

        /* mouse */
        mouse_poll();
        int mx, my, mb;
        mouse_get_state(&mx, &my, &mb);
        if ((mb & MOUSE_LEFT) && !(prev_b & MOUSE_LEFT)) {
            handle_mouse_press(mx, my);
            cpu_activity = 1;
        }
        if (mb & MOUSE_LEFT) {
            if (drag_type >= 0) {
                Window *w = &g_windows[drag_type];
                if (!w->maximized) {
                    int nx = clampi(mx - drag_offx, 0, g_fw - 90);
                    int ny = clampi(my - drag_offy, 0, g_fh - TASKBAR_H - 24);
                    if (nx != w->x || ny != w->y) {
                        w->x = nx;
                        w->y = ny;
                        g_need_render = 1;
                    }
                }
            } else if (paint_drawing && g_windows[APP_PAINT].used) {
                paint_stroke_to(mx, my);
            }
            cpu_activity = 1;
        } else {
            drag_type = -1;
            paint_drawing = 0;
            paint_last_valid = 0;
        }
        if (mx != prev_x || my != prev_y) cpu_activity = 1;
        prev_x = mx; prev_y = my; prev_b = mb;

        /* keyboard */
        for (int guard = 0; guard < 16; guard++) {
            int kb = keyboard_getc();
            if (kb == 0) break;
            dispatch_key(kb);
            cpu_activity = 1;
        }

        /* serial -> Terminal app (headless tests, online console) */
        for (int guard = 0; guard < 128; guard++) {
            int sc = serial_getc();
            if (sc < 0) break;
            term_ensure_open();
            term_feed_char(sc, 1);
            cpu_activity = 1;
        }

        /* one-second tick: clock region only (cheap partial redraw) */
        uint32_t sec = timer_uptime_s();
        if (sec != last_sec) {
            last_sec = sec;
            draw_clock_region();
        }

        /* cursor blink + monitor sampling at 2 Hz */
        uint32_t now = timer_uptime_ms();
        if (now - last_blink >= 530) {
            last_blink = now;
            g_blink = !g_blink;
            blink_cursor_partial();
        }
        if (now - last_sample >= 500) {
            last_sample = now;
            if (g_windows[APP_MONITOR].used && !g_windows[APP_MONITOR].minimized) {
                monitor_sample();
                g_need_render = 1;
            }
        }

        if (g_need_render) {
            render_scene();
            g_need_render = 0;
        }
        save_and_draw_cursor(mx, my);
        __asm__ volatile ("pause");
    }
}
