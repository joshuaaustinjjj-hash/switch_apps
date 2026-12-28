// System Info for Nintendo Switch: battery, storage, system and network at a glance.
// Controls: + = exit

#include <stdio.h>
#include <string.h>
#include <time.h>
#include "ui.h"

#ifdef __SWITCH__
#include <switch.h>
#endif

typedef struct {
    int    battery;          // %
    bool   charging, fullPower;
    double sdTotal, sdFree, nandTotal, nandFree;   // bytes, <0 if unknown
    char   firmware[32], model[48], nickname[64];
    bool   online, wifi;
    int    wifiBars;
    char   ip[24];
    double uptime;           // seconds since the console booted
} Info;

static Info info;

static const char *modelName(int m) {
    switch (m) {
        case 1: return "Nintendo Switch";
        case 2: return "Nintendo Switch (prototype)";
        case 3: return "Nintendo Switch (2019 model)";
        case 4: return "Nintendo Switch Lite";
        case 5: return "Development unit";
        case 6: return "Nintendo Switch OLED";
        default: return "Unknown model";
    }
}

static void readFast(void) {
#ifdef __SWITCH__
    u32 pct = 0;
    if (R_SUCCEEDED(psmGetBatteryChargePercentage(&pct))) info.battery = (int)pct;
    PsmChargerType ct = PsmChargerType_Unconnected;
    psmGetChargerType(&ct);
    info.charging = ct != PsmChargerType_Unconnected;
    bool enough = false;
    if (R_SUCCEEDED(psmIsEnoughPowerSupplied(&enough))) info.fullPower = enough;

    NifmInternetConnectionType type;
    u32 strength = 0;
    NifmInternetConnectionStatus status;
    info.online = R_SUCCEEDED(nifmGetInternetConnectionStatus(&type, &strength, &status)) &&
                  status == NifmInternetConnectionStatus_Connected;
    info.wifi = info.online && type == NifmInternetConnectionType_WiFi;
    info.wifiBars = (int)strength;
    u32 ip = 0;
    if (info.online && R_SUCCEEDED(nifmGetCurrentIpAddress(&ip)))
        snprintf(info.ip, sizeof info.ip, "%u.%u.%u.%u", ip & 255, (ip >> 8) & 255, (ip >> 16) & 255, ip >> 24);
    else
        snprintf(info.ip, sizeof info.ip, "-");
    info.uptime = (double)armGetSystemTick() / (double)armGetSystemTickFreq();
#else
    info.battery = 82; info.charging = true; info.fullPower = true;
    info.online = true; info.wifi = true; info.wifiBars = 3;
    snprintf(info.ip, sizeof info.ip, "192.168.1.42");
    info.uptime = 3 * 3600 + 25 * 60 + 12;
#endif
}

static void readSlow(void) {
#ifdef __SWITCH__
    s64 t = 0, f = 0;
    info.sdTotal = R_SUCCEEDED(nsGetTotalSpaceSize(NcmStorageId_SdCard, &t)) ? (double)t : -1;
    info.sdFree  = R_SUCCEEDED(nsGetFreeSpaceSize(NcmStorageId_SdCard, &f)) ? (double)f : -1;
    info.nandTotal = R_SUCCEEDED(nsGetTotalSpaceSize(NcmStorageId_BuiltInUser, &t)) ? (double)t : -1;
    info.nandFree  = R_SUCCEEDED(nsGetFreeSpaceSize(NcmStorageId_BuiltInUser, &f)) ? (double)f : -1;
#else
    info.sdTotal = 256e9; info.sdFree = 98.4e9;
    info.nandTotal = 25.4e9; info.nandFree = 11.2e9;
#endif
}

static void readOnce(void) {
#ifdef __SWITCH__
    SetSysFirmwareVersion fw;
    if (R_SUCCEEDED(setsysGetFirmwareVersion(&fw)))
        snprintf(info.firmware, sizeof info.firmware, "%s", fw.display_version);
    else
        snprintf(info.firmware, sizeof info.firmware, "Unknown");
    SetSysProductModel m;
    snprintf(info.model, sizeof info.model, "%s",
             R_SUCCEEDED(setsysGetProductModel(&m)) ? modelName((int)m) : "Unknown model");
    SetSysDeviceNickName nn;
    if (R_SUCCEEDED(setsysGetDeviceNickname(&nn)))
        snprintf(info.nickname, sizeof info.nickname, "%s", nn.nickname);
#else
    snprintf(info.firmware, sizeof info.firmware, "19.0.1");
    snprintf(info.model, sizeof info.model, "%s", modelName(6));
    snprintf(info.nickname, sizeof info.nickname, "Josh's Switch");
#endif
}

// ---------------------------------------------------------------- drawing
#define CW 393
#define CH 252
static const int colX[3] = { 30, 30 + CW + 20, 30 + 2 * (CW + 20) };
static const int rowY[2] = { 106, 106 + CH + 18 };

static void card(int c, int r, const char *title) {
    ui_rrect(colX[c], rowY[r], CW, CH, 12, T.panel);
    ui_text(colX[c] + 26, rowY[r] + 20, 22, T.subtext, ALIGN_LEFT, "%s", title);
}

