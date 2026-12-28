// File Browser for Nintendo Switch: browse the microSD card and read text files
// (logs, configs, notes). Read-only: it never changes or deletes anything.
// Controls: A = open, B = back, L/R = page, + = exit

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <dirent.h>
#include <sys/stat.h>
#include "ui.h"

#ifdef __SWITCH__
#define SD_ROOT "sdmc:/"
#else
static const char *SD_ROOT = "sdroot/";
#endif

#define MAX_ENTRIES 2000
#define PATH_LEN    512
#define MAX_DEPTH   32
#define MAX_TEXT    (256 * 1024)
#define MAX_LINES   6000

typedef struct { char name[256]; bool dir; uint64_t size; } Entry;
typedef enum { V_LIST, V_TEXT, V_INFO } View;

static Entry  entries[MAX_ENTRIES];
static int    nEntries, cursor, scroll;
static char   path[PATH_LEN];
static int    depth, cursorStack[MAX_DEPTH];
static View   view = V_LIST;

static char   textBuf[MAX_TEXT + 1];
static char   lines[MAX_LINES][UI_LINE];
static int    nLines, textTop;
static bool   truncated;
static char   infoBody[256];

// ---------------------------------------------------------------- listing
static int cmpEntry(const void *a, const void *b) {
    const Entry *x = a, *y = b;
    if (x->dir != y->dir) return x->dir ? -1 : 1;
    return strcasecmp(x->name, y->name);
}

static void loadDir(void) {
    nEntries = 0;
    DIR *d = opendir(path);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && nEntries < MAX_ENTRIES) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        Entry *en = &entries[nEntries];
        snprintf(en->name, sizeof en->name, "%s", e->d_name);
        char full[PATH_LEN + 256];
        snprintf(full, sizeof full, "%s%s", path, e->d_name);
        struct stat st;
        if (stat(full, &st) != 0) continue;
        en->dir = S_ISDIR(st.st_mode);
        en->size = (uint64_t)st.st_size;
        nEntries++;
    }
    closedir(d);
    qsort(entries, nEntries, sizeof(Entry), cmpEntry);
}

static void enterDir(const char *name) {
    if (depth >= MAX_DEPTH - 1 || strlen(path) + strlen(name) + 2 >= PATH_LEN) return;
    cursorStack[depth++] = cursor;
    strcat(path, name);
    strcat(path, "/");
    cursor = scroll = 0;
    loadDir();
}

static void goUp(void) {
    if (depth == 0) return;
    path[strlen(path) - 1] = 0;          // drop trailing '/'
    char *slash = strrchr(path, '/');
    if (slash) slash[1] = 0;
    cursor = cursorStack[--depth];
    scroll = 0;
    loadDir();
    if (cursor >= nEntries) cursor = nEntries ? nEntries - 1 : 0;
}

// ---------------------------------------------------------------- opening files
static bool looksText(const char *buf, size_t n) {
    size_t bad = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)buf[i];
        if (c == 0) return false;
        if (c < 9 || (c > 13 && c < 32)) bad++;
    }
    return n == 0 || bad * 100 / n < 3;
}

static void openFile(Entry *en) {
    char full[PATH_LEN + 256];
    snprintf(full, sizeof full, "%s%s", path, en->name);
    char sz[24];
    ui_size_str(en->size, sz, sizeof sz);
    FILE *f = fopen(full, "rb");
    if (!f) {
        snprintf(infoBody, sizeof infoBody, "%s\nThis file couldn't be opened.", sz);
        view = V_INFO;
        return;
    }
    size_t n = fread(textBuf, 1, MAX_TEXT, f);
    fclose(f);
    textBuf[n] = 0;
    if (!looksText(textBuf, n < 4096 ? n : 4096)) {
        snprintf(infoBody, sizeof infoBody, "%s\nThis isn't a text file, so it can't be shown.", sz);
        view = V_INFO;
        return;
    }
    truncated = en->size > MAX_TEXT;
    for (size_t i = 0; i < n; i++) {
        if (textBuf[i] == '\t') textBuf[i] = ' ';
        if (textBuf[i] == '\r') textBuf[i] = (i + 1 < n && textBuf[i + 1] == '\n') ? ' ' : '\n';
    }
    nLines = ui_wrap(textBuf, 21, 1150, lines, MAX_LINES);
    textTop = 0;
    view = V_TEXT;
}

// ---------------------------------------------------------------- drawing
#define LIST_Y  150
#define ROW_H   60
#define VISIBLE 8
#define TEXT_Y  152
#define LINE_H  30
#define TEXT_VIS 15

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

static void folderIcon(int x, int y, SDL_Color c) {
    ui_rrect(x, y, 16, 8, 3, c);
    ui_rrect(x, y + 4, 34, 24, 4, c);
}

static void fileIcon(int x, int y) {
    ui_rrect_outline(x + 4, y, 26, 32, 4, 3, T.subtext);
    ui_fill(x + 10, y + 10, 14, 2, T.subtext);
    ui_fill(x + 10, y + 16, 14, 2, T.subtext);
    ui_fill(x + 10, y + 22, 9, 2, T.subtext);
}

