// Clock, Stopwatch and Timer for Nintendo Switch.
// L / R switch tabs. The timer beeps and flashes when time is up.

#include <stdio.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "ui.h"

enum { TAB_CLOCK, TAB_STOPWATCH, TAB_TIMER, TAB_COUNT };
static const char *const tabNames[TAB_COUNT] = { "Clock", "Stopwatch", "Timer" };
static int tab = TAB_STOPWATCH;

#define CX 790   // centre of the content area

// ---------------------------------------------------------------- sound
static SDL_AudioDeviceID audio;
static int16_t beepBuf[48000];      // 1 second pattern, mono
static int     beepLen;

static void initSound(void) {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) return;
    SDL_AudioSpec want = {0}, have;
    want.freq = 48000; want.format = AUDIO_S16SYS; want.channels = 1; want.samples = 1024;
    audio = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!audio) return;
    // three short beeps then a pause
    for (int i = 0; i < 48000; i++) {
        double t = i / 48000.0, local = fmod(t, 0.2);
        bool on = t < 0.6 && local < 0.12;
        double env = on ? fmin(1.0, fmin(local, 0.12 - local) * 200) : 0;
        beepBuf[i] = (int16_t)(sin(2 * M_PI * 1046.5 * t) * 9000 * env);
    }
    beepLen = 48000;
    SDL_PauseAudioDevice(audio, 0);
}

static void soundTick(bool ringing) {
    if (!audio) return;
    if (!ringing) { SDL_ClearQueuedAudio(audio); return; }
    if (SDL_GetQueuedAudioSize(audio) < 48000 * sizeof(int16_t) / 2)
        SDL_QueueAudio(audio, beepBuf, beepLen * sizeof(int16_t));
}

// ---------------------------------------------------------------- stopwatch
static bool   swRunning;
static double swStart, swAccum;
static double laps[100];
static int    nLaps;

static double swNow(void) { return swAccum + (swRunning ? ui_time() - swStart : 0); }

static void fmtStopwatch(char *out, int n, double s) {
    int cs = (int)(s * 100);
    if (cs >= 360000) snprintf(out, n, "%d:%02d:%02d.%02d", cs / 360000, cs / 6000 % 60, cs / 100 % 60, cs % 100);
    else snprintf(out, n, "%02d:%02d.%02d", cs / 6000, cs / 100 % 60, cs % 100);
}

// ---------------------------------------------------------------- timer
static int    tSet[3] = { 0, 5, 0 };      // h, m, s
static int    tField = 1;
static bool   tRunning, tPaused, tRinging;
static double tEnd, tLeftWhenPaused, tTotal;
static const int presets[] = { 60, 180, 300, 600, 900, 1800, 3600 };
static int presetIdx = 2;

static int setSeconds(void) { return tSet[0] * 3600 + tSet[1] * 60 + tSet[2]; }

static double tLeft(void) {
    if (!tRunning) return setSeconds();
    if (tPaused) return tLeftWhenPaused;
    double l = tEnd - ui_time();
    return l > 0 ? l : 0;
}

// ---------------------------------------------------------------- drawing
static void drawIcon(void) {
    ui_circle(54, 46, 16, T.accentText);
    ui_circle(54, 46, 12, T.accent);
    ui_line(54, 46, 54, 37, 3, T.accentText);
    ui_line(54, 46, 61, 49, 3, T.accentText);
    ui_rrect(50, 24, 8, 6, 2, T.accentText);
}

static void roundButton(int x, int y, const char *glyph, const char *label, bool primary) {
    int w = ui_text_w(24, label) + 80;
    ui_rrect(x - w / 2, y, w, 60, 30, primary ? T.accent : T.panel);
    ui_circle((float)(x - w / 2 + 32), (float)(y + 30), 14, primary ? T.accentText : T.text);
    ui_text(x - w / 2 + 32, y + 18, 19, primary ? T.accent : T.panel, ALIGN_CENTER, "%s", glyph);
    ui_text(x - w / 2 + 56, y + 15, 24, primary ? T.accentText : T.text, ALIGN_LEFT, "%s", label);
}

