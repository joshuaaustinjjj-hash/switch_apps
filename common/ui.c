// Shared Switch-style UI (see ui.h)
#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include <time.h>
#include <SDL_ttf.h>

#ifdef __SWITCH__
#include <switch.h>
#endif

Theme         T;
SDL_Renderer *R;
static SDL_Window *win;

static uint32_t btnDown, btnHeld;
static bool     quitRequested;
static unsigned frameNo;

// ---------------------------------------------------------------- theme
static void setTheme(bool dark) {
    T.dark = dark;
    if (dark) {
        T.bg = ui_rgba(45, 45, 45, 255);      T.panel = ui_rgba(58, 58, 58, 255);
        T.panel2 = ui_rgba(72, 72, 72, 255);  T.line = ui_rgba(96, 96, 96, 255);
        T.text = ui_rgba(255, 255, 255, 255); T.subtext = ui_rgba(165, 165, 165, 255);
        T.accent = ui_rgba(0, 255, 200, 255); T.accentText = ui_rgba(25, 25, 25, 255);
        T.dim = ui_rgba(0, 0, 0, 160);
    } else {
        T.bg = ui_rgba(235, 235, 235, 255);   T.panel = ui_rgba(255, 255, 255, 255);
        T.panel2 = ui_rgba(244, 244, 244, 255); T.line = ui_rgba(205, 205, 205, 255);
        T.text = ui_rgba(45, 45, 45, 255);    T.subtext = ui_rgba(120, 120, 120, 255);
        T.accent = ui_rgba(50, 80, 240, 255); T.accentText = ui_rgba(255, 255, 255, 255);
        T.dim = ui_rgba(0, 0, 0, 110);
    }
}

SDL_Color ui_rgba(int r, int g, int b, int a) {
    SDL_Color c = { (Uint8)r, (Uint8)g, (Uint8)b, (Uint8)a };
    return c;
}

SDL_Color ui_mix(SDL_Color a, SDL_Color b, float t) {
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    return ui_rgba((int)(a.r + (b.r - a.r) * t), (int)(a.g + (b.g - a.g) * t),
                   (int)(a.b + (b.b - a.b) * t), (int)(a.a + (b.a - a.a) * t));
}

// ---------------------------------------------------------------- fonts
#define MAX_FONTS 24
static struct { int size; TTF_Font *f; } fonts[MAX_FONTS];
static int nFonts;

#ifdef __SWITCH__
static PlFontData sysFont;
#else
static const char *desktopFont;
#endif

static TTF_Font *font(int size) {
    for (int i = 0; i < nFonts; i++)
        if (fonts[i].size == size) return fonts[i].f;
    TTF_Font *f = NULL;
#ifdef __SWITCH__
    f = TTF_OpenFontRW(SDL_RWFromConstMem(sysFont.address, sysFont.size), 1, size);
#else
    f = TTF_OpenFont(desktopFont, size);
#endif
    if (!f) return nFonts ? fonts[0].f : NULL;
    if (nFonts < MAX_FONTS) { fonts[nFonts].size = size; fonts[nFonts].f = f; nFonts++; }
    return f;
}

// ---------------------------------------------------------------- text cache
#define CACHE_N 160
typedef struct {
    char s[UI_LINE]; int size; SDL_Color c;
    SDL_Texture *tex; int w, h; unsigned used;
} CacheEntry;
static CacheEntry cache[CACHE_N];

static CacheEntry *textTex(const char *s, int size, SDL_Color c) {
    CacheEntry *oldest = &cache[0];
    for (int i = 0; i < CACHE_N; i++) {
        CacheEntry *e = &cache[i];
        if (e->tex && e->size == size && !memcmp(&e->c, &c, sizeof c) && !strcmp(e->s, s)) {
            e->used = frameNo;
            return e;
        }
        if (!e->tex || e->used < oldest->used) oldest = e;
    }
    TTF_Font *f = font(size);
    if (!f) return NULL;
    SDL_Surface *surf = TTF_RenderUTF8_Blended(f, s, c);
    if (!surf) return NULL;
    if (oldest->tex) SDL_DestroyTexture(oldest->tex);
    oldest->tex = SDL_CreateTextureFromSurface(R, surf);
    oldest->w = surf->w; oldest->h = surf->h;
    SDL_FreeSurface(surf);
    snprintf(oldest->s, sizeof oldest->s, "%s", s);
    oldest->size = size; oldest->c = c; oldest->used = frameNo;
    return oldest;
}

