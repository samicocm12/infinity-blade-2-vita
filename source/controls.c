// Buttons and sticks, next to the touch screen. A button makes the same gesture
// a finger would make, on a finger added to the touch report: the game keeps
// deciding what is allowed, and real touches pass through unchanged.
// Taken from the first game's loader; the zones are at the same places in this one.
// What each button does is chosen in the game's options (keymenu.c), kept in ux0:data/ib2/controls.cfg.
#include "controls.h"

#include <math.h>
#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <stdio.h>
#include <string.h>

#include "utils/logger.h"

#include "ib2.h"

int ib2_buttons_on = 1;
// A finger goes from (x0,y0) to (x1,y1) in ms, then lifts, or stays while held.
typedef struct { int down, held, ms; uint64_t start; float x0, y0, x1, y1, x, y; uint8_t id; } finger;
static finger hold, act, cam;

static uint64_t now_us(void) { return sceKernelGetProcessTimeWide(); }
static void press(finger *f, float x0, float y0, float x1, float y1, int ms, int held) {
    static uint8_t id;
    id = (id + 1) & 127;
    *f = (finger){ .down = 1, .held = held, .ms = ms, .start = now_us(), .x0 = x0, .y0 = y0, .x1 = x1, .y1 = y1, .x = x0, .y = y0, .id = 128 + id };
}

// Gestures asked while one is still being played: the next ones wait.
static struct { float x0, y0, x1, y1; int ms; } queue[4];
static int n_queue;
static void ask(float x0, float y0, float x1, float y1, int ms) {
    if (n_queue == 4) return;
    queue[n_queue].x0 = x0; queue[n_queue].y0 = y0; queue[n_queue].x1 = x1; queue[n_queue].y1 = y1;
    queue[n_queue++].ms = ms;
}
static void touch_at(float x, float y) { ask(x, y, x, y, 50); }

// A strike across the middle, inside the game's centre zone; 0 = right, 90 = up.
static void strike(int degrees) {
    float a = degrees * 3.14159265f / 180, dx = 130 * cosf(a), dy = -130 * sinf(a);
    if (n_queue) return; // one ahead is enough: a blow must not land long after the button
    ask(480 - dx, 272 - dy, 480 + dx, 272 + dy, 70);
    l_info("button: strike %d", degrees);
}

// A flick of a stick strikes once, in the nearest of the game's 12 directions.
static int spent[2]; // 1: this tilt has already served; 2: it was drawing a spell, whose sign may cross the centre
static uint64_t moved[2]; // last time it was away from the centre
static void flick(int stick, float x, float y) {
    static const short dirs[12] = { 0, 40, 60, 90, 120, 140, 180, 220, 240, 270, 300, 320 };
    float m = sqrtf(x * x + y * y);
    if (m >= 0.35f) moved[stick] = now_us();
    else if (spent[stick] < 2 || now_us() - moved[stick] > 150000) spent[stick] = 0;
    if (m < 0.75f || spent[stick]) return;
    spent[stick] = 1;
    float a = atan2f(-y, x) * 180 / 3.14159265f, best = 999;
    int pick = 0;
    if (a < 0) a += 360;
    for (int i = 0; i < 12; i++) {
        float d = fabsf(a - dirs[i]);
        if (d > 180) d = 360 - d;
        if (d < best) { best = d; pick = dirs[i]; }
    }
    strike(pick);
}

// The right stick turns the view: here it follows the finger (seen on the console).
static void camera(float x, float y) {
    if (x * x + y * y < 0.03f) { cam.down = 0; return; }
    if (!cam.down) {
        press(&cam, 480 - x * 280, 272 - y * 120, 0, 0, 0, 1);
        return;
    }
    int first = cam.x == cam.x0 && cam.y == cam.y0; // clear of the game's tap distance at once
    cam.x += x * (first ? 24 : 14);
    cam.y += y * (first ? 24 : 10);
    if (cam.x < 130 || cam.x > 830 || cam.y < 70 || cam.y > 460) cam.down = 0;
}

