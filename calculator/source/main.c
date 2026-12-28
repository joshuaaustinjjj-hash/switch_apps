// Calculator for Nintendo Switch. Tap the keys on the touchscreen or use the
// D-pad and A. B deletes the last digit, Y clears.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "ui.h"

#define COLS 4
#define ROWS 5
#define PAD_X 240
#define PAD_W 800
#define KEY_H 66
#define GAP 10
#define PAD_Y 252

typedef struct { const char *label; char code; int col, row, span; } Key;
static const Key keys[] = {
    { "C", 'C', 0, 0, 1 }, { "+/-", 'N', 1, 0, 1 }, { "%", '%', 2, 0, 1 }, { "\xC3\xB7", '/', 3, 0, 1 },
    { "7", '7', 0, 1, 1 }, { "8", '8', 1, 1, 1 }, { "9", '9', 2, 1, 1 }, { "\xC3\x97", '*', 3, 1, 1 },
    { "4", '4', 0, 2, 1 }, { "5", '5', 1, 2, 1 }, { "6", '6', 2, 2, 1 }, { "-", '-', 3, 2, 1 },
    { "1", '1', 0, 3, 1 }, { "2", '2', 1, 3, 1 }, { "3", '3', 2, 3, 1 }, { "+", '+', 3, 3, 1 },
    { "0", '0', 0, 4, 2 }, { ".", '.', 2, 4, 1 }, { "=", '=', 3, 4, 1 },
};
#define NKEYS (int)(sizeof keys / sizeof keys[0])

static char   entry[32] = "0";   // number being typed
static double acc;               // stored left-hand value
static char   op;                // pending operator, 0 if none
static bool   fresh = true;      // next digit starts a new number
static bool   error;
static char   history[96];
static int    selCol = 0, selRow = 4;
static int    pressedKey = -1;
static double pressedAt;

// ---------------------------------------------------------------- logic
static double entryValue(void) { return atof(entry); }

static void setEntry(double v) {
    if (!isfinite(v)) { error = true; snprintf(entry, sizeof entry, "Error"); return; }
    snprintf(entry, sizeof entry, "%.12g", v);
    if (strlen(entry) > 16) snprintf(entry, sizeof entry, "%.9e", v);
}

static const char *opSymbol(char o) {
    return o == '/' ? "\xC3\xB7" : o == '*' ? "\xC3\x97" : o == '-' ? "-" : "+";
}

static double apply(double a, char o, double b) {
    switch (o) {
        case '+': return a + b;
        case '-': return a - b;
        case '*': return a * b;
        case '/': return b == 0 ? NAN : a / b;
    }
    return b;
}

static void clearAll(void) {
    snprintf(entry, sizeof entry, "0");
    acc = 0; op = 0; fresh = true; error = false; history[0] = 0;
}

static void press(char c) {
    if (error && c != 'C') clearAll();
    if (c >= '0' && c <= '9') {
        if (fresh || !strcmp(entry, "0")) { entry[0] = c; entry[1] = 0; fresh = false; }
        else if (strlen(entry) < 15) { size_t n = strlen(entry); entry[n] = c; entry[n + 1] = 0; }
    } else if (c == '.') {
        if (fresh) { snprintf(entry, sizeof entry, "0."); fresh = false; }
        else if (!strchr(entry, '.') && strlen(entry) < 15) strcat(entry, ".");
    } else if (c == 'C') {
        clearAll();
    } else if (c == 'N') {
        if (strcmp(entry, "0")) {
            if (entry[0] == '-') memmove(entry, entry + 1, strlen(entry));
            else if (strlen(entry) < 15) { memmove(entry + 1, entry, strlen(entry) + 1); entry[0] = '-'; }
        }
    } else if (c == '%') {
        setEntry(op ? acc * entryValue() / 100 : entryValue() / 100);
        fresh = true;
    } else if (c == 'B') {
        if (!fresh) {
            size_t n = strlen(entry);
            if (n > 1 && !(n == 2 && entry[0] == '-')) entry[n - 1] = 0;
            else snprintf(entry, sizeof entry, "0");
        }
    } else if (strchr("+-*/", c)) {
        if (op && !fresh) setEntry(apply(acc, op, entryValue()));
        if (error) return;
        acc = entryValue();
        op = c;
        fresh = true;
        snprintf(history, sizeof history, "%s %s", entry, opSymbol(op));
    } else if (c == '=') {
        if (!op) return;
        double b = entryValue();
        char left[32], right[32];
        snprintf(left, sizeof left, "%.12g", acc);
        snprintf(right, sizeof right, "%.12g", b);
        setEntry(apply(acc, op, b));
        snprintf(history, sizeof history, "%s %s %s =", left, opSymbol(op), right);
        op = 0;
        fresh = true;
    }
}

