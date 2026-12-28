// Internet Speed Test for Nintendo Switch, with a Switch-style interface.
// Measures ping, jitter, download and upload using speed.cloudflare.com.
// Controls: A = start, B = cancel, + = exit

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <sys/stat.h>
#include <curl/curl.h>
#include "ui.h"

#ifdef __SWITCH__
#include <switch.h>
#endif

#define HOST       "speed.cloudflare.com"
#define PING_URL   "https://" HOST "/__down?bytes=0"
#define DL_URL     "https://" HOST "/__down?bytes=25000000"
#define UL_URL     "https://" HOST "/__up"
#define TEST_SECS  10.0
#define PING_COUNT 10
#define UL_CHUNK   (4 * 1024 * 1024)

#ifdef __SWITCH__
#define SAVE_DIR  "sdmc:/switch/speedtest"
#define SAVE_FILE "sdmc:/switch/speedtest/results.txt"
#else
#define SAVE_DIR  "speedtest-data"
#define SAVE_FILE "speedtest-data/results.txt"
#endif

typedef enum { PH_READY, PH_PING, PH_DOWN, PH_UP, PH_DONE, PH_STOPPED, PH_ERROR } Phase;

static Phase  phase = PH_READY;
static double pingMs = -1, jitterMs = -1, downMbps = -1, upMbps = -1;
static double liveValue, shownValue;   // what the gauge is heading to / currently shows
static char   statusMsg[96];
static bool   exitApp;
static CURL  *curl;
static char   ulBuf[UL_CHUNK];

// ---------------------------------------------------------------- connection info
static char connText[48] = "Checking connection...";
static int  wifiBars = -1;    // -1 = wired / unknown
static bool online;

static void readConnection(void) {
#ifdef __SWITCH__
    NifmInternetConnectionType type;
    u32 strength = 0;
    NifmInternetConnectionStatus status;
    if (R_SUCCEEDED(nifmGetInternetConnectionStatus(&type, &strength, &status)) &&
        status == NifmInternetConnectionStatus_Connected) {
        online = true;
        if (type == NifmInternetConnectionType_WiFi) {
            wifiBars = (int)strength;
            snprintf(connText, sizeof connText, "Wi-Fi");
        } else {
            wifiBars = -1;
            snprintf(connText, sizeof connText, "Wired connection");
        }
    } else {
        online = false;
        wifiBars = -1;
        snprintf(connText, sizeof connText, "Not connected");
    }
#else
    online = true; wifiBars = 3;
    snprintf(connText, sizeof connText, "Wi-Fi");
#endif
}

// ---------------------------------------------------------------- gauge
static const double ticks[] = { 0, 1, 5, 10, 25, 50, 100, 250, 500, 1000 };
#define NTICKS (int)(sizeof ticks / sizeof ticks[0])
#define G_X 410
#define G_Y 384
#define G_R 214
#define G_THICK 26
#define G_START 135.0f
#define G_SWEEP 270.0f

static float gaugeFrac(double v) {
    if (v <= 0) return 0;
    for (int i = 1; i < NTICKS; i++) {
        if (v <= ticks[i]) {
            double t = (v - ticks[i - 1]) / (ticks[i] - ticks[i - 1]);
            return (float)((i - 1 + t) / (NTICKS - 1));
        }
    }
    return 1;
}

static void drawAppIcon(void) {
    // mini gauge inside the header tile
    ui_arc(54, 47, 11, 16, 135, 405, ui_mix(T.accentText, T.accent, 0.55f));
    ui_arc(54, 47, 11, 16, 135, 300, T.accentText);
    ui_circle(54, 47, 3.5f, T.accentText);
}