int ui_text_w(int size, const char *text) {
    int w = 0, h = 0;
    TTF_Font *f = font(size);
    if (f) TTF_SizeUTF8(f, text, &w, &h);
    return w;
}

int ui_text(int x, int y, int size, SDL_Color c, int align, const char *fmt, ...) {
    char buf[UI_LINE];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (!buf[0]) return 0;
    CacheEntry *e = textTex(buf, size, c);
    if (!e) return 0;
    SDL_Rect d = { x, y, e->w, e->h };
    if (align == ALIGN_CENTER) d.x -= e->w / 2;
    if (align == ALIGN_RIGHT)  d.x -= e->w;
    SDL_RenderCopy(R, e->tex, NULL, &d);
    return e->w;
}

// ---------------------------------------------------------------- shapes
// A "path" is a list of samples, each with a centre point and a unit direction.
// band() fills the region between radius rIn and rOut along the path, with a
// 1-pixel feathered edge for smooth (anti-aliased) results.
typedef struct { float cx, cy, dx, dy; } Sample;
#define MAX_SAMPLES 512
static Sample    smp[MAX_SAMPLES];
static SDL_Vertex vbuf[MAX_SAMPLES * 18];

static SDL_Vertex vert(float x, float y, SDL_Color c) {
    SDL_Vertex v;
    v.position.x = x; v.position.y = y;
    v.color = c;
    v.tex_coord.x = 0; v.tex_coord.y = 0;
    return v;
}

static void band(int n, bool closed, float rIn, float rOut, SDL_Color c) {
    SDL_Color clear = c; clear.a = 0;
    int nv = 0, segs = closed ? n : n - 1;
    for (int i = 0; i < segs; i++) {
        Sample *a = &smp[i], *b = &smp[(i + 1) % n];
        // radii: [feather out] rOut+1 .. rOut .. rIn .. rIn-1 [feather in]
        float rs[4] = { rOut + 1.0f, rOut, rIn, rIn - 1.0f };
        SDL_Color cs[4] = { clear, c, c, clear };
        int layers = rIn > 0.5f ? 3 : 2;
        for (int L = 0; L < layers; L++) {
            float r0 = rs[L], r1 = rs[L + 1];
            if (r1 < 0) r1 = 0;
            SDL_Vertex a0 = vert(a->cx + a->dx * r0, a->cy + a->dy * r0, cs[L]);
            SDL_Vertex b0 = vert(b->cx + b->dx * r0, b->cy + b->dy * r0, cs[L]);
            SDL_Vertex a1 = vert(a->cx + a->dx * r1, a->cy + a->dy * r1, cs[L + 1]);
            SDL_Vertex b1 = vert(b->cx + b->dx * r1, b->cy + b->dy * r1, cs[L + 1]);
            vbuf[nv++] = a0; vbuf[nv++] = b0; vbuf[nv++] = a1;
            vbuf[nv++] = b0; vbuf[nv++] = b1; vbuf[nv++] = a1;
        }
    }
    SDL_RenderGeometry(R, NULL, vbuf, nv, NULL, 0);
}

static int arcSamples(int n, float cx, float cy, float r, float deg0, float deg1) {
    int steps = (int)(fabsf(deg1 - deg0) / 360.0f * fmaxf(32.0f, r * 1.2f));
    if (steps < 3) steps = 3;
    for (int i = 0; i <= steps && n < MAX_SAMPLES; i++) {
        float a = (deg0 + (deg1 - deg0) * i / steps) * (float)M_PI / 180.0f;
        smp[n].cx = cx; smp[n].cy = cy; smp[n].dx = cosf(a); smp[n].dy = sinf(a);
        n++;
    }
    return n;
}

// Builds the outline of a rounded rectangle; corner centres are inset by r.
static int rrectSamples(int x, int y, int w, int h, int r) {
    int n = 0;
    n = arcSamples(n, x + w - r, y + r,     r, -90, 0);
    n = arcSamples(n, x + w - r, y + h - r, r, 0, 90);
    n = arcSamples(n, x + r,     y + h - r, r, 90, 180);
    n = arcSamples(n, x + r,     y + r,     r, 180, 270);
    return n;
}

void ui_fill(int x, int y, int w, int h, SDL_Color c) {
    SDL_SetRenderDrawColor(R, c.r, c.g, c.b, c.a);
    SDL_Rect rc = { x, y, w, h };
    SDL_RenderFillRect(R, &rc);
}

