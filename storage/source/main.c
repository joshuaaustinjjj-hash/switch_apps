// Storage Cleaner for Nintendo Switch: finds large files and leftover install
// files (.nsp/.nsz/.xci/.xcz) on the microSD card so you can delete them.
// System folders (Nintendo, atmosphere, bootloader, emuMMC...) are never touched.
// Controls: A = select, Y = select all/none, X = delete selected, + = exit

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <dirent.h>
#include <sys/stat.h>
#include "ui.h"

#ifdef __SWITCH__
#include <switch.h>
#define SD_ROOT "sdmc:/"
#else
#include <sys/statvfs.h>
static const char *SD_ROOT = "sdroot/";
#endif

#define BIG_FILE   (50ull * 1024 * 1024)   // files at least this big are listed
#define MAX_ITEMS  600
#define MAX_STACK  256
#define PATH_LEN   384

typedef struct { char path[PATH_LEN]; uint64_t size; bool installer, sel; } Item;
typedef enum { S_SCAN, S_LIST, S_CONFIRM } Screen;

static Item   items[MAX_ITEMS];
static int    nItems, cursor, scroll;
static Screen screen = S_SCAN;
static char   dirStack[MAX_STACK][PATH_LEN];
static int    sp;
static DIR   *curDir;
static char   curPath[PATH_LEN];
static int    filesScanned;
static double sdFree = -1, sdTotal = -1;

// Folders in the SD root that are skipped completely (system / CFW data)
static const char *const protectedDirs[] = {
    "Nintendo", "atmosphere", "bootloader", "emuMMC", "emummc", "Emutendo",
    "config", "exosphere", "sxos", NULL };
// File types that are never listed
static const char *const keepExt[] = { "nro", "ovl", "keys", "ini", "json", "bin", "txt", "log", NULL };
static const char *const installExt[] = { "nsp", "nsz", "xci", "xcz", NULL };

static const char *ext(const char *name) {
    const char *d = strrchr(name, '.');
    return d ? d + 1 : "";
}

static bool inList(const char *s, const char *const *list) {
    for (int i = 0; list[i]; i++) if (!strcasecmp(s, list[i])) return true;
    return false;
}

static void readSpace(void) {
#ifdef __SWITCH__
    s64 t = 0, f = 0;
    sdTotal = R_SUCCEEDED(nsGetTotalSpaceSize(NcmStorageId_SdCard, &t)) ? (double)t : -1;
    sdFree  = R_SUCCEEDED(nsGetFreeSpaceSize(NcmStorageId_SdCard, &f)) ? (double)f : -1;
#else
    struct statvfs v;
    if (statvfs(SD_ROOT, &v) == 0) {
        sdTotal = (double)v.f_blocks * v.f_frsize;
        sdFree = (double)v.f_bavail * v.f_frsize;
    }
#endif
}

// ---------------------------------------------------------------- scanning
static void startScan(void) {
    nItems = 0; cursor = 0; scroll = 0; filesScanned = 0; sp = 0;
    if (curDir) { closedir(curDir); curDir = NULL; }
    snprintf(dirStack[sp++], PATH_LEN, "%s", SD_ROOT);
    screen = S_SCAN;
}

static int bySize(const void *a, const void *b) {
    const Item *x = a, *y = b;
    return x->size < y->size ? 1 : x->size > y->size ? -1 : 0;
}

// Does a slice of the scan; returns true when finished.
static bool scanSome(double budget) {
    double end = ui_time() + budget;
    while (ui_time() < end) {
        if (!curDir) {
            if (sp == 0) {
                qsort(items, nItems, sizeof(Item), bySize);
                return true;
            }
            snprintf(curPath, PATH_LEN, "%s", dirStack[--sp]);
            curDir = opendir(curPath);
            if (!curDir) continue;
        }
        struct dirent *e = readdir(curDir);
        if (!e) { closedir(curDir); curDir = NULL; continue; }
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;

        char full[PATH_LEN];
        int len = snprintf(full, PATH_LEN - 2, "%s%s", curPath, e->d_name);
        if (len >= PATH_LEN - 3) continue;
        struct stat st;
        if (stat(full, &st) != 0) continue;

        if (S_ISDIR(st.st_mode)) {
            bool atRoot = !strcmp(curPath, SD_ROOT);
            if (atRoot && inList(e->d_name, protectedDirs)) continue;
            if (sp < MAX_STACK) snprintf(dirStack[sp++], PATH_LEN, "%s/", full);
            continue;
        }
        filesScanned++;
        const char *x = ext(e->d_name);
        if (inList(x, keepExt)) continue;
        bool inst = inList(x, installExt);
        uint64_t size = (uint64_t)st.st_size;
        if ((inst || size >= BIG_FILE) && nItems < MAX_ITEMS) {
            Item *it = &items[nItems++];
            snprintf(it->path, PATH_LEN, "%s", full);
            it->size = size;
            it->installer = inst;
            it->sel = false;
        }
    }
    return false;
}