static void kv(int c, int r, int line, const char *k, const char *v) {
    int y = rowY[r] + 70 + line * 54;
    ui_text(colX[c] + 26, y, 21, T.subtext, ALIGN_LEFT, "%s", k);
    ui_text(colX[c] + CW - 26, y, 23, T.text, ALIGN_RIGHT, "%s", v);
    if (line < 2) ui_fill(colX[c] + 26, y + 40, CW - 52, 1, T.line);
}

static void storageCard(int c, const char *title, double total, double freeB) {
    card(c, 0, title);
    int x = colX[c] + 26, y = rowY[0];
    if (total <= 0) {
        ui_text(x, y + 80, 28, T.subtext, ALIGN_LEFT, "Not available");
        return;
    }
    double used = total - freeB;
    char a[24], b[24];
    ui_size_str((uint64_t)freeB, a, sizeof a);
    ui_size_str((uint64_t)total, b, sizeof b);
    int w = ui_text(x, y + 62, 50, T.text, ALIGN_LEFT, "%s", a);
    ui_text(x + w + 10, y + 86, 22, T.subtext, ALIGN_LEFT, "free");
    float frac = (float)(used / total);
    SDL_Color fg = frac > 0.9f ? ui_rgba(235, 80, 70, 255) : T.accent;
    ui_progress(x, y + 150, CW - 52, 16, frac, fg);
    ui_text(x, y + 184, 21, T.subtext, ALIGN_LEFT, "%.0f%% used", frac * 100);
    ui_text(colX[c] + CW - 26, y + 184, 21, T.subtext, ALIGN_RIGHT, "of %s", b);
}

static void batteryCard(void) {
    card(0, 0, "Battery");
    int x = colX[0] + 26, y = rowY[0];
    int w = ui_text(x, y + 56, 64, T.text, ALIGN_LEFT, "%d", info.battery);
    ui_text(x + w + 6, y + 88, 28, T.subtext, ALIGN_LEFT, "%%");
    // big battery shape
    int bx = colX[0] + CW - 150, by = y + 70;
    SDL_Color fill = info.battery <= 15 ? ui_rgba(235, 80, 70, 255)
                   : info.charging ? ui_rgba(60, 200, 100, 255) : T.text;
    ui_rrect_outline(bx, by, 110, 54, 10, 4, T.text);
    ui_rrect(bx + 112, by + 17, 8, 20, 3, T.text);
    int fw = (int)(98 * info.battery / 100.0f);
    if (fw > 4) ui_rrect(bx + 6, by + 6, fw, 42, 6, fill);
    const char *st = !info.charging ? "On battery"
                   : info.battery >= 100 ? "Fully charged"
                   : info.fullPower ? "Charging" : "Charging slowly";
    ui_fill(x, y + 168, CW - 52, 1, T.line);
    ui_text(x, y + 188, 23, info.charging ? ui_rgba(60, 200, 100, 255) : T.text, ALIGN_LEFT, "%s", st);
}

static void drawIcon(void) {
    ui_circle(54, 34, 4, T.accentText);
    ui_rrect(51, 41, 7, 18, 3, T.accentText);
}

static void render(void) {
    ui_header("System Info", "");
    drawIcon();

    batteryCard();
    storageCard(1, "microSD card", info.sdTotal, info.sdFree);
    storageCard(2, "System memory", info.nandTotal, info.nandFree);

    card(0, 1, "Console");
    kv(0, 1, 0, "Model", info.model);
    kv(0, 1, 1, "Firmware", info.firmware);
    kv(0, 1, 2, "Name", info.nickname[0] ? info.nickname : "-");

    card(1, 1, "Network");
    kv(1, 1, 0, "Status", !info.online ? "Offline" : info.wifi ? "Wi-Fi" : "Wired");
    char bars[16] = "-";
    if (info.wifi) snprintf(bars, sizeof bars, "%d of 3", info.wifiBars);
    kv(1, 1, 1, "Signal", bars);
    kv(1, 1, 2, "IP address", info.ip);

    card(2, 1, "Time");
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    char clk[16], date[40], up[32];
    strftime(clk, sizeof clk, "%H:%M:%S", tm);
    strftime(date, sizeof date, "%a %d %b %Y", tm);
    int u = (int)info.uptime;
    if (u >= 86400) snprintf(up, sizeof up, "%dd %dh %dm", u / 86400, u / 3600 % 24, u / 60 % 60);
    else snprintf(up, sizeof up, "%dh %dm", u / 3600, u / 60 % 60);
    kv(2, 1, 0, "Clock", clk);
    kv(2, 1, 1, "Date", date);
    kv(2, 1, 2, "On since boot", up);

    static const char *const hints[] = { "+", "Exit", NULL };
    ui_footer(hints);
    ui_present();
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    if (!ui_init("System Info")) return 1;
#ifdef __SWITCH__
    nsInitialize();
    setsysInitialize();
    nifmInitialize(NifmServiceType_User);
#endif
    readOnce();
    readSlow();
    readFast();
    double lastFast = ui_time(), lastSlow = ui_time();

    while (ui_frame()) {
        if (ui_down() & BTN_PLUS) break;
        double t = ui_time();
        if (t - lastFast > 1) { readFast(); lastFast = t; }
        if (t - lastSlow > 5) { readSlow(); lastSlow = t; }
        render();
    }
#ifdef __SWITCH__
    nifmExit();
    setsysExit();
    nsExit();
#endif
    ui_quit();
    return 0;
}
