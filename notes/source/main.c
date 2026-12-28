// Notes for Nintendo Switch: write quick notes with the Switch keyboard.
// Notes are saved as text files in /switch/notes/ on the microSD card.
// Controls: A = edit, X = new note, Y = delete, + = exit

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <dirent.h>
#include <sys/stat.h>
#include "ui.h"

#ifdef __SWITCH__
#define NOTES_DIR "sdmc:/switch/notes/"
#else
#define NOTES_DIR "notes-data/"
#endif

#define MAX_NOTES 200
#define NOTE_MAX  4001        // bytes (about 1000 characters)
#define PREVIEW_LINES 400

typedef struct { char file[96]; char text[NOTE_MAX]; time_t mtime; } Note;
typedef enum { V_LIST, V_CONFIRM } View;

static Note  notes[MAX_NOTES];
static int   nNotes, cursor, scroll;
static View  view = V_LIST;
static char  preview[PREVIEW_LINES][UI_LINE];
static int   nPreview, previewFor = -1;

// ---------------------------------------------------------------- files
static int byTime(const void *a, const void *b) {
    const Note *x = a, *y = b;
    return x->mtime < y->mtime ? 1 : x->mtime > y->mtime ? -1 : strcmp(y->file, x->file);
}

static void loadNotes(void) {
    nNotes = 0;
    mkdir(NOTES_DIR, 0777);
    DIR *d = opendir(NOTES_DIR);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && nNotes < MAX_NOTES) {
        const char *dot = strrchr(e->d_name, '.');
        if (!dot || strcasecmp(dot, ".txt") || strlen(e->d_name) >= sizeof notes[0].file) continue;
        Note *n = &notes[nNotes];
        snprintf(n->file, sizeof n->file, "%s", e->d_name);
        char full[160];
        snprintf(full, sizeof full, NOTES_DIR "%s", n->file);
        FILE *f = fopen(full, "rb");
        if (!f) continue;
        size_t len = fread(n->text, 1, NOTE_MAX - 1, f);
        fclose(f);
        n->text[len] = 0;
        struct stat st;
        n->mtime = stat(full, &st) == 0 ? st.st_mtime : 0;
        nNotes++;
    }
    closedir(d);
    qsort(notes, nNotes, sizeof(Note), byTime);
    previewFor = -1;
}

static bool saveNote(const char *file, const char *text) {
    char full[160];
    snprintf(full, sizeof full, NOTES_DIR "%s", file);
    FILE *f = fopen(full, "wb");
    if (!f) return false;
    fwrite(text, 1, strlen(text), f);
    fclose(f);
    return true;
}

static void newNote(void) {
    static char buf[NOTE_MAX];
    buf[0] = 0;
    if (!ui_keyboard("New note", "", buf, sizeof buf, true)) return;
    char name[96];
    time_t t = time(NULL);
    struct tm *tm = localtime(&t);
    char stamp[32];
    strftime(stamp, sizeof stamp, "%Y%m%d_%H%M%S", tm);
    snprintf(name, sizeof name, "note_%s.txt", stamp);
    for (int i = 2; i < 100; i++) {                 // avoid overwriting a note from the same second
        char full[160];
        snprintf(full, sizeof full, NOTES_DIR "%s", name);
        struct stat st;
        if (stat(full, &st) != 0) break;
        snprintf(name, sizeof name, "note_%s_%d.txt", stamp, i);
    }
    if (saveNote(name, buf)) { loadNotes(); cursor = 0; ui_toast("Note saved"); }
    else ui_toast("Couldn't save the note");
}

static void editNote(void) {
    if (!nNotes) return;
    static char buf[NOTE_MAX];
    buf[0] = 0;
    if (!ui_keyboard("Edit note", notes[cursor].text, buf, sizeof buf, true)) return;
    char file[96];
    snprintf(file, sizeof file, "%s", notes[cursor].file);
    if (saveNote(file, buf)) {
        loadNotes();
        for (int i = 0; i < nNotes; i++) if (!strcmp(notes[i].file, file)) cursor = i;
        ui_toast("Note saved");
    } else ui_toast("Couldn't save the note");
}

static void deleteNote(void) {
    char full[160];
    snprintf(full, sizeof full, NOTES_DIR "%s", notes[cursor].file);
    if (remove(full) == 0) ui_toast("Note deleted");
    else ui_toast("Couldn't delete the note");
    loadNotes();
    if (cursor >= nNotes) cursor = nNotes ? nNotes - 1 : 0;
}

// ---------------------------------------------------------------- drawing
#define LIST_X 30
#define LIST_W 440
#define ROW_H  86
#define VISIBLE 6

