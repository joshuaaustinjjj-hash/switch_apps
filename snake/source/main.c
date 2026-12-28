// Snake for Nintendo Switch, with a Switch-style interface.
// Controls: D-pad / left stick = steer, A = play, - = pause, + = exit

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include "ui.h"

#define COLS 34
#define ROWS 22
#define CELL 24
#define BOARD_X 40
#define BOARD_Y 104
#define MAX_LEN (COLS * ROWS)

#define START_DELAY 8     // frames per move at 60 fps
#define MIN_DELAY   3

#ifdef __SWITCH__
#define SAVE_DIR  "sdmc:/switch/snake"
#define SAVE_FILE "sdmc:/switch/snake/highscore.txt"
#else
#define SAVE_DIR  "snake-data"
#define SAVE_FILE "snake-data/highscore.txt"
#endif

typedef struct { int x, y; } Point;
typedef enum { DIR_UP, DIR_DOWN, DIR_LEFT, DIR_RIGHT } Dir;
typedef enum { ST_TITLE, ST_PLAYING, ST_PAUSED, ST_OVER } State;

static Point body[MAX_LEN];       // ring buffer; body[head] is the head
static int   head, length, grow;
static bool  occupied[COLS][ROWS];
static Point food;
static Dir   dir, queue[2];
static int   queued;
static int   score, best, moveDelay, frameCount, level = 1;
static bool  newBest;
static State state = ST_TITLE;

// ---------------------------------------------------------------- save
static void loadBest(void) {
    FILE *f = fopen(SAVE_FILE, "r");
    if (f) { if (fscanf(f, "%d", &best) != 1) best = 0; fclose(f); }
}

static void saveBest(void) {
    mkdir(SAVE_DIR, 0777);
    FILE *f = fopen(SAVE_FILE, "w");
    if (f) { fprintf(f, "%d\n", best); fclose(f); }
}

// ---------------------------------------------------------------- game logic
static void placeFood(void) {
    if (length >= MAX_LEN) return;
    do { food.x = rand() % COLS; food.y = rand() % ROWS; } while (occupied[food.x][food.y]);
}

static void resetSnake(void) {
    memset(occupied, 0, sizeof occupied);
    length = 4; grow = 0; queued = 0; dir = DIR_RIGHT;
    for (int i = 0; i < length; i++) {
        body[i].x = COLS / 2 - (length - 1) + i;
        body[i].y = ROWS / 2;
        occupied[body[i].x][body[i].y] = true;
    }
    head = length - 1;
    placeFood();
}

static void newGame(void) {
    resetSnake();
    score = 0; level = 1; newBest = false;
    moveDelay = START_DELAY; frameCount = 0;
    state = ST_PLAYING;
}

static bool opposite(Dir a, Dir b) {
    return (a == DIR_UP && b == DIR_DOWN) || (a == DIR_DOWN && b == DIR_UP) ||
           (a == DIR_LEFT && b == DIR_RIGHT) || (a == DIR_RIGHT && b == DIR_LEFT);
}

static void queueTurn(Dir d) {
    Dir last = queued ? queue[queued - 1] : dir;
    if (queued < 2 && d != last && !opposite(d, last)) queue[queued++] = d;
}

static void gameOver(void) {
    state = ST_OVER;
    if (score > best) { best = score; newBest = true; saveBest(); }
}

static void step(void) {
    if (queued) { dir = queue[0]; queue[0] = queue[1]; queued--; }
    Point h = body[head];
    if (dir == DIR_UP) h.y--;
    if (dir == DIR_DOWN) h.y++;
    if (dir == DIR_LEFT) h.x--;
    if (dir == DIR_RIGHT) h.x++;

    if (h.x < 0 || h.x >= COLS || h.y < 0 || h.y >= ROWS) { gameOver(); return; }

    bool eating = h.x == food.x && h.y == food.y;
    if (eating) grow += 3;

    int tail = (head - length + 1 + MAX_LEN) % MAX_LEN;
    if (grow > 0) { grow--; length++; }
    else occupied[body[tail].x][body[tail].y] = false;

    if (occupied[h.x][h.y]) { gameOver(); return; }

    head = (head + 1) % MAX_LEN;
    body[head] = h;
    occupied[h.x][h.y] = true;

    if (eating) {
        score += 10;
        if ((score / 10) % 5 == 0 && moveDelay > MIN_DELAY) { moveDelay--; level++; }
        placeFood();
    }
}