// Spells: the stick is the pen. It stays on the screen while it crosses the
// middle, and lifts once the stick has rested there.
static void pen(float x, float y) {
    static uint64_t moved;
    int tilted = x * x + y * y > 0.09f;
    if (tilted) moved = now_us();
    if (!cam.down) {
        if (tilted) press(&cam, 480 + x * 200, 272 + y * 200, 0, 0, 0, 1);
        return;
    }
    if (now_us() - moved > 150000) { cam.down = 0; return; }
    cam.x += (480 + x * 200 - cam.x) * 0.5f;
    cam.y += (272 + y * 200 - cam.y) * 0.5f;
}

static unsigned owner;

// ---- which button does what: chosen in the "Controls" menu, kept in controls.cfg
unsigned char ib2_keys[N_SETS][N_BUTTONS];
static const unsigned char defaults[N_SETS][N_BUTTONS] = {
    { [B_TRIANGLE] = A_UP, [B_CIRCLE] = A_RIGHT, [B_CROSS] = A_DOWN, [B_SQUARE] = A_LEFT, [B_RIGHT] = A_MAGIC, [B_DOWN] = A_SHIELD,
      [B_LEFT] = A_SUPER, [B_L] = A_DODGE_LEFT, [B_R] = A_DODGE_RIGHT, [B_SELECT] = A_INFO, [B_START] = A_PAUSE,
      [B_LSTICK] = A_STRIKES, [B_RSTICK] = A_STRIKES },
    { [B_CIRCLE] = A_SKIP, [B_L] = A_SKIP, [B_R] = A_SKIP, [B_SQUARE] = A_POTION, [B_TRIANGLE] = A_GEAR, [B_SELECT] = A_INFO, [B_START] = A_PAUSE, [B_RSTICK] = A_CAMERA },
};
const unsigned ib2_masks[N_BUTTONS] = { SCE_CTRL_TRIANGLE, SCE_CTRL_CIRCLE, SCE_CTRL_CROSS, SCE_CTRL_SQUARE, SCE_CTRL_UP, SCE_CTRL_RIGHT,
    SCE_CTRL_DOWN, SCE_CTRL_LEFT, SCE_CTRL_L1 | SCE_CTRL_L2, SCE_CTRL_R1 | SCE_CTRL_R2, SCE_CTRL_SELECT, SCE_CTRL_START };
static const char *const set_names[N_SETS] = { "fight", "world" };
static const char *const button_names[N_BUTTONS] = { "triangle", "circle", "cross", "square", "up", "right", "down", "left", "l", "r", "select", "start", "lstick", "rstick" };
static const char *const action_names[N_ACTIONS] = { "none", "left", "right", "up", "down", "up_left", "up_right", "down_left", "down_right", "dodge_left",
    "dodge_right", "shield", "super", "magic", "info", "pause", "skip", "look_left", "look_right", "look_up", "look_down", "strikes", "camera", "potion", "gear" };