static void fitText(char *out, int n, const char *in, int size, int maxW) {
    // first line only
    int len = 0;
    while (in[len] && in[len] != '\n' && len < n - 4) len++;
    snprintf(out, n, "%.*s", len, in);
    if (!out[0]) snprintf(out, n, "(empty note)");
    if (ui_text_w(size, out) <= maxW) return;
    len = (int)strlen(out);
    while (len > 1) {
        len--;
        while (len > 1 && (out[len] & 0xC0) == 0x80) len--;
        snprintf(out + len, n - len, "...");
        if (ui_text_w(size, out) <= maxW) return;
    }
}

static void fmtDate(char *out, int n, time_t t) {
    struct tm *tm = localtime(&t);
    strftime(out, n, "%d %b %Y, %H:%M", tm);
}

static void drawIcon(void) {
    ui_rrect(38, 26, 32, 40, 5, T.accentText);
    ui_fill(44, 36, 20, 3, T.accent);
    ui_fill(44, 44, 20, 3, T.accent);
    ui_fill(44, 52, 13, 3, T.accent);
}

static void render(void) {
    ui_header("Notes", "");
    drawIcon();

    if (nNotes == 0) {
        ui_text(SCREEN_W / 2, 320, 30, T.text, ALIGN_CENTER, "No notes yet");
        ui_text(SCREEN_W / 2, 368, 22, T.subtext, ALIGN_CENTER, "Press X to write your first note.");
        static const char *const h[] = { "X", "New note", "+", "Exit", NULL };
        ui_footer(h);
        ui_present();
        return;
    }

    // list
    if (cursor < scroll) scroll = cursor;
    if (cursor >= scroll + VISIBLE) scroll = cursor - VISIBLE + 1;
    for (int r = 0; r < VISIBLE && scroll + r < nNotes; r++) {
        int i = scroll + r, y = 104 + r * ROW_H;
        bool cur = i == cursor;
        if (cur) { ui_rrect(LIST_X, y, LIST_W, ROW_H - 6, 8, T.panel); ui_selection(LIST_X, y, LIST_W, ROW_H - 6, 8); }
        else ui_fill(LIST_X + 10, y + ROW_H - 4, LIST_W - 20, 1, T.line);
        char title[UI_LINE], date[40];
        fitText(title, sizeof title, notes[i].text, 23, LIST_W - 44);
        fmtDate(date, sizeof date, notes[i].mtime);
        ui_text(LIST_X + 22, y + 12, 23, T.text, ALIGN_LEFT, "%s", title);
        ui_text(LIST_X + 22, y + 46, 18, T.subtext, ALIGN_LEFT, "%s", date);
    }
    ui_scrollbar(LIST_X + LIST_W + 10, 104, VISIBLE * ROW_H - 6, scroll, VISIBLE, nNotes);

    // preview
    int px = 500, pw = 750;
    ui_rrect(px, 104, pw, 524, 12, T.panel);
    if (previewFor != cursor) {
        nPreview = ui_wrap(notes[cursor].text, 23, pw - 60, preview, PREVIEW_LINES);
        previewFor = cursor;
    }
    char date[40];
    fmtDate(date, sizeof date, notes[cursor].mtime);
    ui_text(px + 30, 122, 19, T.subtext, ALIGN_LEFT, "%s", date);
    ui_fill(px + 30, 156, pw - 60, 1, T.line);
    for (int i = 0; i < 13 && i < nPreview; i++)
        ui_text(px + 30, 172 + i * 34, 23, T.text, ALIGN_LEFT, "%s", preview[i]);
    if (nPreview > 13) ui_text(px + pw - 30, 596, 19, T.subtext, ALIGN_RIGHT, "Press A to see the whole note");

    static const char *const h[] = { "A", "Edit", "X", "New", "Y", "Delete", "+", "Exit", NULL };
    ui_footer(h);
    if (view == V_CONFIRM) {
        static const char *const dh[] = { "A", "Delete", "B", "Cancel", NULL };
        ui_dialog("Delete this note?", "This can't be undone.", dh);
    }
    ui_present();
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    if (!ui_init("Notes")) return 1;
    loadNotes();

    while (ui_frame()) {
        uint32_t d = ui_down(), r = ui_repeat();
        if (d & BTN_PLUS) break;
        if (view == V_CONFIRM) {
            if (d & BTN_A) { deleteNote(); view = V_LIST; }
            else if (d & BTN_B) view = V_LIST;
        } else {
            if ((r & BTN_DOWN) && cursor + 1 < nNotes) cursor++;
            if ((r & BTN_UP) && cursor > 0) cursor--;
            if (d & BTN_X) newNote();
            if ((d & BTN_A) && nNotes) editNote();
            if ((d & BTN_Y) && nNotes) view = V_CONFIRM;
        }
        render();
    }
    ui_quit();
    return 0;
}
