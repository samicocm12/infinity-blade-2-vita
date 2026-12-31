// What the game is showing, for the buttons.
#pragma once
#include <psp2/touch.h>
enum { CTX_NONE, CTX_FIGHT, CTX_CLASH, CTX_EXPLORE, CTX_CINE, CTX_MENU, CTX_MAGIC };
enum { SCENE_OTHER, SCENE_PAUSE, SCENE_OPTIONS, SCENE_RESULTS };
extern volatile int game_context, game_scene; // written by the game thread (game.c)
extern volatile int game_smooth, game_smooth_wanted; // the game's smoothing of edges: now, and asked for (-1: nothing asked)
extern volatile int game_arrow; // the game's fast-forward arrow is on screen and works
extern volatile int game_icons; // the walking icons (potion, equipment) are on the screen
// What can be set, for the "Controls" menu (keymenu.c).
enum { B_TRIANGLE, B_CIRCLE, B_CROSS, B_SQUARE, B_UP, B_RIGHT, B_DOWN, B_LEFT, B_L, B_R, B_SELECT, B_START, B_LSTICK, B_RSTICK, N_BUTTONS };
enum { A_NONE, A_LEFT, A_RIGHT, A_UP, A_DOWN, A_UP_LEFT, A_UP_RIGHT, A_DOWN_LEFT, A_DOWN_RIGHT, A_DODGE_LEFT, A_DODGE_RIGHT,
       A_SHIELD, A_SUPER, A_MAGIC, A_INFO, A_PAUSE, A_SKIP, A_LOOK_LEFT, A_LOOK_RIGHT, A_LOOK_UP, A_LOOK_DOWN, A_STRIKES, A_CAMERA, A_POTION, A_GEAR, N_ACTIONS };
enum { SET_FIGHT, SET_WORLD, N_SETS }; // in a fight, or walking and watching
extern unsigned char ib2_keys[N_SETS][N_BUTTONS];
extern int ib2_buttons_on;
extern const unsigned ib2_masks[N_BUTTONS]; // of the console's buttons; 0 for a stick
int controls_allowed(int set, int button, int action);
void controls_defaults(void);
void controls_save(void);
int keymenu_touch(SceTouchData *d, int fresh); // 1 while the menu is open: nothing goes to the game
void keymenu_frame(void *fb);                  // on the display thread, before the picture is shown
void game_init(void);                         // once the engine is loaded, before it starts
void *engine_symbol(const char *name);
void controls_init(void);
void controls_fingers(SceTouchData *d);       // adds the buttons' fingers to the screen's
void controls_release(void);
