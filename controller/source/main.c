// Controller Tester for Nintendo Switch: every button lights up while pressed,
// both sticks are drawn live, and resting sticks are checked for drift.
// Exit: hold + and - together.

#include <stdio.h>
#include <math.h>
#include "ui.h"

#define TRAIL 48
#define DRIFT_LIMIT 0.10f    // a resting stick further off-centre than this looks like drift

typedef struct { float x[TRAIL], y[TRAIL]; int n, pos; float maxRest; } StickHist;
static StickHist hist[2];
static int presses;

static SDL_Color warnC(void) { return ui_rgba(255, 170, 40, 255); }
static SDL_Color okC(void)   { return ui_rgba(60, 200, 100, 255); }

static void drawIcon(void) {
    ui_rrect(34, 38, 40, 22, 11, T.accentText);
    ui_circle(45, 49, 4, T.accent);
    ui_circle(63, 49, 4, T.accent);
}

static void drawStick(int idx, int cx, int cy, const char *name, uint32_t clickBtn) {
    const int R0 = 112;
    float x, y;
    ui_stick(idx, &x, &y);
    float mag = sqrtf(x * x + y * y);

    // history trail
    StickHist *h = &hist[idx];
    h->x[h->pos] = x; h->y[h->pos] = y;
    h->pos = (h->pos + 1) % TRAIL;
    if (h->n < TRAIL) h->n++;

    int px = 36 + idx * 612, py = 106, pw = 590, ph = 300;
    ui_rrect(px, py, pw, ph, 12, T.panel);
    ui_text(px + 26, py + 20, 22, T.subtext, ALIGN_LEFT, "%s", name);

    // stick area
    bool clicked = ui_held() & clickBtn;
    ui_circle((float)cx, (float)cy, R0 + 3, T.line);
    ui_circle((float)cx, (float)cy, R0, clicked ? ui_mix(T.panel, T.accent, 0.25f) : T.panel2);
    ui_fill(cx - R0, cy, R0 * 2, 1, T.line);
    ui_fill(cx, cy - R0, 1, R0 * 2, T.line);
    ui_circle((float)cx, (float)cy, R0 * DRIFT_LIMIT + 1, T.line);
    for (int i = 0; i < h->n; i++) {
        int k = (h->pos - 1 - i + TRAIL) % TRAIL;
        float a = 1.0f - (float)i / TRAIL;
        SDL_Color c = T.accent; c.a = (Uint8)(150 * a);
        ui_circle(cx + h->x[k] * R0, cy - h->y[k] * R0, 4, c);
    }
    ui_circle(cx + x * R0, cy - y * R0, 18, T.text);
    ui_circle(cx + x * R0, cy - y * R0, 12, clicked ? T.accent : T.panel);

    // numbers on the right of the circle
    int tx = cx + R0 + 46;
    ui_text(tx, cy - 92, 21, T.subtext, ALIGN_LEFT, "X");
    ui_text(tx + 40, cy - 94, 26, T.text, ALIGN_LEFT, "%+.2f", x);
    ui_text(tx, cy - 50, 21, T.subtext, ALIGN_LEFT, "Y");
    ui_text(tx + 40, cy - 52, 26, T.text, ALIGN_LEFT, "%+.2f", y);
    ui_text(tx, cy - 8, 21, T.subtext, ALIGN_LEFT, "Tilt");
    ui_text(tx + 60, cy - 10, 26, T.text, ALIGN_LEFT, "%.0f%%", fminf(mag, 1.0f) * 100);

    // drift check: only judged while no button is pressed and the stick is near centre
    if (mag < 0.5f && !(ui_held() & (BTN_UP | BTN_DOWN | BTN_LEFT | BTN_RIGHT)))
        h->maxRest = h->maxRest * 0.97f + mag * 0.03f;
    bool drift = h->maxRest > DRIFT_LIMIT;
    ui_rrect(tx - 6, cy + 40, 200, 44, 22, drift ? warnC() : ui_mix(T.panel2, okC(), 0.25f));
    ui_text(tx + 94, cy + 49, 21, drift ? ui_rgba(30, 30, 30, 255) : T.text, ALIGN_CENTER,
            drift ? "Possible drift" : "Centred OK");
}

typedef struct { const char *label; uint32_t btn; int x, y, w; } Chip;

static void drawButtons(void) {
    int px = 36, py = 424, pw = 1202, ph = 206;
    ui_rrect(px, py, pw, ph, 12, T.panel);
    ui_text(px + 26, py + 18, 22, T.subtext, ALIGN_LEFT, "Buttons");
    ui_text(px + pw - 26, py + 18, 22, T.subtext, ALIGN_RIGHT, "Presses: %d", presses);

    const int W = 96, G = 12, y1 = py + 64, y2 = py + 134;
    Chip chips[] = {
        { "ZL", BTN_ZL, 0, y1, W }, { "L", BTN_L, 1, y1, W }, { "-", BTN_MINUS, 2, y1, W },
        { "Up", BTN_DUP, 3, y1, W }, { "Down", BTN_DDOWN, 4, y1, W },
        { "Left", BTN_DLEFT, 5, y1, W }, { "Right", BTN_DRIGHT, 6, y1, W },
        { "L-stick", BTN_LSTICK, 7, y1, W + 30 },
        { "ZR", BTN_ZR, 0, y2, W }, { "R", BTN_R, 1, y2, W }, { "+", BTN_PLUS, 2, y2, W },
        { "A", BTN_A, 3, y2, W }, { "B", BTN_B, 4, y2, W },
        { "X", BTN_X, 5, y2, W }, { "Y", BTN_Y, 6, y2, W },
        { "R-stick", BTN_RSTICK, 7, y2, W + 30 },
    };
    for (size_t i = 0; i < sizeof chips / sizeof chips[0]; i++) {
        int x = px + 26 + chips[i].x * (W + G);
        bool on = ui_held() & chips[i].btn;
        ui_rrect(x, chips[i].y, chips[i].w, 56, 10, on ? T.accent : T.panel2);
        ui_text(x + chips[i].w / 2, chips[i].y + 14, 23, on ? T.accentText : T.text, ALIGN_CENTER,
                "%s", chips[i].label);
    }
    // legend on the right
    int lx = px + 26 + 8 * (W + G) + 40;
    ui_text(lx, y1 + 4, 21, T.subtext, ALIGN_LEFT, "Press any button");
    ui_text(lx, y1 + 34, 21, T.subtext, ALIGN_LEFT, "to test it.");
    ui_text(lx, y2 + 4, 21, T.subtext, ALIGN_LEFT, "Leave the sticks");
    ui_text(lx, y2 + 34, 21, T.subtext, ALIGN_LEFT, "alone to check drift.");
}

static void render(void) {
    ui_header("Controller Tester", "");
    drawIcon();
    drawStick(0, 36 + 170, 106 + 168, "Left stick", BTN_LSTICK);
    drawStick(1, 648 + 170, 106 + 168, "Right stick", BTN_RSTICK);
    drawButtons();
    static const char *const hints[] = { "+", "Hold + and - together to exit", NULL };
    ui_footer(hints);
    ui_present();
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    if (!ui_init("Controller Tester")) return 1;
    while (ui_frame()) {
        uint32_t d = ui_down();
        for (int i = 0; i < 32; i++) if (d & (1u << i) & ~(BTN_UP | BTN_DOWN | BTN_LEFT | BTN_RIGHT)) presses++;
        if ((ui_held() & BTN_PLUS) && (ui_held() & BTN_MINUS)) break;
        render();
    }
    ui_quit();
    return 0;
}