static void drawClock(void) {
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    char hm[8], sec[4], date[48];
    strftime(hm, sizeof hm, "%H:%M", tm);
    strftime(sec, sizeof sec, "%S", tm);
    strftime(date, sizeof date, "%A, %d %B %Y", tm);
    int w = ui_text_w(170, hm);
    ui_text(CX - 40, 190, 170, T.text, ALIGN_CENTER, "%s", hm);
    ui_text(CX - 40 + w / 2 + 14, 300, 60, T.accent, ALIGN_LEFT, "%s", sec);
    ui_text(CX, 420, 32, T.subtext, ALIGN_CENTER, "%s", date);
}

static void drawStopwatch(void) {
    char buf[32];
    fmtStopwatch(buf, sizeof buf, swNow());
    ui_text(CX, 130, 120, T.text, ALIGN_CENTER, "%s", buf);

    roundButton(CX - 210, 290, "A", swRunning ? "Stop" : "Start", true);
    roundButton(CX, 290, "X", "Lap", false);
    roundButton(CX + 190, 290, "Y", "Reset", false);

    // laps (newest first)
    ui_rrect(380, 384, 820, 246, 12, T.panel);
    if (nLaps == 0) {
        ui_text(CX, 488, 24, T.subtext, ALIGN_CENTER, "Press X while running to record laps");
        return;
    }
    for (int i = 0; i < 5 && i < nLaps; i++) {
        int k = nLaps - 1 - i, y = 398 + i * 46;
        double split = laps[k] - (k ? laps[k - 1] : 0);
        char a[32], b[32];
        fmtStopwatch(a, sizeof a, split);
        fmtStopwatch(b, sizeof b, laps[k]);
        ui_text(410, y + 6, 24, T.subtext, ALIGN_LEFT, "Lap %d", k + 1);
        ui_text(800, y + 6, 24, T.text, ALIGN_RIGHT, "%s", a);
        ui_text(1170, y + 6, 24, T.subtext, ALIGN_RIGHT, "%s", b);
        if (i < 4) ui_fill(400, y + 44, 780, 1, T.line);
    }
}

static void drawTimer(void) {
    const float cy = 330, r = 205;
    double left = tLeft();
    float frac = tRunning && tTotal > 0 ? (float)(left / tTotal) : 1.0f;
    ui_arc(CX, cy, r - 16, r, -90, 270, T.dark ? T.panel2 : T.line);
    if (frac > 0) ui_arc(CX, cy, r - 16, r, -90, -90 + 360 * frac, tRinging ? ui_rgba(235, 80, 70, 255) : T.accent);

    int s = (int)ceil(left);
    int vals[3] = { s / 3600, s / 60 % 60, s % 60 };
    char parts[3][4];
    for (int i = 0; i < 3; i++) snprintf(parts[i], 4, "%02d", vals[i]);
    int cw = ui_text_w(76, "00"), colon = ui_text_w(76, ":");
    int total = cw * 3 + colon * 2, x = CX - total / 2;
    for (int i = 0; i < 3; i++) {
        bool sel = !tRunning && i == tField;
        if (sel) {
            ui_rrect(x - 8, (int)cy - 60, cw + 16, 112, 10, T.panel);
            ui_selection(x - 8, (int)cy - 60, cw + 16, 112, 10);
            ui_text(x + cw / 2, (int)cy - 102, 22, T.subtext, ALIGN_CENTER, "%s", i == 0 ? "hours" : i == 1 ? "min" : "sec");
        }
        ui_text(x, (int)cy - 50, 76, T.text, ALIGN_LEFT, "%s", parts[i]);
        x += cw;
        if (i < 2) { ui_text(x, (int)cy - 54, 76, T.subtext, ALIGN_LEFT, ":"); x += colon; }
    }
    const char *status = tRinging ? "Time's up!" : !tRunning ? "Up/Down to set, Left/Right to pick"
                       : tPaused ? "Paused" : "Running";
    ui_text(CX, (int)cy + r + 22, 22, tRinging ? ui_rgba(235, 80, 70, 255) : T.subtext, ALIGN_CENTER, "%s", status);
}