int controls_allowed(int set, int button, int a) {
    if (a == A_NONE) return 1;
    if (button >= B_LSTICK) return a == (set == SET_FIGHT ? A_STRIKES : A_CAMERA);
    return set == SET_FIGHT ? a <= A_PAUSE : (a >= A_INFO && a <= A_LOOK_DOWN) || a == A_POTION || a == A_GEAR;
}
void controls_defaults(void) { memcpy(ib2_keys, defaults, sizeof(ib2_keys)); }
void controls_save(void) {
    char b[1024];
    int n = snprintf(b, sizeof(b), "buttons %d\n", ib2_buttons_on);
    for (int s = 0; s < N_SETS; s++)
        for (int i = 0; i < N_BUTTONS; i++) n += snprintf(b + n, sizeof(b) - n, "%s %s %s\n", set_names[s], button_names[i], action_names[ib2_keys[s][i]]);
    // Written aside, then put in place: a cut in the middle must not lose the choices.
    SceUID f = sceIoOpen(DATA_PATH "controls.new", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    int ok = f >= 0 && sceIoWrite(f, b, n) == n;
    if (f >= 0) sceIoClose(f);
    if (ok) { sceIoRemove(DATA_PATH "controls.cfg"); ok = sceIoRename(DATA_PATH "controls.new", DATA_PATH "controls.cfg") >= 0; }
    l_info("button: choices %s", ok ? "saved" : "NOT saved");
}
static int find(const char *const *names, int n, const char *s) {
    for (int i = 0; i < n; i++) if (!strcmp(names[i], s)) return i;
    return -1;
}
static void load(void) {
    char b[1024];
    controls_defaults();
    SceUID f = sceIoOpen(DATA_PATH "controls.cfg", SCE_O_RDONLY, 0);
    if (f < 0) f = sceIoOpen(DATA_PATH "controls.new", SCE_O_RDONLY, 0);
    if (f < 0) return;
    int n = sceIoRead(f, b, sizeof(b) - 1), read = 0;
    sceIoClose(f);
    b[n > 0 ? n : 0] = 0;
    for (char *l = b; l && *l; l = strchr(l, '\n'), l = l ? l + 1 : NULL) {
        char s[16], k[16], a[16];
        int yes;
        if (sscanf(l, "buttons %d", &yes) == 1) { ib2_buttons_on = yes != 0; continue; }
        if (sscanf(l, "%15s %15s %15s", s, k, a) != 3) continue;
        int si = find(set_names, N_SETS, s), ki = find(button_names, N_BUTTONS, k), ai = find(action_names, N_ACTIONS, a);
        if (si >= 0 && ki >= 0 && ai >= 0 && controls_allowed(si, ki, ai)) { ib2_keys[si][ki] = ai; read++; }
    }
    l_info("button: %d choices read", read);
}

static void held_zone(unsigned by, float x, float y, const char *what) {
    if (hold.down) return;
    owner = by;
    press(&hold, x, y, x, y, 0, 1);
    l_info("button: %s", what);
}

// The buttons that do an action now, among "b".
static unsigned doing(unsigned b, int set, int action) {
    unsigned m = 0;
    for (int i = 0; i < B_LSTICK; i++) if (ib2_keys[set][i] == action) m |= b & ib2_masks[i];
    return m;
}

static void fight_action(int action, unsigned by) {
    switch (action) {
        case A_LEFT: strike(180); break;
        case A_RIGHT: strike(0); break;
        case A_UP: strike(90); break;
        case A_DOWN: strike(270); break;
        case A_UP_LEFT: strike(140); break;
        case A_UP_RIGHT: strike(40); break;
        case A_DOWN_LEFT: strike(220); break;
        case A_DOWN_RIGHT: strike(320); break;
        case A_DODGE_LEFT: held_zone(by, 60, 510, "dodge left"); break;
        case A_DODGE_RIGHT: held_zone(by, 900, 510, "dodge right"); break;
        case A_SHIELD: held_zone(by, 480, 510, "shield"); break;
        case A_SUPER: touch_at(60, 80); l_info("button: super"); break;
        case A_MAGIC: touch_at(900, 80); l_info("button: magic"); break;
        case A_INFO: touch_at(912, 505); l_info("button: enemy"); break;
        case A_PAUSE: touch_at(480, 20); l_info("button: pause"); break;
    }
}

// The potion and equipment icons only show for a few seconds after a touch: when they are
// away, the first touch brings them back and the second one, a moment later, is the real one.
static float icon_x;
static uint64_t icon_asked, icon_seen;
static void icon(float x) {
    touch_at(x, 518);
    if (!game_icons) { icon_x = x; icon_asked = now_us(); }
}
static void icon_again(void) {
    uint64_t t = now_us();
    if (!game_icons) icon_seen = t;
    if (!icon_x) return;
    if (t - icon_asked > 2500000) icon_x = 0;
    else if (t - icon_seen > 400000) { touch_at(icon_x, 518); icon_x = 0; l_info("button: icon back, touched"); }
}

static unsigned old_buttons;
static void poll(void) {
    static int last;
    SceCtrlData c;
    if (sceCtrlPeekBufferPositiveExt2(0, &c, 1) < 1) { hold.down = act.down = cam.down = n_queue = 0; return; }
    unsigned b = c.buttons, hit = b & ~old_buttons;
    old_buttons = b;
    int ctx = game_context;
    // Fast-forward goes on from scene to scene while its button is held, but a button still down from a fight does not start it.
    static unsigned skip;
    if (ctx == CTX_EXPLORE || ctx == CTX_CINE || ctx == CTX_MENU) skip = (skip | doing(hit, SET_WORLD, A_SKIP) | (ctx == CTX_CINE ? doing(hit, SET_WORLD, A_PAUSE) : 0)) & b;
    else skip = 0;
    if (movie_playing()) { // a movie is skipped by a tap, as with a finger
        hold.down = cam.down = 0;
        if (doing(hit, SET_WORLD, A_SKIP) | doing(hit, SET_WORLD, A_PAUSE)) touch_at(480, 272);
        ctx = last = -1;
    }
    if (ctx != last) { // never leave a finger behind
        if (!(last == CTX_FIGHT && ctx == CTX_CLASH)) act.down = 0;
        hold.down = cam.down = n_queue = 0;
        icon_x = 0;
        spent[0] = spent[1] = last == CTX_MAGIC ? 2 : 1;
        moved[0] = moved[1] = now_us();
        last = ctx;
        old_buttons &= ~hit; // pressed in this very frame: counts in the next one
        return;
    }
    if (hold.down && !(b & owner)) hold.down = 0;
    float lx = (c.lx - 128) / 128.f, ly = (c.ly - 128) / 128.f, rx = (c.rx - 128) / 128.f, ry = (c.ry - 128) / 128.f;

    if (ctx == CTX_FIGHT) {
        for (int i = 0; i < B_LSTICK; i++)
            if (hit & ib2_masks[i]) fight_action(ib2_keys[SET_FIGHT][i], ib2_masks[i]);
        if (ib2_keys[SET_FIGHT][B_LSTICK] == A_STRIKES) flick(0, lx, ly);
        if (ib2_keys[SET_FIGHT][B_RSTICK] == A_STRIKES) flick(1, rx, ry);
    } else if (ctx == CTX_MAGIC) { // both sticks draw, whatever was chosen
        if (lx * lx + ly * ly > rx * rx + ry * ry) pen(lx, ly); else pen(rx, ry);
        if (doing(hit, SET_FIGHT, A_MAGIC)) touch_at(900, 80); // the icon again: give up the spell
    } else if (ctx == CTX_CLASH) { // one press, one tap
        unsigned strikes = 0, any = 0;
        for (int a = A_LEFT; a <= A_DOWN_RIGHT; a++) { strikes |= doing(hit, SET_FIGHT, a); any |= doing(~0u, SET_FIGHT, a); }
        if (!any) strikes = hit & (SCE_CTRL_SQUARE | SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE | SCE_CTRL_CROSS);
        for (int i = 0; i < B_LSTICK; i++) if (strikes & ib2_masks[i]) ask(480, 270, 480, 270, 20);
    } else if (ctx == CTX_EXPLORE || ctx == CTX_CINE) {
        float x = 0, y = 0;
        if (ib2_keys[SET_WORLD][B_RSTICK] == A_CAMERA) { x = rx; y = ry; }
        if (ib2_keys[SET_WORLD][B_LSTICK] == A_CAMERA && lx * lx + ly * ly > x * x + y * y) { x = lx; y = ly; }
        if (doing(b, SET_WORLD, A_LOOK_LEFT)) x = -0.7f;
        if (doing(b, SET_WORLD, A_LOOK_RIGHT)) x = 0.7f;
        if (doing(b, SET_WORLD, A_LOOK_UP)) y = -0.7f;
        if (doing(b, SET_WORLD, A_LOOK_DOWN)) y = 0.7f;
        camera(x, y);
        unsigned pause = doing(hit, SET_WORLD, A_PAUSE);
        if (!game_arrow) hold.down = 0;
        else if (ctx == CTX_CINE && skip) held_zone(skip, 932, 518, "skip");
        if (ctx == CTX_EXPLORE) { // the game's own icons, along the edges
            if (pause) { touch_at(480, 20); l_info("button: pause"); }
            if (doing(hit, SET_WORLD, A_POTION)) { icon(58); l_info("button: potion"); }
            if (doing(hit, SET_WORLD, A_GEAR)) { icon(478); l_info("button: gear"); }
            icon_again();
            if (doing(hit, SET_WORLD, A_INFO)) { touch_at(900, 518); l_info("button: info"); }
        }
    } else if (ctx == CTX_MENU && game_scene == SCENE_PAUSE && (doing(hit, SET_WORLD, A_PAUSE) | doing(hit, SET_FIGHT, A_PAUSE))) {
        touch_at(480, 210); // the same icon, lower while the menu is open
        l_info("button: leave the pause");
    } else if (ctx == CTX_MENU && game_scene == SCENE_RESULTS && (hit & SCE_CTRL_CROSS || doing(hit, SET_WORLD, A_SKIP) || doing(hit, SET_WORLD, A_PAUSE))) {
        touch_at(240, 215); // ends the count, then the game's "continue" is there
        l_info("button: results");
    }
    // The moving finger, then the next gesture once it has been up for one turn.
    if (act.down) {
        int t = (int)((now_us() - act.start) / 1000);
        float k = t >= act.ms ? 1 : (float)t / act.ms;
        if (act.x == act.x1 && act.y == act.y1 && t >= act.ms) act.down = 0;
        else { act.x = act.x0 + (act.x1 - act.x0) * k; act.y = act.y0 + (act.y1 - act.y0) * k; }
    } else if (n_queue) {
        press(&act, queue[0].x0, queue[0].y0, queue[0].x1, queue[0].y1, queue[0].ms, 0);
        memmove(queue, queue + 1, sizeof(queue) - sizeof(queue[0]));
        n_queue--;
    }
}

static void add(SceTouchData *d, const finger *f) {
    if (!f->down || d->reportNum >= 5) return; // the engine follows five fingers
    SceTouchReport *p = &d->report[d->reportNum++];
    memset(p, 0, sizeof(*p));
    p->id = f->id;
    p->force = 128;
    p->x = (int)(f->x * 2);
    p->y = (int)(f->y * 2);
}

void controls_release(void) { hold.down = act.down = cam.down = n_queue = 0; }

void controls_fingers(SceTouchData *d) {
    static int was_open;
    if (ib2_buttons_on && !was_open) {
        poll();
        add(d, &hold);
        add(d, &act);
        add(d, &cam);
    }
    int open = keymenu_touch(d, 1);
    if (open || was_open) { // the press that leaves the menu is not one for the game
        SceCtrlData c;
        controls_release();
        if (sceCtrlPeekBufferPositiveExt2(0, &c, 1) >= 1) old_buttons = c.buttons;
    }
    was_open = open;
}

void controls_init(void) {
    sceCtrlSetSamplingModeExt(SCE_CTRL_MODE_ANALOG_WIDE); // the mode of the Ext2 reading above: with the plain one, the sticks stay at the centre on a console
    load();
    l_info("button: buttons and sticks %s", ib2_buttons_on ? "on" : "off");
}