static void drawGauge(void) {
    float frac = gaugeFrac(shownValue);

    ui_arc(G_X, G_Y, G_R - G_THICK, G_R, G_START, G_START + G_SWEEP, T.dark ? T.panel2 : T.line);
    if (frac > 0) {
        SDL_Color c = phase == PH_UP ? ui_rgba(170, 90, 255, 255) : T.accent;
        float end = G_START + G_SWEEP * frac;
        ui_arc(G_X, G_Y, G_R - G_THICK, G_R, G_START, end, c);
        float a = end * (float)M_PI / 180.0f;
        float rm = G_R - G_THICK / 2.0f;
        ui_circle(G_X + cosf(a) * rm, G_Y + sinf(a) * rm, G_THICK / 2.0f + 3, T.text);
    }

    // tick labels
    for (int i = 0; i < NTICKS; i++) {
        float a = (G_START + G_SWEEP * i / (NTICKS - 1)) * (float)M_PI / 180.0f;
        float rl = G_R - G_THICK - 34;
        ui_text((int)(G_X + cosf(a) * rl), (int)(G_Y + sinf(a) * rl) - 11, 18, T.subtext,
                ALIGN_CENTER, "%g", ticks[i]);
    }

    // centre
    if (phase == PH_READY || phase == PH_STOPPED || phase == PH_ERROR) {
        ui_circle(G_X, G_Y, 92, T.panel);
        ui_selection(G_X - 92, G_Y - 92, 184, 184, 92);
        ui_text(G_X, G_Y - 34, 46, T.text, ALIGN_CENTER, "Start");
        ui_button_glyph(G_X, G_Y + 34, "A");
        return;
    }
    const char *label = phase == PH_PING ? "PING" : phase == PH_UP ? "UPLOAD"
                      : phase == PH_DOWN ? "DOWNLOAD" : "DOWNLOAD";
    if (phase == PH_PING) {
        ui_text(G_X, G_Y - 86, 22, T.accent, ALIGN_CENTER, "%s", label);
        ui_text(G_X, G_Y - 54, 84, T.text, ALIGN_CENTER, liveValue > 0 ? "%.0f" : "--", liveValue);
        ui_text(G_X, G_Y + 46, 26, T.subtext, ALIGN_CENTER, "ms");
        return;
    }
    if (phase >= PH_DONE) label = "DOWNLOAD";
    ui_text(G_X, G_Y - 86, 22, phase == PH_UP ? ui_rgba(170, 90, 255, 255) : T.accent,
            ALIGN_CENTER, "%s", label);
    ui_text(G_X, G_Y - 54, 84, T.text, ALIGN_CENTER,
            shownValue >= 100 ? "%.0f" : "%.1f", shownValue);
    ui_text(G_X, G_Y + 46, 26, T.subtext, ALIGN_CENTER, "Mbps");
}

// ---------------------------------------------------------------- result cards
#define CARD_X 730
#define CARD_W 500

static void drawCard(int y, const char *title, SDL_Color dot, double value, const char *fmt,
                     const char *unit, const char *extra, bool active) {
    ui_rrect(CARD_X, y, CARD_W, 100, 10, T.panel);
    if (active) ui_selection(CARD_X, y, CARD_W, 100, 10);
    ui_circle(CARD_X + 32, y + 30, 7, dot);
    ui_text(CARD_X + 50, y + 17, 22, T.subtext, ALIGN_LEFT, "%s", title);
    if (value >= 0) {
        int w = ui_text(CARD_X + 26, y + 42, 44, T.text, ALIGN_LEFT, fmt, value);
        ui_text(CARD_X + 32 + w, y + 60, 22, T.subtext, ALIGN_LEFT, "%s", unit);
    } else {
        ui_text(CARD_X + 26, y + 42, 44, T.line, ALIGN_LEFT, active ? "..." : "--");
    }
    if (extra && extra[0])
        ui_text(CARD_X + CARD_W - 26, y + 60, 22, T.subtext, ALIGN_RIGHT, "%s", extra);
}

static void drawWifi(int x, int y) {
    for (int i = 0; i < 3; i++) {
        int h = 8 + i * 7;
        ui_rrect(x + i * 9, y + 22 - h, 6, h, 2, i < wifiBars ? T.text : T.line);
    }
}

static void drawInfo(void) {
    int y = 474;
    ui_rrect(CARD_X, y, CARD_W, 150, 10, T.panel);
    if (wifiBars >= 0) drawWifi(CARD_X + 26, y + 20);
    ui_text(CARD_X + (wifiBars >= 0 ? 64 : 26), y + 20, 22, online ? T.text : ui_rgba(230, 70, 70, 255),
            ALIGN_LEFT, "%s", connText);
    ui_text(CARD_X + CARD_W - 26, y + 20, 22, T.subtext, ALIGN_RIGHT, "Server: Cloudflare");
    ui_fill(CARD_X + 26, y + 60, CARD_W - 52, 1, T.line);
    SDL_Color c = phase == PH_ERROR ? ui_rgba(230, 70, 70, 255)
                : phase == PH_DONE ? T.accent : T.subtext;
    ui_text(CARD_X + 26, y + 84, 22, c, ALIGN_LEFT, "%s", statusMsg);
}