void ui_rrect(int x, int y, int w, int h, int r, SDL_Color c) {
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    if (r < 1) { ui_fill(x, y, w, h, c); return; }
    int n = rrectSamples(x, y, w, h, r);
    band(n, true, 0, (float)r, c);
    ui_fill(x + r, y + r, w - 2 * r, h - 2 * r, c);
}

void ui_rrect_outline(int x, int y, int w, int h, int r, int thick, SDL_Color c) {
    if (r < thick) r = thick;
    int n = rrectSamples(x, y, w, h, r);
    band(n, true, (float)(r - thick), (float)r, c);
}

void ui_line(float x1, float y1, float x2, float y2, float thick, SDL_Color c) {
    float dx = x2 - x1, dy = y2 - y1, len = sqrtf(dx * dx + dy * dy);
    if (len < 0.01f) return;
    float nx = -dy / len * thick / 2, ny = dx / len * thick / 2;
    SDL_Vertex v[6];
    v[0] = vert(x1 + nx, y1 + ny, c); v[1] = vert(x2 + nx, y2 + ny, c); v[2] = vert(x1 - nx, y1 - ny, c);
    v[3] = v[1]; v[4] = vert(x2 - nx, y2 - ny, c); v[5] = v[2];
    SDL_RenderGeometry(R, NULL, v, 6, NULL, 0);
    ui_circle(x1, y1, thick / 2, c);
    ui_circle(x2, y2, thick / 2, c);
}

void ui_check(int x, int y, int s, SDL_Color c) {
    float t = s * 0.14f;
    ui_line(x + s * 0.22f, y + s * 0.52f, x + s * 0.42f, y + s * 0.72f, t, c);
    ui_line(x + s * 0.42f, y + s * 0.72f, x + s * 0.78f, y + s * 0.30f, t, c);
}

void ui_circle(float cx, float cy, float r, SDL_Color c) {
    int n = arcSamples(0, cx, cy, r, 0, 360);
    band(n, true, 0, r, c);
}

void ui_arc(float cx, float cy, float rIn, float rOut, float deg0, float deg1, SDL_Color c) {
    if (deg1 - deg0 < 0.2f) return;
    int n = arcSamples(0, cx, cy, rOut, deg0, deg1);
    band(n, false, rIn, rOut, c);
}

// ---------------------------------------------------------------- status info
static int  batteryPct = 100;
static bool charging;

static void readStatus(void) {
#ifdef __SWITCH__
    u32 pct = 100;
    if (R_SUCCEEDED(psmGetBatteryChargePercentage(&pct))) batteryPct = (int)pct;
    PsmChargerType ct;
    if (R_SUCCEEDED(psmGetChargerType(&ct))) charging = ct != PsmChargerType_Unconnected;
#else
    batteryPct = 82; charging = false;
#endif
}

// ---------------------------------------------------------------- screen pieces
void ui_background(void) {
    SDL_SetRenderDrawColor(R, T.bg.r, T.bg.g, T.bg.b, 255);
    SDL_RenderClear(R);
}

static void drawBattery(int x, int y) {
    // body 40x20 with a small nub; fill shows charge level
    SDL_Color fillC = batteryPct <= 15 ? ui_rgba(230, 60, 60, 255)
                    : charging ? ui_rgba(60, 200, 90, 255) : T.text;
    ui_rrect_outline(x, y, 40, 20, 4, 2, T.text);
    ui_rrect(x + 41, y + 6, 4, 8, 1, T.text);
    int w = (int)(34 * batteryPct / 100.0f);
    if (w > 0) ui_rrect(x + 3, y + 3, w, 14, 2, fillC);
}

void ui_header(const char *title, const char *glyph) {
    ui_background();
    // App icon tile + title
    ui_rrect(30, 20, 48, 48, 10, T.accent);
    ui_text(54, 29, 24, T.accentText, ALIGN_CENTER, "%s", glyph);
    ui_text(96, 26, 30, T.text, ALIGN_LEFT, "%s", title);

    // Clock + battery, top right
    readStatus();
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    char clock[8];
    strftime(clock, sizeof clock, "%H:%M", tm);
    drawBattery(1201, 34);
    int pw = ui_text(1190, 31, 22, T.text, ALIGN_RIGHT, "%d%%", batteryPct);
    ui_text(1190 - pw - 22, 31, 22, T.text, ALIGN_RIGHT, "%s", clock);

    ui_fill(30, HEADER_H - 1, SCREEN_W - 60, 1, T.line);
}