// ---------------------------------------------------------------- helpers
static void fitText(char *out, int n, const char *in, int size, int maxW) {
    snprintf(out, n, "%s", in);
    if (ui_text_w(size, out) <= maxW) return;
    int len = (int)strlen(out);
    while (len > 1) {
        len--;
        while (len > 1 && (out[len] & 0xC0) == 0x80) len--;
        snprintf(out + len, n - len, "...");
        if (ui_text_w(size, out) <= maxW) return;
    }
}

static void selectionTotals(int *count, uint64_t *bytes) {
    *count = 0; *bytes = 0;
    for (int i = 0; i < nItems; i++) if (items[i].sel) { (*count)++; *bytes += items[i].size; }
}

static void deleteSelected(void) {
    int done = 0, failed = 0;
    uint64_t freed = 0;
    int w = 0;
    for (int i = 0; i < nItems; i++) {
        if (items[i].sel) {
            if (remove(items[i].path) == 0) { done++; freed += items[i].size; continue; }
            failed++;
            items[i].sel = false;
        }
        items[w++] = items[i];
    }
    nItems = w;
    if (cursor >= nItems) cursor = nItems ? nItems - 1 : 0;
    readSpace();
    char sz[24], msg[96];
    ui_size_str(freed, sz, sizeof sz);
    if (failed) snprintf(msg, sizeof msg, "Deleted %d files (%s). %d could not be deleted.", done, sz, failed);
    else snprintf(msg, sizeof msg, "Deleted %d files, freed %s", done, sz);
    ui_toast(msg);
}

// ---------------------------------------------------------------- drawing
#define LIST_Y   196
#define ROW_H    62
#define VISIBLE  7

static void drawIcon(void) {
    ui_rrect(38, 30, 32, 6, 2, T.accentText);
    ui_rrect(48, 26, 12, 6, 2, T.accentText);
    ui_rrect(41, 38, 26, 24, 4, T.accentText);
    ui_fill(48, 43, 2, 14, T.accent);
    ui_fill(53, 43, 2, 14, T.accent);
    ui_fill(58, 43, 2, 14, T.accent);
}

static void drawSummary(void) {
    ui_rrect(30, 100, 1220, 80, 12, T.panel);
    if (sdTotal > 0) {
        char f[24], t[24];
        ui_size_str((uint64_t)sdFree, f, sizeof f);
        ui_size_str((uint64_t)sdTotal, t, sizeof t);
        ui_text(56, 114, 22, T.text, ALIGN_LEFT, "microSD: %s free of %s", f, t);
        ui_progress(56, 150, 520, 12, (float)((sdTotal - sdFree) / sdTotal), T.accent);
    }
    if (screen == S_SCAN) return;
    int cnt; uint64_t b; char s[24], s2[24];
    selectionTotals(&cnt, &b);
    uint64_t all = 0;
    for (int i = 0; i < nItems; i++) all += items[i].size;
    ui_size_str(all, s, sizeof s);
    ui_size_str(b, s2, sizeof s2);
    ui_text(1224, 114, 22, T.subtext, ALIGN_RIGHT, "Found %d files  (%s)", nItems, s);
    ui_text(1224, 144, 22, cnt ? T.accent : T.subtext, ALIGN_RIGHT, "Selected %d  (%s)", cnt, s2);
}

static void drawList(void) {
    if (nItems == 0) {
        ui_text(SCREEN_W / 2, 340, 30, T.text, ALIGN_CENTER, "Nothing to clean up");
        ui_text(SCREEN_W / 2, 388, 22, T.subtext, ALIGN_CENTER,
                "No large files or leftover install files were found.");
        return;
    }
    if (cursor < scroll) scroll = cursor;
    if (cursor >= scroll + VISIBLE) scroll = cursor - VISIBLE + 1;
    for (int r = 0; r < VISIBLE && scroll + r < nItems; r++) {
        int i = scroll + r, y = LIST_Y + r * ROW_H;
        Item *it = &items[i];
        bool cur = i == cursor;
        if (cur) { ui_rrect(30, y, 1200, ROW_H - 4, 6, T.panel); ui_selection(30, y, 1200, ROW_H - 4, 6); }
        else ui_fill(40, y + ROW_H - 3, 1180, 1, T.line);
        // checkbox
        int cx = 50, cy = y + 15;
        if (it->sel) {
            ui_rrect(cx, cy, 28, 28, 6, T.accent);
            ui_check(cx, cy, 28, T.accentText);
        } else {
            ui_rrect_outline(cx, cy, 28, 28, 6, 3, T.subtext);
        }
        const char *name = strrchr(it->path, '/');
        name = name ? name + 1 : it->path;
        char shown[UI_LINE], folder[UI_LINE];
        fitText(shown, sizeof shown, name, 23, 820);
        ui_text(96, y + 6, 23, T.text, ALIGN_LEFT, "%s", shown);
        const char *start = it->path + strlen(SD_ROOT) - 1;     // keep the leading '/'
        int flen = (int)(name - start);
        snprintf(folder, sizeof folder, "%.*s", flen > 150 ? 150 : flen, start);
        char fshown[UI_LINE];
        fitText(fshown, sizeof fshown, folder[0] ? folder : "/", 18, 700);
        ui_text(96, y + 34, 18, T.subtext, ALIGN_LEFT, "%s", fshown);
        if (it->installer) {
            int bw = ui_text_w(17, "Install file") + 20;
            ui_rrect(1050 - bw, y + 16, bw, 28, 14, ui_mix(T.panel2, T.accent, 0.2f));
            ui_text(1050 - bw / 2, y + 20, 17, T.text, ALIGN_CENTER, "Install file");
        }
        char sz[24];
        ui_size_str(it->size, sz, sizeof sz);
        ui_text(1206, y + 15, 24, T.text, ALIGN_RIGHT, "%s", sz);
    }
    ui_scrollbar(1240, LIST_Y, VISIBLE * ROW_H - 6, scroll, VISIBLE, nItems);
}