static void render(void) {
    // ease the gauge towards the live value
    shownValue += (liveValue - shownValue) * 0.18;
    if (fabs(liveValue - shownValue) < 0.05) shownValue = liveValue;

    ui_header("Speed Test", "");
    drawAppIcon();
    drawGauge();

    char jit[32] = "";
    if (jitterMs >= 0) snprintf(jit, sizeof jit, "jitter %.0f ms", jitterMs);
    drawCard(114, "Ping", ui_rgba(255, 190, 40, 255), pingMs, "%.0f", "ms", jit, phase == PH_PING);
    drawCard(234, "Download", T.accent, downMbps, downMbps >= 100 ? "%.0f" : "%.1f", "Mbps", "", phase == PH_DOWN);
    drawCard(354, "Upload", ui_rgba(170, 90, 255, 255), upMbps, upMbps >= 100 ? "%.0f" : "%.1f", "Mbps", "", phase == PH_UP);
    drawInfo();

    bool running = phase == PH_PING || phase == PH_DOWN || phase == PH_UP;
    static const char *const idleHints[] = { "A", "Start test", "+", "Exit", NULL };
    static const char *const runHints[]  = { "B", "Cancel", NULL };
    ui_footer(running ? runHints : idleHints);
    ui_present();
}

// ---------------------------------------------------------------- testing
static double lastDraw;

// Called often during long work: keeps the screen live and checks for B.
// Returns false if the test should stop.
static bool keepAlive(void) {
    double t = ui_time();
    if (t - lastDraw < 1.0 / 30) return true;
    lastDraw = t;
    if (!ui_frame()) { exitApp = true; return false; }
    render();
    return !(ui_down() & BTN_B);
}

static size_t discardCb(char *p, size_t s, size_t n, void *ud) { (void)p; (void)ud; return s * n; }

typedef struct { double start, base, current; bool upload, timeUp, cancelled; } Xfer;

static int progressCb(void *p, curl_off_t dlt, curl_off_t dln, curl_off_t ult, curl_off_t uln) {
    (void)dlt; (void)ult;
    Xfer *x = p;
    if (!x) return keepAlive() ? 0 : 1;
    double el = ui_time() - x->start;
    x->current = x->base + (double)(x->upload ? uln : dln);
    if (el > 0.3) liveValue = x->current * 8.0 / el / 1e6;
    if (!keepAlive()) { x->cancelled = true; return 1; }
    if (el >= TEST_SECS) { x->timeUp = true; return 1; }
    return 0;
}

static void setError(CURLcode r, const char *what) {
    phase = PH_ERROR;
    snprintf(statusMsg, sizeof statusMsg, "%s failed: %s", what, curl_easy_strerror(r));
}

static bool runPing(void) {
    phase = PH_PING; liveValue = 0; shownValue = 0;
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, NULL);
    curl_easy_setopt(curl, CURLOPT_HTTPGET, 1L);
    curl_easy_setopt(curl, CURLOPT_URL, PING_URL);

    double samples[PING_COUNT];
    int n = 0;
    for (int i = 0; i <= PING_COUNT; i++) {   // first request sets up the connection
        CURLcode r = curl_easy_perform(curl);
        if (r == CURLE_ABORTED_BY_CALLBACK) return false;
        if (r != CURLE_OK) { setError(r, "Ping"); return false; }
        double total = 0;
        curl_easy_getinfo(curl, CURLINFO_TOTAL_TIME, &total);
        if (i > 0) {
            samples[n++] = total * 1000.0;
            double sum = 0;
            for (int k = 0; k < n; k++) sum += samples[k];
            liveValue = sum / n;
        }
        lastDraw = 0;
        if (!keepAlive()) return false;
    }
    double sum = 0, jit = 0;
    for (int i = 0; i < n; i++) sum += samples[i];
    for (int i = 1; i < n; i++) jit += fabs(samples[i] - samples[i - 1]);
    pingMs = sum / n;
    jitterMs = n > 1 ? jit / (n - 1) : 0;
    return true;
}