void ui_button_glyph(int cx, int cy, const char *label) {
    ui_circle((float)cx, (float)cy, 14, T.text);
    // nudge so '+' and '-' sit visually centred
    ui_text(cx, cy - 12, 19, T.bg, ALIGN_CENTER, "%s", label);
}

void ui_footer(const char *const *hints) {
    ui_fill(30, FOOTER_Y, SCREEN_W - 60, 1, T.line);
    if (!hints) return;
    int count = 0;
    while (hints[count * 2]) count++;
    int x = SCREEN_W - 50;
    for (int i = count - 1; i >= 0; i--) {
        int w = ui_text(x, 670, 22, T.text, ALIGN_RIGHT, "%s", hints[i * 2 + 1]);
        x -= w + 12;
        ui_button_glyph(x - 14, 684, hints[i * 2]);
        x -= 28 + 38;
    }
}

void ui_selection(int x, int y, int w, int h, int r) {
    // Switch-style pulsing highlight border
    float t = 0.5f + 0.5f * sinf((float)ui_time() * 4.0f);
    SDL_Color a = T.dark ? ui_rgba(0, 255, 210, 255) : ui_rgba(0, 190, 245, 255);
    SDL_Color b = T.dark ? ui_rgba(0, 170, 255, 255) : ui_rgba(0, 120, 255, 255);
    ui_rrect_outline(x - 6, y - 6, w + 12, h + 12, r + 6, 5, ui_mix(a, b, t));
}

void ui_dialog(const char *title, const char *body, const char *const *hints) {
    ui_fill(0, 0, SCREEN_W, SCREEN_H, T.dim);
    int w = 620, h = 300, x = (SCREEN_W - w) / 2, y = (SCREEN_H - h) / 2;
    ui_rrect(x, y, w, h, 12, T.panel);
    ui_text(SCREEN_W / 2, y + 40, 32, T.text, ALIGN_CENTER, "%s", title);

    // body may contain '\n'
    char buf[256];
    snprintf(buf, sizeof buf, "%s", body ? body : "");
    int ly = y + 100;
    for (char *line = strtok(buf, "\n"); line; line = strtok(NULL, "\n")) {
        ui_text(SCREEN_W / 2, ly, 24, T.subtext, ALIGN_CENTER, "%s", line);
        ly += 34;
    }

    ui_fill(x, y + h - 72, w, 1, T.line);
    if (!hints) return;
    int count = 0, total = 0;
    while (hints[count * 2]) { total += 28 + 10 + ui_text_w(24, hints[count * 2 + 1]) + 40; count++; }
    int hx = SCREEN_W / 2 - (total - 40) / 2;
    for (int i = 0; i < count; i++) {
        ui_button_glyph(hx + 14, y + h - 36, hints[i * 2]);
        hx += 38;
        hx += ui_text(hx, y + h - 50, 24, T.accent, ALIGN_LEFT, "%s", hints[i * 2 + 1]) + 40;
    }
}

// ---------------------------------------------------------------- widgets
void ui_list_row(int x, int y, int w, int h, const char *left, const char *right, bool selected) {
    if (selected) {
        ui_rrect(x, y, w, h, 6, T.panel);
        ui_selection(x, y, w, h, 6);
    }
    int ty = y + h / 2 - 14;
    ui_text(x + 20, ty, 24, T.text, ALIGN_LEFT, "%s", left);
    if (right && right[0]) ui_text(x + w - 20, ty, 24, selected ? T.accent : T.subtext, ALIGN_RIGHT, "%s", right);
    if (!selected) ui_fill(x + 10, y + h, w - 20, 1, T.line);
}

void ui_sidebar(const char *const *items, int count, int selected) {
    for (int i = 0; i < count; i++) {
        int y = HEADER_H + 24 + i * 70;
        if (i == selected) {
            ui_fill(36, y + 10, 6, 46, T.accent);
            ui_text(62, y + 19, 26, T.accent, ALIGN_LEFT, "%s", items[i]);
        } else {
            ui_text(62, y + 19, 26, T.text, ALIGN_LEFT, "%s", items[i]);
        }
    }
    ui_fill(330, HEADER_H, 1, FOOTER_Y - HEADER_H, T.line);
}

void ui_scrollbar(int x, int y, int h, int first, int visible, int total) {
    if (total <= visible || total <= 0) return;
    ui_rrect(x, y, 6, h, 3, T.line);
    int th = h * visible / total;
    if (th < 30) th = 30;
    int ty = y + (h - th) * first / (total - visible);
    ui_rrect(x, ty, 6, th, 3, T.subtext);
}

