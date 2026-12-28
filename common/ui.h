// Shared Switch-style UI for homebrew apps (SDL2 + SDL2_ttf).
// On the Switch it uses the console's own system font and follows the
// system theme (Basic White / Basic Black). It also builds on a desktop
// (with -DDESKTOP) for previewing.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <SDL.h>

#define SCREEN_W 1280
#define SCREEN_H 720
#define HEADER_H 88     // content starts below this line
#define FOOTER_Y 647    // content ends above this line

// Buttons (our own bitmask, same on Switch and desktop)
enum {
    BTN_A = 1 << 0, BTN_B = 1 << 1, BTN_X = 1 << 2, BTN_Y = 1 << 3,
    BTN_PLUS = 1 << 4, BTN_MINUS = 1 << 5,
    BTN_UP = 1 << 6, BTN_DOWN = 1 << 7, BTN_LEFT = 1 << 8, BTN_RIGHT = 1 << 9,
    BTN_L = 1 << 10, BTN_R = 1 << 11,
    BTN_ZL = 1 << 12, BTN_ZR = 1 << 13, BTN_LSTICK = 1 << 14, BTN_RSTICK = 1 << 15,
    // D-pad only (without the stick), for apps that show them separately
    BTN_DUP = 1 << 16, BTN_DDOWN = 1 << 17, BTN_DLEFT = 1 << 18, BTN_DRIGHT = 1 << 19,
};

enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT };

typedef struct {
    SDL_Color bg, panel, panel2, line, text, subtext, accent, accentText, dim;
    bool dark;
} Theme;

extern Theme         T;   // current theme colours
extern SDL_Renderer *R;

bool     ui_init(const char *appTitle);
void     ui_quit(void);
bool     ui_frame(void);          // pump events + input; false = app should close
uint32_t ui_down(void);           // buttons newly pressed this frame
uint32_t ui_held(void);
void     ui_poll_input(void);     // update input without starting a frame (for long tasks)
void     ui_present(void);
double   ui_time(void);           // seconds, monotonic

// Drawing
void ui_fill(int x, int y, int w, int h, SDL_Color c);
void ui_rrect(int x, int y, int w, int h, int r, SDL_Color c);
void ui_rrect_outline(int x, int y, int w, int h, int r, int thick, SDL_Color c);
void ui_line(float x1, float y1, float x2, float y2, float thick, SDL_Color c);
void ui_check(int x, int y, int size, SDL_Color c);   // check mark in a size x size box
void ui_circle(float cx, float cy, float r, SDL_Color c);
void ui_arc(float cx, float cy, float rIn, float rOut, float deg0, float deg1, SDL_Color c);
int  ui_text(int x, int y, int size, SDL_Color c, int align, const char *fmt, ...);
int  ui_text_w(int size, const char *text);
void ui_button_glyph(int cx, int cy, const char *label);

// Standard screen pieces
void ui_background(void);
void ui_header(const char *title, const char *glyph);  // glyph: short text shown in the icon tile
void ui_footer(const char *const *hints);              // {"A","Start","B","Back",NULL}
void ui_selection(int x, int y, int w, int h, int r);   // Switch-style highlight border
void ui_dialog(const char *title, const char *body, const char *const *hints);

// Input extras
void     ui_stick(int which, float *x, float *y);   // 0 = left, 1 = right; range -1..1
bool     ui_tap(int *x, int *y);                    // a new touch started this frame
bool     ui_touching(int *x, int *y);               // finger currently on screen
bool     ui_held_for(uint32_t btn, double secs);    // button held continuously this long
uint32_t ui_repeat(void);                           // like ui_down, plus auto-repeat for d-pad

// Widgets
void ui_list_row(int x, int y, int w, int h, const char *left, const char *right, bool selected);
void ui_sidebar(const char *const *items, int count, int selected);   // System Settings-style
void ui_scrollbar(int x, int y, int h, int first, int visible, int total);
void ui_progress(int x, int y, int w, int h, float frac, SDL_Color fg);
void ui_toast(const char *msg);                                     // short message at the bottom

// Text helpers
#define UI_LINE 160
int  ui_wrap(const char *text, int size, int width, char (*lines)[UI_LINE], int maxLines);
void ui_size_str(uint64_t bytes, char *out, int n);

// Switch software keyboard. Returns false if cancelled.
bool ui_keyboard(const char *header, const char *initial, char *out, int outSize, bool multiline);

SDL_Color ui_rgba(int r, int g, int b, int a);
SDL_Color ui_mix(SDL_Color a, SDL_Color b, float t);