// ---------------------------------------------------------------- drawing
static SDL_Color snakeColor(void) {
    return T.dark ? ui_rgba(70, 225, 120, 255) : ui_rgba(40, 170, 85, 255);
}

static void drawAppIcon(void) {
    SDL_Color c = T.accentText;
    ui_rrect(36, 50, 10, 10, 3, c);
    ui_rrect(47, 50, 10, 10, 3, c);
    ui_rrect(47, 39, 10, 10, 3, c);
    ui_rrect(58, 39, 12, 12, 4, c);
    ui_circle(42, 33, 4.5f, ui_rgba(230, 60, 60, 255));
}

static void drawBoard(void) {
    ui_rrect(BOARD_X - 8, BOARD_Y - 8, COLS * CELL + 16, ROWS * CELL + 16, 14, T.panel);
    SDL_Color alt = ui_mix(T.panel, T.dark ? T.panel2 : T.bg, 0.45f);
    for (int y = 0; y < ROWS; y++)
        for (int x = 0; x < COLS; x++)
            if ((x + y) & 1) ui_fill(BOARD_X + x * CELL, BOARD_Y + y * CELL, CELL, CELL, alt);

    // food: apple with a leaf
    int fx = BOARD_X + food.x * CELL + CELL / 2, fy = BOARD_Y + food.y * CELL + CELL / 2;
    ui_circle((float)fx, (float)fy + 1, 9, ui_rgba(232, 64, 64, 255));
    ui_circle((float)fx + 4, (float)fy - 8, 3.5f, ui_rgba(60, 180, 80, 255));

    // snake: head bright, fading towards the tail
    SDL_Color sc = snakeColor();
    SDL_Color tailC = ui_mix(sc, T.panel, 0.45f);
    for (int i = length - 1; i >= 0; i--) {
        Point p = body[(head - i + MAX_LEN) % MAX_LEN];
        float t = length > 1 ? (float)i / (length - 1) : 0;
        SDL_Color c = i == 0 ? sc : ui_mix(sc, tailC, t);
        int inset = i == 0 ? 1 : 2;
        ui_rrect(BOARD_X + p.x * CELL + inset, BOARD_Y + p.y * CELL + inset,
                 CELL - inset * 2, CELL - inset * 2, i == 0 ? 7 : 6, c);
    }

    // eyes, looking the way the snake is moving
    Point h = body[head];
    float cx = BOARD_X + h.x * CELL + CELL / 2.0f, cy = BOARD_Y + h.y * CELL + CELL / 2.0f;
    float ex = 0, ey = 0, px = 0, py = 0;
    if (dir == DIR_RIGHT) { ex = 4; px = 0; py = 5; }
    if (dir == DIR_LEFT)  { ex = -4; px = 0; py = 5; }
    if (dir == DIR_UP)    { ey = -4; px = 5; py = 0; }
    if (dir == DIR_DOWN)  { ey = 4; px = 5; py = 0; }
    SDL_Color white = ui_rgba(255, 255, 255, 255), black = ui_rgba(20, 20, 20, 255);
    for (int s = -1; s <= 1; s += 2) {
        ui_circle(cx + ex + px * s, cy + ey + py * s, 3.6f, white);
        ui_circle(cx + ex * 1.3f + px * s, cy + ey * 1.3f + py * s, 1.8f, black);
    }
}

static void statCard(int x, int y, int w, const char *label, const char *value, SDL_Color vc) {
    ui_rrect(x, y, w, 96, 10, T.panel);
    ui_text(x + 22, y + 16, 21, T.subtext, ALIGN_LEFT, "%s", label);
    ui_text(x + 22, y + 42, 40, vc, ALIGN_LEFT, "%s", value);
}