// ---------------------------------------------------------------- drawing
static SDL_Rect keyRect(const Key *k) {
    int kw = (PAD_W - GAP * (COLS - 1)) / COLS;
    SDL_Rect r = { PAD_X + k->col * (kw + GAP), PAD_Y + k->row * (KEY_H + GAP),
                   kw * k->span + GAP * (k->span - 1), KEY_H };
    return r;
}

static int keyAt(int col, int row) {
    for (int i = 0; i < NKEYS; i++)
        if (keys[i].row == row && col >= keys[i].col && col < keys[i].col + keys[i].span) return i;
    return -1;
}

static void drawIcon(void) {
    for (int r = 0; r < 2; r++)
        for (int c = 0; c < 2; c++)
            ui_rrect(37 + c * 18, 29 + r * 18, 14, 14, 3, T.accentText);
}

static void render(void) {
    ui_header("Calculator", "");
    drawIcon();

    // display
    ui_rrect(PAD_X, 102, PAD_W, 138, 14, T.panel);
    ui_text(PAD_X + PAD_W - 28, 116, 24, T.subtext, ALIGN_RIGHT, "%s", history);
    int size = strlen(entry) > 12 ? 52 : 68;
    ui_text(PAD_X + PAD_W - 28, 148, size, error ? ui_rgba(235, 80, 70, 255) : T.text, ALIGN_RIGHT, "%s", entry);

    int sel = keyAt(selCol, selRow);
    for (int i = 0; i < NKEYS; i++) {
        const Key *k = &keys[i];
        SDL_Rect r = keyRect(k);
        bool isOp = strchr("+-*/=", k->code) != NULL;
        bool isFn = strchr("CN%", k->code) != NULL;
        bool active = op && k->code == op && fresh;
        SDL_Color bg = isOp ? T.accent : isFn ? (T.dark ? T.panel2 : ui_rgba(220, 220, 220, 255)) : T.panel;
        if (active) bg = ui_mix(T.accent, T.text, 0.25f);
        if (i == pressedKey && ui_time() - pressedAt < 0.12) bg = ui_mix(bg, T.text, 0.3f);
        ui_rrect(r.x, r.y, r.w, r.h, 12, bg);
        if (i == sel) ui_selection(r.x, r.y, r.w, r.h, 12);
        ui_text(r.x + r.w / 2, r.y + r.h / 2 - 22, 36, isOp ? T.accentText : T.text, ALIGN_CENTER, "%s", k->label);
    }

    static const char *const h[] = { "A", "Press", "B", "Delete", "Y", "Clear", "+", "Exit", NULL };
    ui_footer(h);
    ui_present();
}

static void pressKey(int i) {
    if (i < 0) return;
    pressedKey = i;
    pressedAt = ui_time();
    press(keys[i].code);
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    if (!ui_init("Calculator")) return 1;

    while (ui_frame()) {
        uint32_t d = ui_down(), r = ui_repeat();
        if (d & BTN_PLUS) break;

        // move the selection; skip over the wide "0" key cleanly
        int cur = keyAt(selCol, selRow);
        if (r & BTN_RIGHT) { int c = keys[cur].col + keys[cur].span; if (c < COLS) selCol = c; }
        if (r & BTN_LEFT)  { int c = keys[cur].col - 1; if (c >= 0) selCol = keys[keyAt(c, selRow)].col; }
        if (r & BTN_UP && selRow > 0) selRow--;
        if (r & BTN_DOWN && selRow < ROWS - 1) selRow++;
        if (keyAt(selCol, selRow) >= 0) selCol = keys[keyAt(selCol, selRow)].col;

        if (d & BTN_A) pressKey(keyAt(selCol, selRow));
        if (d & BTN_B) press('B');
        if (d & BTN_Y) press('C');

        int tx, ty;
        if (ui_tap(&tx, &ty)) {
            for (int i = 0; i < NKEYS; i++) {
                SDL_Rect k = keyRect(&keys[i]);
                if (tx >= k.x && tx < k.x + k.w && ty >= k.y && ty < k.y + k.h) {
                    selCol = keys[i].col; selRow = keys[i].row;
                    pressKey(i);
                }
            }
        }
        render();
    }
    ui_quit();
    return 0;
}