static bool runTransfer(bool upload) {
    phase = upload ? PH_UP : PH_DOWN;
    liveValue = 0; shownValue = 0;
    Xfer x = {0};
    x.upload = upload;
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &x);
    x.start = ui_time();

    while (!x.timeUp && !x.cancelled) {
        if (upload) {
            curl_easy_setopt(curl, CURLOPT_URL, UL_URL);
            curl_easy_setopt(curl, CURLOPT_POSTFIELDS, ulBuf);
            curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)UL_CHUNK);
        } else {
            curl_easy_setopt(curl, CURLOPT_HTTPGET, 1L);
            curl_easy_setopt(curl, CURLOPT_URL, DL_URL);
        }
        CURLcode r = curl_easy_perform(curl);
        if (r == CURLE_ABORTED_BY_CALLBACK) break;
        if (r != CURLE_OK) { setError(r, upload ? "Upload" : "Download"); return false; }
        curl_off_t sz = 0;
        curl_easy_getinfo(curl, upload ? CURLINFO_SIZE_UPLOAD_T : CURLINFO_SIZE_DOWNLOAD_T, &sz);
        x.base += (double)sz;
        x.current = x.base;
    }
    if (x.cancelled) return false;
    double el = ui_time() - x.start;
    double mbps = el > 0 ? x.current * 8.0 / el / 1e6 : 0;
    if (upload) upMbps = mbps; else downMbps = mbps;
    return true;
}

static const char *verdict(void) {
    if (downMbps >= 50 && pingMs < 40) return "Excellent - great for online play";
    if (downMbps >= 15 && pingMs < 80) return "Good - fine for online play";
    if (downMbps >= 5)                 return "OK - online play may lag";
    return "Slow - try moving closer to your router";
}

static void saveResult(void) {
    mkdir(SAVE_DIR, 0777);
    FILE *f = fopen(SAVE_FILE, "a");
    if (!f) return;
    time_t t = time(NULL);
    char date[32];
    strftime(date, sizeof date, "%Y-%m-%d %H:%M", localtime(&t));
    fprintf(f, "%s  ping %.0f ms  jitter %.0f ms  down %.1f Mbps  up %.1f Mbps\n",
            date, pingMs, jitterMs, downMbps, upMbps);
    fclose(f);
}

static void runTest(void) {
    readConnection();
    if (!online) {
        phase = PH_ERROR;
        snprintf(statusMsg, sizeof statusMsg, "Connect to the internet first.");
        return;
    }
    pingMs = jitterMs = downMbps = upMbps = -1;
    snprintf(statusMsg, sizeof statusMsg, "Testing... stay close to your router.");
    lastDraw = 0;

    bool ok = runPing() && runTransfer(false) && runTransfer(true);
    if (exitApp) return;
    if (ok) {
        phase = PH_DONE;
        liveValue = downMbps;
        snprintf(statusMsg, sizeof statusMsg, "%s", verdict());
        saveResult();
    } else if (phase != PH_ERROR) {
        phase = PH_STOPPED;
        liveValue = 0;
        snprintf(statusMsg, sizeof statusMsg, "Test cancelled. Press A to try again.");
    }
}

// Desktop preview only: ST_DEMO=running|done shows sample results.
static void demoState(void) {
#ifndef __SWITCH__
    const char *d = getenv("ST_DEMO");
    if (!d) return;
    if (!strcmp(d, "running")) {
        phase = PH_DOWN; pingMs = 18; jitterMs = 3; liveValue = shownValue = 187.4;
        snprintf(statusMsg, sizeof statusMsg, "Testing... stay close to your router.");
    } else if (!strcmp(d, "done")) {
        phase = PH_DONE; pingMs = 18; jitterMs = 3; downMbps = 214.6; upMbps = 48.2;
        liveValue = shownValue = downMbps;
        snprintf(statusMsg, sizeof statusMsg, "%s", verdict());
    }
#endif
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
#ifdef __SWITCH__
    socketInitializeDefault();
    nifmInitialize(NifmServiceType_User);
#endif
    if (!ui_init("Speed Test")) return 1;
    curl_global_init(CURL_GLOBAL_ALL);
    curl = curl_easy_init();
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "SwitchSpeedTest/2.0");
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, discardCb);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progressCb);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    // No CA certificate store in Switch homebrew; only zeros are uploaded.
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);

    readConnection();
    snprintf(statusMsg, sizeof statusMsg, "Press A to start the test.");
    demoState();

    double lastConn = ui_time();
    while (!exitApp && ui_frame()) {
        uint32_t down = ui_down();
        if (down & BTN_PLUS) break;
        if (down & BTN_A) runTest();
        if (ui_time() - lastConn > 2) { readConnection(); lastConn = ui_time(); }
        render();
    }

    curl_easy_cleanup(curl);
    curl_global_cleanup();
    ui_quit();
#ifdef __SWITCH__
    nifmExit();
    socketExit();
#endif
    return 0;
}