void ui_progress(int x, int y, int w, int h, float frac, SDL_Color fg) {
    if (frac < 0) frac = 0;
    if (frac > 1) frac = 1;
    ui_rrect(x, y, w, h, h / 2, T.dark ? T.panel2 : T.line);
    int fw = (int)(w * frac);
    if (fw > 0) ui_rrect(x, y, fw < h ? h : fw, h, h / 2, fg);
}

static char   toastMsg[UI_LINE];
static double toastUntil;

void ui_toast(const char *msg) {
    snprintf(toastMsg, sizeof toastMsg, "%s", msg);
    toastUntil = ui_time() + 2.5;
}

static void drawToast(void) {
    if (!toastMsg[0] || ui_time() > toastUntil) return;
    int w = ui_text_w(24, toastMsg) + 60;
    int x = (SCREEN_W - w) / 2, y = FOOTER_Y - 76;
    ui_rrect(x, y, w, 54, 27, T.dark ? ui_rgba(230, 230, 230, 245) : ui_rgba(50, 50, 50, 240));
    ui_text(SCREEN_W / 2, y + 12, 24, T.dark ? ui_rgba(30, 30, 30, 255) : ui_rgba(255, 255, 255, 255),
            ALIGN_CENTER, "%s", toastMsg);
}

int ui_wrap(const char *text, int size, int width, char (*lines)[UI_LINE], int maxLines) {
    TTF_Font *f = font(size);
    int n = 0;
    const char *p = text;
    while (*p && n < maxLines) {
        // take one paragraph (up to newline)
        const char *end = strchr(p, '\n');
        if (!end) end = p + strlen(p);
        const char *q = p;
        if (q == end) { lines[n++][0] = 0; }
        while (q < end && n < maxLines) {
            // grow the line word by word
            int best = 0, len = 0;
            char tmp[UI_LINE];
            while (q + len < end && len < UI_LINE - 1) {
                int next = len;
                while (q + next < end && q[next] != ' ' && next < UI_LINE - 1) next++;
                memcpy(tmp, q, next); tmp[next] = 0;
                int w = 0, h = 0;
                if (f) TTF_SizeUTF8(f, tmp, &w, &h);
                if (w > width && best > 0) break;
                best = next;
                if (w > width) break;            // single long word: hard cut below
                len = next;
                if (q + len < end && q[len] == ' ') len++;
                if (len >= UI_LINE - 1) break;
            }
            if (best == 0) best = len > 0 ? len : (int)(end - q);
            if (best > UI_LINE - 1) best = UI_LINE - 1;
            // hard-cut an over-long word by characters
            memcpy(tmp, q, best); tmp[best] = 0;
            int w = 0, h = 0;
            if (f) TTF_SizeUTF8(f, tmp, &w, &h);
            while (w > width && best > 1) {
                best--;
                while (best > 1 && (q[best] & 0xC0) == 0x80) best--;   // keep UTF-8 intact
                tmp[best] = 0;
                if (f) TTF_SizeUTF8(f, tmp, &w, &h);
            }
            memcpy(lines[n], q, best); lines[n][best] = 0;
            n++;
            q += best;
            while (q < end && *q == ' ') q++;
        }
        p = *end ? end + 1 : end;
    }
    return n;
}

void ui_size_str(uint64_t b, char *out, int n) {
    if (b >= 1024ull * 1024 * 1024) snprintf(out, n, "%.1f GB", b / (1024.0 * 1024 * 1024));
    else if (b >= 1024 * 1024)      snprintf(out, n, "%.1f MB", b / (1024.0 * 1024));
    else if (b >= 1024)             snprintf(out, n, "%.0f KB", b / 1024.0);
    else                            snprintf(out, n, "%llu B", (unsigned long long)b);
}

bool ui_keyboard(const char *header, const char *initial, char *out, int outSize, bool multiline) {
#ifdef __SWITCH__
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0))) return false;
    swkbdConfigMakePresetDefault(&kbd);
    if (header) swkbdConfigSetHeaderText(&kbd, header);
    if (initial) swkbdConfigSetInitialText(&kbd, initial);
    swkbdConfigSetStringLenMax(&kbd, (outSize - 1) / 4);   // worst case 4 bytes per character
    if (multiline) swkbdConfigSetTextDrawType(&kbd, SwkbdTextDrawType_Box);
    Result rc = swkbdShow(&kbd, out, outSize);
    swkbdClose(&kbd);
    return R_SUCCEEDED(rc) && out[0];