static void drawSide(void) {
    const int x = 892, w = 348;
    char buf[32];
    snprintf(buf, sizeof buf, "%d", score);
    statCard(x, BOARD_Y - 8, w, "Score", buf, T.text);
    snprintf(buf, sizeof buf, "%d", best);
    statCard(x, BOARD_Y + 104, w, "Best", buf, newBest ? T.accent : T.text);
    snprintf(buf, sizeof buf, "%d", length);
    statCard(x, BOARD_Y + 216, (w - 16) / 2, "Length", buf, T.text);
    snprintf(buf, sizeof buf, "%d", level);
    statCard(x + (w - 16) / 2 + 16, BOARD_Y + 216, (w - 16) / 2, "Speed", buf, T.text);

    // controls
    int y = BOARD_Y + 328;
    ui_rrect(x, y, w, 204, 10, T.panel);
    ui_text(x + 22, y + 16, 21, T.subtext, ALIGN_LEFT, "Controls");
    // D-pad mini icon
    int dx = x + 36, dy = y + 74;
    ui_rrect(dx - 5, dy - 15, 10, 30, 3, T.text);
    ui_rrect(dx - 15, dy - 5, 30, 10, 3, T.text);
    ui_text(x + 66, y + 61, 22, T.text, ALIGN_LEFT, "Steer (or left stick)");
    ui_button_glyph(x + 36, y + 120, "-");
    ui_text(x + 66, y + 107, 22, T.text, ALIGN_LEFT, "Pause");
    ui_button_glyph(x + 36, y + 166, "+");
    ui_text(x + 66, y + 153, 22, T.text, ALIGN_LEFT, "Exit");
}

static void render(void) {
    ui_header("Snake", "");
    drawAppIcon();
    drawBoard();
    drawSide();

    static const char *const playHints[] = { "-", "Pause", "+", "Exit", NULL };
    static const char *const menuHints[] = { "A", "Play", "+", "Exit", NULL };
    ui_footer(state == ST_PLAYING ? playHints : menuHints);

    static const char *const titleBtns[] = { "A", "Play", "+", "Exit", NULL };
    static const char *const pauseBtns[] = { "A", "Resume", "+", "Exit", NULL };
    static const char *const overBtns[]  = { "A", "Play again", "+", "Exit", NULL };
    char body[96];
    switch (state) {
        case ST_TITLE:
            ui_dialog("Snake", "Eat the apples to grow longer.\nDon't hit the walls or yourself!", titleBtns);
            break;
        case ST_PAUSED:
            ui_dialog("Paused", "Take a break.", pauseBtns);
            break;
        case ST_OVER:
            snprintf(body, sizeof body, "Score: %d\n%s", score, newBest ? "New best score!" : "");
            ui_dialog("Game Over", body, overBtns);
            break;
        default:
            break;
    }
    ui_present();
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    if (!ui_init("Snake")) return 1;
    srand((unsigned)time(NULL));
    loadBest();
    resetSnake();

    while (ui_frame()) {
        uint32_t down = ui_down();
        if (down & BTN_PLUS) break;

        switch (state) {
            case ST_TITLE:
            case ST_OVER:
                if (down & BTN_A) newGame();
                break;
            case ST_PAUSED:
                if (down & (BTN_A | BTN_MINUS)) state = ST_PLAYING;
                break;
            case ST_PLAYING:
                if (down & BTN_UP)    queueTurn(DIR_UP);
                if (down & BTN_DOWN)  queueTurn(DIR_DOWN);
                if (down & BTN_LEFT)  queueTurn(DIR_LEFT);
                if (down & BTN_RIGHT) queueTurn(DIR_RIGHT);
                if (down & BTN_MINUS) { state = ST_PAUSED; break; }
                if (++frameCount >= moveDelay) { frameCount = 0; step(); }
                break;
        }
        render();
    }
    ui_quit();
    return 0;
}