static void render(void) {
    ui_header("Storage Cleaner", "");
    drawIcon();
    drawSummary();
    if (screen == S_SCAN) {
        ui_text(SCREEN_W / 2, 330, 30, T.text, ALIGN_CENTER, "Scanning microSD card...");
        float t = (float)ui_time();
        for (int i = 0; i < 8; i++) {
            float a = (t * 360.0f + i * 45.0f) * 3.14159f / 180.0f;
            SDL_Color c = T.accent; c.a = (Uint8)(60 + i * 24);
            ui_circle(SCREEN_W / 2 + cosf(a) * 26, 440 + sinf(a) * 26, 6, c);
        }
        ui_text(SCREEN_W / 2, 500, 22, T.subtext, ALIGN_CENTER, "%d files checked", filesScanned);
        static const char *const h[] = { "+", "Exit", NULL };
        ui_footer(h);
    } else {
        drawList();
        static const char *const h[] = { "A", "Select", "Y", "Select all", "X", "Delete", "+", "Exit", NULL };
        static const char *const h0[] = { "+", "Exit", NULL };
        ui_footer(nItems ? h : h0);
    }
    if (screen == S_CONFIRM) {
        int cnt; uint64_t b; char sz[24], body[128];
        selectionTotals(&cnt, &b);
        ui_size_str(b, sz, sizeof sz);
        snprintf(body, sizeof body, "%d file%s (%s) will be deleted.\nThis can't be undone.", cnt, cnt == 1 ? "" : "s", sz);
        static const char *const dh[] = { "A", "Delete", "B", "Cancel", NULL };
        ui_dialog("Delete files?", body, dh);
    }
    ui_present();
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
#ifndef __SWITCH__
    if (getenv("UI_SDROOT")) SD_ROOT = getenv("UI_SDROOT");
#endif
    if (!ui_init("Storage Cleaner")) return 1;
#ifdef __SWITCH__
    nsInitialize();
#endif
    readSpace();
    startScan();

    while (ui_frame()) {
        uint32_t d = ui_down(), r = ui_repeat();
        if (d & BTN_PLUS) break;
        switch (screen) {
            case S_SCAN:
                if (scanSome(0.012)) screen = S_LIST;
                break;
            case S_LIST:
                if (!nItems) break;
                if (r & BTN_DOWN) cursor = cursor + 1 < nItems ? cursor + 1 : cursor;
                if (r & BTN_UP) cursor = cursor > 0 ? cursor - 1 : 0;
                if (r & BTN_R) cursor = cursor + VISIBLE < nItems ? cursor + VISIBLE : nItems - 1;
                if (r & BTN_L) cursor = cursor - VISIBLE > 0 ? cursor - VISIBLE : 0;
                if (d & BTN_A) items[cursor].sel = !items[cursor].sel;
                if (d & BTN_Y) {
                    int cnt; uint64_t b;
                    selectionTotals(&cnt, &b);
                    for (int i = 0; i < nItems; i++) items[i].sel = cnt != nItems;
                }
                if (d & BTN_X) {
                    int cnt; uint64_t b;
                    selectionTotals(&cnt, &b);
                    if (cnt) screen = S_CONFIRM;
                    else ui_toast("Select files with A first");
                }
                break;
            case S_CONFIRM:
                if (d & BTN_A) { deleteSelected(); screen = S_LIST; }
                else if (d & BTN_B) screen = S_LIST;
                break;
        }
        render();
    }
    if (curDir) closedir(curDir);
#ifdef __SWITCH__
    nsExit();
#endif
    ui_quit();
    return 0;
}