#else
    (void)header; (void)multiline;
    const char *k = getenv("UI_KEYBOARD");
    snprintf(out, outSize, "%s", k ? k : (initial && initial[0] ? initial : "Sample text"));
    return true;
#endif
}

// ---------------------------------------------------------------- input
static float  stickX[2], stickY[2];
static bool   touchNow, touchStarted;
static int    touchX, touchY;
static double heldSince[32];
static uint32_t prevHeld, repeatMask;
static double repeatNext;

static void afterInput(void) {
    double t = ui_time();
    for (int i = 0; i < 32; i++) {
        uint32_t m = 1u << i;
        if ((btnHeld & m) && !(prevHeld & m)) heldSince[i] = t;
    }
    // auto-repeat for directions (lists, menus)
    const uint32_t dirs = BTN_UP | BTN_DOWN | BTN_LEFT | BTN_RIGHT;
    repeatMask = btnDown;
    uint32_t h = btnHeld & dirs;
    if (btnDown & dirs) repeatNext = t + 0.38;
    else if (h && t >= repeatNext) { repeatMask |= h; repeatNext = t + 0.07; }
    prevHeld = btnHeld;
}

#ifdef __SWITCH__
static PadState pad;

static uint32_t mapPad(u64 k) {
    uint32_t b = 0;
    if (k & HidNpadButton_A) b |= BTN_A;
    if (k & HidNpadButton_B) b |= BTN_B;
    if (k & HidNpadButton_X) b |= BTN_X;
    if (k & HidNpadButton_Y) b |= BTN_Y;
    if (k & HidNpadButton_Plus)  b |= BTN_PLUS;
    if (k & HidNpadButton_Minus) b |= BTN_MINUS;
    if (k & HidNpadButton_L)  b |= BTN_L;
    if (k & HidNpadButton_R)  b |= BTN_R;
    if (k & HidNpadButton_ZL) b |= BTN_ZL;
    if (k & HidNpadButton_ZR) b |= BTN_ZR;
    if (k & HidNpadButton_StickL) b |= BTN_LSTICK;
    if (k & HidNpadButton_StickR) b |= BTN_RSTICK;
    if (k & HidNpadButton_Up)    b |= BTN_DUP;
    if (k & HidNpadButton_Down)  b |= BTN_DDOWN;
    if (k & HidNpadButton_Left)  b |= BTN_DLEFT;
    if (k & HidNpadButton_Right) b |= BTN_DRIGHT;
    if (k & (HidNpadButton_Up | HidNpadButton_StickLUp))       b |= BTN_UP;
    if (k & (HidNpadButton_Down | HidNpadButton_StickLDown))   b |= BTN_DOWN;
    if (k & (HidNpadButton_Left | HidNpadButton_StickLLeft))   b |= BTN_LEFT;
    if (k & (HidNpadButton_Right | HidNpadButton_StickLRight)) b |= BTN_RIGHT;
    return b;
}

void ui_poll_input(void) {
    padUpdate(&pad);
    btnDown = mapPad(padGetButtonsDown(&pad));
    btnHeld = mapPad(padGetButtons(&pad));
    for (int i = 0; i < 2; i++) {
        HidAnalogStickState st = padGetStickPos(&pad, i);
        stickX[i] = st.x / 32767.0f;
        stickY[i] = st.y / 32767.0f;
    }
    HidTouchScreenState ts = {0};
    bool was = touchNow;
    touchNow = false;
    if (hidGetTouchScreenStates(&ts, 1) && ts.count > 0) {
        touchNow = true;
        touchX = (int)ts.touches[0].x;
        touchY = (int)ts.touches[0].y;
    }
    touchStarted = touchNow && !was;
    SDL_Event e;
    while (SDL_PollEvent(&e)) if (e.type == SDL_QUIT) quitRequested = true;
    afterInput();
}
#else
// Desktop: keyboard + mouse, plus a script for automated previews:
// UI_SCRIPT="30:A,90:DOWN,120:T640/360" presses buttons (or taps x/y) on given frames.
static uint32_t keyButton(SDL_Keycode k) {
    switch (k) {
        case SDLK_RETURN: case SDLK_z: return BTN_A;
        case SDLK_BACKSPACE: case SDLK_x: return BTN_B;
        case SDLK_c: return BTN_X;
        case SDLK_v: return BTN_Y;
        case SDLK_q: return BTN_L;
        case SDLK_e: return BTN_R;
        case SDLK_ESCAPE: case SDLK_EQUALS: return BTN_PLUS;
        case SDLK_MINUS: case SDLK_p: return BTN_MINUS;
        case SDLK_UP: return BTN_UP | BTN_DUP;
        case SDLK_DOWN: return BTN_DOWN | BTN_DDOWN;
        case SDLK_LEFT: return BTN_LEFT | BTN_DLEFT;
        case SDLK_RIGHT: return BTN_RIGHT | BTN_DRIGHT;
        default: return 0;
    }
}