static void drawIcon(void) {
    folderIcon(37, 30, T.accentText);
}

static void drawPath(void) {
    char shown[UI_LINE], disp[PATH_LEN + 16];
    snprintf(disp, sizeof disp, "SD card/%s", path + strlen(SD_ROOT));
    fitText(shown, sizeof shown, disp, 21, 1100);
    ui_text(40, 104, 21, T.subtext, ALIGN_LEFT, "%s", shown);
}

static void drawList(void) {
    drawPath();
    if (nEntries == 0) {
        ui_text(SCREEN_W / 2, 360, 26, T.subtext, ALIGN_CENTER, "This folder is empty");
        return;
    }
    if (cursor < scroll) scroll = cursor;
    if (cursor >= scroll + VISIBLE) scroll = cursor - VISIBLE + 1;
    for (int r = 0; r < VISIBLE && scroll + r < nEntries; r++) {
        int i = scroll + r, y = LIST_Y + r * ROW_H;
        Entry *en = &entries[i];
        bool cur = i == cursor;
        if (cur) { ui_rrect(30, y, 1200, ROW_H - 4, 6, T.panel); ui_selection(30, y, 1200, ROW_H - 4, 6); }
        else ui_fill(40, y + ROW_H - 3, 1180, 1, T.line);
        if (en->dir) folderIcon(52, y + 13, T.accent); else fileIcon(52, y + 12);
        char shown[UI_LINE];
        fitText(shown, sizeof shown, en->name, 24, 880);
        ui_text(104, y + 13, 24, T.text, ALIGN_LEFT, "%s", shown);
        char sz[24] = "";
        if (!en->dir) ui_size_str(en->size, sz, sizeof sz);
        ui_text(1206, y + 15, 22, T.subtext, ALIGN_RIGHT, "%s", sz);
    }
    ui_scrollbar(1240, LIST_Y, VISIBLE * ROW_H - 6, scroll, VISIBLE, nEntries);
}

static void drawText(void) {
    Entry *en = &entries[cursor];
    char shown[UI_LINE];
    fitText(shown, sizeof shown, en->name, 24, 900);
    ui_text(40, 102, 24, T.text, ALIGN_LEFT, "%s", shown);
    ui_text(1240, 106, 20, T.subtext, ALIGN_RIGHT, "Line %d of %d%s", nLines ? textTop + 1 : 0, nLines,
            truncated ? " (first 256 KB)" : "");
    ui_rrect(30, 142, 1220, 492, 10, T.panel);
    for (int i = 0; i < TEXT_VIS && textTop + i < nLines; i++)
        ui_text(54, TEXT_Y + i * LINE_H + 6, 21, T.text, ALIGN_LEFT, "%s", lines[textTop + i]);
    ui_scrollbar(1234, 152, 472, textTop, TEXT_VIS, nLines);
}

static void render(void) {
    ui_header("Files", "");
    drawIcon();
    if (view == V_TEXT) {
        drawText();
        static const char *const h[] = { "L", "Page up", "R", "Page down", "B", "Close", NULL };
        ui_footer(h);
    } else {
        drawList();
        static const char *const h[] = { "A", "Open", "B", "Back", "+", "Exit", NULL };
        ui_footer(h);
    }
    if (view == V_INFO) {
        static const char *const dh[] = { "B", "Close", NULL };
        ui_dialog(entries[cursor].name, infoBody, dh);
    }
    ui_present();
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
#ifndef __SWITCH__
    if (getenv("UI_SDROOT")) SD_ROOT = getenv("UI_SDROOT");
#endif
    if (!ui_init("Files")) return 1;
    snprintf(path, sizeof path, "%s", SD_ROOT);
    loadDir();

    while (ui_frame()) {
        uint32_t d = ui_down(), r = ui_repeat();
        if (d & BTN_PLUS) break;
        switch (view) {
            case V_LIST:
                if (r & BTN_DOWN && cursor + 1 < nEntries) cursor++;
                if (r & BTN_UP && cursor > 0) cursor--;
                if (r & BTN_R) cursor = cursor + VISIBLE < nEntries ? cursor + VISIBLE : (nEntries ? nEntries - 1 : 0);
                if (r & BTN_L) cursor = cursor > VISIBLE ? cursor - VISIBLE : 0;
                if ((d & BTN_A) && nEntries) {
                    if (entries[cursor].dir) enterDir(entries[cursor].name);
                    else openFile(&entries[cursor]);
                }
                if (d & BTN_B) goUp();
                break;
            case V_TEXT: {
                int maxTop = nLines > TEXT_VIS ? nLines - TEXT_VIS : 0;
                if (r & BTN_DOWN) textTop++;
                if (r & BTN_UP) textTop--;
                if (r & BTN_R) textTop += TEXT_VIS;
                if (r & BTN_L) textTop -= TEXT_VIS;
                if (textTop > maxTop) textTop = maxTop;
                if (textTop < 0) textTop = 0;
                if (d & BTN_B) view = V_LIST;
                break;
            }
            case V_INFO:
                if (d & (BTN_B | BTN_A)) view = V_LIST;
                break;
        }
        render();
    }
    ui_quit();
    return 0;
}