static void render(void) {
    ui_header("Timer", "");
    drawIcon();
    ui_sidebar(tabNames, TAB_COUNT, tab);
    if (tab == TAB_CLOCK) drawClock();
    if (tab == TAB_STOPWATCH) drawStopwatch();
    if (tab == TAB_TIMER) drawTimer();

    static const char *const hClock[] = { "L", "R", "R", "Switch tab", "+", "Exit", NULL };
    static const char *const hSw[]    = { "A", "Start/Stop", "X", "Lap", "Y", "Reset", "+", "Exit", NULL };
    static const char *const hTimer[] = { "A", "Start/Pause", "X", "Preset", "Y", "Reset", "+", "Exit", NULL };
    ui_footer(tab == TAB_CLOCK ? hClock : tab == TAB_STOPWATCH ? hSw : hTimer);

    if (tRinging) {
        // flash the whole screen gently while ringing
        float a = 0.5f + 0.5f * sinf((float)ui_time() * 8);
        SDL_Color c = ui_rgba(235, 80, 70, (int)(40 * a));
        ui_fill(0, 0, SCREEN_W, SCREEN_H, c);
        static const char *const dh[] = { "A", "Stop alarm", NULL };
        ui_dialog("Time's up!", "Your timer has finished.", dh);
    }
    ui_present();
}

// ---------------------------------------------------------------- input
static void handleStopwatch(uint32_t d) {
    if (d & BTN_A) {
        if (swRunning) { swAccum += ui_time() - swStart; swRunning = false; }
        else { swStart = ui_time(); swRunning = true; }
    }
    if ((d & BTN_X) && swRunning && nLaps < 100) laps[nLaps++] = swNow();
    if (d & BTN_Y) { swRunning = false; swAccum = 0; nLaps = 0; }
}

static void handleTimer(uint32_t d, uint32_t r) {
    if (!tRunning) {
        if (r & BTN_LEFT) tField = (tField + 2) % 3;
        if (r & BTN_RIGHT) tField = (tField + 1) % 3;
        int lim = tField == 0 ? 24 : 60;
        if (r & BTN_UP) tSet[tField] = (tSet[tField] + 1) % lim;
        if (r & BTN_DOWN) tSet[tField] = (tSet[tField] + lim - 1) % lim;
        if (d & BTN_X) {
            presetIdx = (presetIdx + 1) % (int)(sizeof presets / sizeof presets[0]);
            int p = presets[presetIdx];
            tSet[0] = p / 3600; tSet[1] = p / 60 % 60; tSet[2] = p % 60;
        }
        if ((d & BTN_A) && setSeconds() > 0) {
            tTotal = setSeconds(); tEnd = ui_time() + tTotal;
            tRunning = true; tPaused = false;
        }
    } else {
        if (d & BTN_A) {
            if (tPaused) { tEnd = ui_time() + tLeftWhenPaused; tPaused = false; }
            else { tLeftWhenPaused = tLeft(); tPaused = true; }
        }
    }
    if (d & BTN_Y) { tRunning = tPaused = false; }
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    if (!ui_init("Timer")) return 1;
    initSound();

    while (ui_frame()) {
        uint32_t d = ui_down(), r = ui_repeat();
        if (d & BTN_PLUS) break;

        if (tRinging) {
            if (d & (BTN_A | BTN_B)) { tRinging = false; tRunning = false; }
        } else {
            if (d & BTN_L) tab = (tab + TAB_COUNT - 1) % TAB_COUNT;
            if (d & BTN_R) tab = (tab + 1) % TAB_COUNT;
            if (tab == TAB_STOPWATCH) handleStopwatch(d);
            if (tab == TAB_TIMER) handleTimer(d, r);
        }
        // the timer keeps running on every tab
        if (tRunning && !tPaused && !tRinging && tLeft() <= 0) { tRinging = true; tab = TAB_TIMER; }
        soundTick(tRinging);
        render();
    }
    if (audio) SDL_CloseAudioDevice(audio);
    ui_quit();
    return 0;
}