static const struct { const char *name; uint32_t b; } scriptNames[] = {
    {"A", BTN_A}, {"B", BTN_B}, {"X", BTN_X}, {"Y", BTN_Y}, {"L", BTN_L}, {"R", BTN_R},
    {"ZL", BTN_ZL}, {"ZR", BTN_ZR}, {"MINUS", BTN_MINUS}, {"PLUS", BTN_PLUS},
    {"UP", BTN_UP | BTN_DUP}, {"DOWN", BTN_DOWN | BTN_DDOWN},
    {"LEFT", BTN_LEFT | BTN_DLEFT}, {"RIGHT", BTN_RIGHT | BTN_DRIGHT},
};

static uint32_t scriptButtons(unsigned frame, bool *tap, int *tx, int *ty) {
    const char *s = getenv("UI_SCRIPT");
    uint32_t b = 0;
    while (s && *s) {
        unsigned f = (unsigned)strtoul(s, (char **)&s, 10);
        if (*s == ':') s++;
        const char *name = s;
        while (*s && *s != ',') s++;
        int len = (int)(s - name);
        if (*s == ',') s++;
        if (f != frame) continue;
        if (name[0] == 'T' && len > 1 && name[1] >= '0' && name[1] <= '9') {
            *tap = true;
            *tx = atoi(name + 1);
            const char *sl = memchr(name, '/', len);
            *ty = sl ? atoi(sl + 1) : 0;
            continue;
        }
        for (size_t i = 0; i < sizeof scriptNames / sizeof scriptNames[0]; i++)
            if ((int)strlen(scriptNames[i].name) == len && !strncmp(name, scriptNames[i].name, len))
                b |= scriptNames[i].b;
    }
    return b;
}

void ui_poll_input(void) {
    bool tap = false;
    int tx = 0, ty = 0;
    btnDown = scriptButtons(frameNo, &tap, &tx, &ty);
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) quitRequested = true;
        if (e.type == SDL_KEYDOWN && !e.key.repeat) btnDown |= keyButton(e.key.keysym.sym);
        if (e.type == SDL_MOUSEBUTTONDOWN) { tap = true; tx = e.button.x; ty = e.button.y; }
    }
    const Uint8 *ks = SDL_GetKeyboardState(NULL);
    btnHeld = 0;
    if (ks[SDL_SCANCODE_UP]) btnHeld |= BTN_UP | BTN_DUP;
    if (ks[SDL_SCANCODE_DOWN]) btnHeld |= BTN_DOWN | BTN_DDOWN;
    if (ks[SDL_SCANCODE_LEFT]) btnHeld |= BTN_LEFT | BTN_DLEFT;
    if (ks[SDL_SCANCODE_RIGHT]) btnHeld |= BTN_RIGHT | BTN_DRIGHT;
    btnHeld |= btnDown;
    const char *held = getenv("UI_HELD");          // preview: buttons shown as held
    if (held) {
        for (size_t i = 0; i < sizeof scriptNames / sizeof scriptNames[0]; i++) {
            const char *p = strstr(held, scriptNames[i].name);
            if (p && (p == held || p[-1] == ',') &&
                (p[strlen(scriptNames[i].name)] == ',' || !p[strlen(scriptNames[i].name)]))
                btnHeld |= scriptNames[i].b;
        }
    }
    float kx = (ks[SDL_SCANCODE_D] ? 1.f : 0.f) - (ks[SDL_SCANCODE_A] ? 1.f : 0.f);
    float ky = (ks[SDL_SCANCODE_W] ? 1.f : 0.f) - (ks[SDL_SCANCODE_S] ? 1.f : 0.f);
    stickX[0] = kx; stickY[0] = ky; stickX[1] = stickY[1] = 0;
    const char *sl = getenv("UI_STICKS");          // preview: "lx,ly,rx,ry"
    if (sl) sscanf(sl, "%f,%f,%f,%f", &stickX[0], &stickY[0], &stickX[1], &stickY[1]);
    int mx, my;
    bool was = touchNow;
    touchNow = (SDL_GetMouseState(&mx, &my) & SDL_BUTTON_LMASK) != 0;
    if (touchNow) { touchX = mx; touchY = my; }
    touchStarted = tap || (touchNow && !was);
    if (tap) { touchX = tx; touchY = ty; }
    afterInput();
}
#endif

void ui_stick(int which, float *x, float *y) {
    which = which ? 1 : 0;
    if (x) *x = stickX[which];
    if (y) *y = stickY[which];
}

bool ui_tap(int *x, int *y) {
    if (!touchStarted) return false;
    if (x) *x = touchX;
    if (y) *y = touchY;
    return true;
}

bool ui_touching(int *x, int *y) {
    if (!touchNow) return false;
    if (x) *x = touchX;
    if (y) *y = touchY;
    return true;
}

bool ui_held_for(uint32_t btn, double secs) {
    for (int i = 0; i < 32; i++)
        if ((btn & (1u << i)) && (!(btnHeld & (1u << i)) || ui_time() - heldSince[i] < secs))
            return false;
    return btn != 0;
}

uint32_t ui_repeat(void) { return repeatMask; }

uint32_t ui_down(void) { return btnDown; }
uint32_t ui_held(void) { return btnHeld; }

double ui_time(void) {
#ifdef __SWITCH__
    return (double)armGetSystemTick() / (double)armGetSystemTickFreq();
#else
    const char *fixed = getenv("UI_FIXED_TIME");
    if (fixed) return atof(fixed);
    return (double)SDL_GetPerformanceCounter() / (double)SDL_GetPerformanceFrequency();
#endif
}

bool ui_frame(void) {
    frameNo++;
    ui_poll_input();
#ifdef __SWITCH__
    if (!appletMainLoop()) return false;
#endif
    return !quitRequested;
}

void ui_present(void) {
    drawToast();
#ifndef __SWITCH__
    // UI_SNAPSHOT=out.bmp UI_SNAPSHOT_FRAME=n saves a screenshot and exits.
    const char *snap = getenv("UI_SNAPSHOT");
    const char *at = getenv("UI_SNAPSHOT_FRAME");
    if (snap && frameNo == (unsigned)(at ? atoi(at) : 2)) {
        SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, SCREEN_W, SCREEN_H, 32, SDL_PIXELFORMAT_ARGB8888);
        SDL_RenderReadPixels(R, NULL, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch);
        SDL_SaveBMP(s, snap);
        SDL_FreeSurface(s);
        exit(0);
    }
#endif
    SDL_RenderPresent(R);
}

// ---------------------------------------------------------------- init / quit
bool ui_init(const char *appTitle) {
    bool dark = true;
#ifdef __SWITCH__
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);
    hidInitializeTouchScreen();
    plInitialize(PlServiceType_User);
    plGetSharedFontByType(&sysFont, PlSharedFontType_Standard);
    psmInitialize();
    if (R_SUCCEEDED(setsysInitialize())) {
        ColorSetId id;
        if (R_SUCCEEDED(setsysGetColorSetId(&id))) dark = (id == ColorSetId_Dark);
        setsysExit();
    }
#else
    desktopFont = getenv("UI_FONT") ? getenv("UI_FONT") : "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf";
    const char *th = getenv("UI_THEME");
    if (th && !strcmp(th, "light")) dark = false;
#endif
    setTheme(dark);

    if (SDL_Init(SDL_INIT_VIDEO) < 0) return false;
    if (TTF_Init() < 0) return false;
    win = SDL_CreateWindow(appTitle, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                           SCREEN_W, SCREEN_H, 0);
    if (!win) return false;
#ifdef __SWITCH__
    R = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
#else
    R = SDL_CreateRenderer(win, -1, getenv("UI_SNAPSHOT") ? SDL_RENDERER_SOFTWARE
                                                          : SDL_RENDERER_PRESENTVSYNC);
#endif
    if (!R) return false;
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
    return true;
}

void ui_quit(void) {
    for (int i = 0; i < CACHE_N; i++) if (cache[i].tex) SDL_DestroyTexture(cache[i].tex);
    for (int i = 0; i < nFonts; i++) TTF_CloseFont(fonts[i].f);
    if (R) SDL_DestroyRenderer(R);
    if (win) SDL_DestroyWindow(win);
    TTF_Quit();
    SDL_Quit();
#ifdef __SWITCH__
    psmExit();
    plExit();
#endif
}
