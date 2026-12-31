// Reads what the game is showing (fight, menu, cinematic...) through the engine's own
// reflection. It only reads: nothing of the game is changed.
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <stdio.h>
#include <string.h>
#include <vitaGL.h>

#include "controls.h"
#include "ib2.h"
#include "utils/logger.h"

typedef struct { void **data; int num, max; } array;
typedef struct { uint16_t *data; int num, max; } fstring;
typedef struct { int index, number; } fname;
#define AT(o, off, type) (*(type *)((char *)(o) + (off)))
#define CLASS(o) AT(o, 0x34, void *) // same places as in the first game
#define NAME(o) AT(o, 0x2c, fname)

volatile int game_context, game_scene, game_icons, game_arrow;
static void (*p_tick)(void *, float);
static void (*p_tostring)(const fname *, fstring *);
static void *(*p_find)(void *strct, const uint16_t *name);
static void (*p_free)(void *);
static void (*p_fname)(fname *, const char *, int);
static array *objects;

// The engine has no DT_HASH table, which so_symbol wants: plain search.
void *engine_symbol(const char *name) {
    for (uint32_t i = 1; i < so_mod.num_dynsym; i++)
        if (so_mod.dynsym[i].st_value && !strcmp(so_mod.dynstr + so_mod.dynsym[i].st_name, name))
            return (void *)(so_mod.load_addr + so_mod.dynsym[i].st_value);
    return NULL;
}

static const char *name_of(void *o) {
    static char b[4][64];
    static int k;
    char *r = b[k = (k + 1) & 3];
    int i = 0;
    if (!o) return "-";
    fname nm = NAME(o);
    fstring s = {0};
    p_tostring(&nm, &s);
    for (; s.data && i < s.num && s.data[i] && i < 63; i++) r[i] = s.data[i] < 128 ? s.data[i] : '?';
    r[i] = 0;
    if (s.data) p_free(s.data);
    return r;
}

static void *field(void *o, const char *name, void **property) {
    static struct { void *cls; const char *name; void *prop; } c[64];
    if (!o) return NULL;
    void *cls = CLASS(o), *p = NULL;
    int i = 0;
    while (i < 64 && c[i].cls && !(c[i].cls == cls && c[i].name == name)) i++;
    if (i == 64) { memset(c, 0, sizeof(c)); i = 0; }
    if (c[i].cls) p = c[i].prop;
    else {
        uint16_t w[64];
        int n = 0;
        for (; name[n] && n < 63; n++) w[n] = name[n];
        w[n] = 0;
        p = p_find(cls, w);
        if (!p) l_warn("game: no variable %s in %s", name, name_of(cls));
        c[i].cls = cls; c[i].name = name; c[i].prop = p;
    }
    if (property) *property = p;
    return p ? (char *)o + AT(p, 0x54, int) : NULL; // UProperty::Offset
}
static void *geto(void *o, const char *n) { void **p = field(o, n, NULL); return p ? *p : NULL; }
static int getb(void *o, const char *n) {
    void *prop;
    unsigned *p = field(o, n, &prop);
    return p && (*p & AT(prop, 0x64, unsigned)); // UBoolProperty::BitMask
}

static fname f_pc;
static void *pc;
static int pc_at; // its place in the engine's object list
static void find_pc(void) {
    if (!f_pc.index) p_fname(&f_pc, "SwordPC", 1);
    pc = NULL;
    for (int i = 0; i < objects->num; i++) {
        void *o = objects->data[i];
        if (o && CLASS(o) && NAME(CLASS(o)).index == f_pc.index && strncmp(name_of(o), "Default__", 9)) { pc = o; pc_at = i; }
    }
}

// What a menu's class means for us; asked once per class.
enum { M_BANNER = 1, M_ICONS, M_LESSON, M_PAUSE, M_OPTIONS, M_REWARD, M_RESULTS, M_DEATH, M_MENU };
static int menu_kind(void *cls) {
    static struct { void *cls; int kind; } c[32];
    int i = 0;
    while (i < 32 && c[i].cls && c[i].cls != cls) i++;
    if (i == 32) { memset(c, 0, sizeof(c)); i = 0; }
    if (!c[i].cls) {
        const char *n = name_of(cls);
        c[i].kind = !strcmp(n, "SwordPlayerInfoPopupScene") ? M_ICONS : strstr(n, "InfoPopup") ? M_BANNER : !strcmp(n, "SwordTutorialPopup") ? M_LESSON : !strcmp(n, "SwordPauseMenuScene") ? M_PAUSE
                  : !strcmp(n, "SwordUserOptionsScene") ? M_OPTIONS : !strcmp(n, "SwordRewardsScene") ? M_REWARD
                  : !strcmp(n, "SwordBattleResultsScene") ? M_RESULTS : !strcmp(n, "SwordFinalDeathScene") ? M_DEATH : M_MENU;
        c[i].cls = cls;
        l_info("game: menu %s, kind %d", n, c[i].kind);
    }
    return c[i].kind;
}

// The set of touch zones in use says what is going on, by its name. bCinematicMode does not:
// in this game it stays on after some scenes, and off during those inside a fight.
static int zones_kind(void *in) { // CTX_NONE: nothing particular; -1: not known
    static int seen = -2, kind;
    int *current = field(in, "CurrentMobileGroup", NULL);
    array *groups = field(in, "MobileInputGroups", NULL);
    if (!current || !groups || *current < 0 || *current >= groups->num) return -1;
    if (*current != seen) {
        char n[40];
        int i = 0;
        const fstring *s = (const fstring *)((char *)groups->data + *current * 24); // GroupName, then AssociatedZones
        for (; s->data && i < s->num && s->data[i] && i < 39; i++) n[i] = s->data[i] < 128 ? s->data[i] : '?';
        n[i] = 0;
        seen = *current;
        kind = strstr(n, "Cinematic") ? CTX_CINE : strstr(n, "Clash") ? CTX_CLASH : strstr(n, "CastMagic") ? CTX_MAGIC : CTX_NONE;
        l_info("game: zones %d '%s'", seen, n);
    }
    return kind;
}
// The options and the achievements share one scene: the achievements are nothing but boxes.
static int real_options(void *scene) {
    static void *box, *told;
    array *items = field(geto(scene, "OptionList"), "Items", NULL);
    int others = 0, n = items ? items->num : 0;
    for (int i = 0; i < n; i++) {
        void *o = items->data[i];
        if (!o || CLASS(o) == box) continue;
        if (!box && !strcmp(name_of(CLASS(o)), "SwordOptionListBox")) box = CLASS(o);
        else others++;
    }
    if (n && told != scene) { told = scene; l_info("game: options list, %d rows, %d not boxes", n, others); }
    return others > 0;
}
// The arrow that speeds a scene up. It has its own life: it is also there over the hero's death.
static int arrow(void) {
    void *hud = geto(pc, "myHUD"), *zone = hud ? geto(hud, "FastForwardBttn") : NULL;
    return zone && !getb(zone, "bIsInvisible") && !getb(hud, "bFastForwardDisabled");
}
static int context(void) {
    static uint64_t scan;
    if (!pc || pc_at >= objects->num || objects->data[pc_at] != pc || !CLASS(pc) || NAME(CLASS(pc)).index != f_pc.index) {
        uint64_t t = sceKernelGetProcessTimeWide();
        pc = NULL;
        if (t - scan < 1000000) return CTX_NONE;
        scan = t;
        find_pc();
        if (!pc) return CTX_NONE;
    }
    void *in = geto(pc, "PlayerInput");
    array *stack = field(in, "MobileMenuStack", NULL);
    void *scene = NULL;
    int icons = 0, kind = 0, fighting = getb(pc, "bInBossFight"), zones = zones_kind(in);
    for (int i = 0; stack && i < stack->num && !kind; i++)
        if (stack->data[i] && CLASS(stack->data[i])) { // info banners sit in the stack but block nothing
            scene = stack->data[i];
            kind = menu_kind(CLASS(scene));
            if (kind == M_ICONS) icons = 1;
            if (kind == M_BANNER || kind == M_ICONS) kind = 0;
            // Once shown, this page may stay in the stack while the game goes on beneath it.
            if (kind == M_REWARD && getb(scene, "bDone")) kind = 0;
        }
    game_icons = icons;
    game_scene = kind == M_OPTIONS && real_options(scene) ? SCENE_OPTIONS : kind == M_PAUSE ? SCENE_PAUSE : kind == M_RESULTS ? SCENE_RESULTS : SCENE_OTHER;
    game_arrow = arrow();
    if (game_arrow && (kind == M_REWARD || kind == M_DEATH)) return CTX_CINE;
    // A lesson waits for the action it teaches (the potion, a parry): the buttons must stay alive.
    if (kind && kind != M_LESSON) return CTX_MENU;
    if (zones > CTX_NONE) return zones;
    if (zones < 0 && getb(pc, "bCinematicMode")) return CTX_CINE;
    return fighting ? CTX_FIGHT : CTX_EXPLORE;
}
// Smoothing of the scene's jagged edges, changed from the options screen. It is done by the
// console's chip, 4 samples per pixel. The game's own (FXAA) halves the frame rate on a real
// console (33 images per second against 60 in the same place, 57 with the chip's): kept off.
// lissage.txt keeps the choice: 0, 2 or 4 samples; 4 without it.
volatile int game_smooth = -1, game_smooth_wanted = -1;
void smoothing_apply(int samples) { // also before the engine starts (gfx.c)
    vglSetSceneMultisample(samples == 4 ? SCE_GXM_MULTISAMPLE_4X : samples == 2 ? SCE_GXM_MULTISAMPLE_2X : SCE_GXM_MULTISAMPLE_NONE);
    game_smooth = samples > 1;
    l_info("gfx: %d sample(s) per pixel in the scene", samples > 1 ? samples : 1);
}
static void smoothing(void) {
    static int looked;
    if (!looked) {
        looked = 1;
        int (*get)(const uint16_t *, int) = engine_symbol("_Z18IB2Settings_GetIntPKwi");
        int (*set)(const uint16_t *, void *) = engine_symbol("_Z16IB2Settings_ExecPKwR13FOutputDevice");
        void **log = engine_symbol("GLog");
        static const uint16_t key[] = { 'f', 'x', 'a', 'a', 0 }, off[] = { 'f', 'x', 'a', 'a', ' ', '0', 0 };
        if (!get || !set || !log || !*log) l_warn("game: its own smoothing of edges cannot be read");
        else if (get(key, 0) > 0) { set(off, *log); l_info("game: its own smoothing of edges switched off (now %d)", get(key, 0)); }
    }
    int w = game_smooth_wanted;
    if (w < 0) return;
    game_smooth_wanted = -1;
    smoothing_apply(w ? 4 : 0);
    SceUID f = sceIoOpen(DATA_PATH "lissage.txt", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (f >= 0) { sceIoWrite(f, w ? "4" : "0", 1); sceIoClose(f); }
}
void bench_bot(void) __attribute__((weak)); // bench only
// The next enemy is loaded a little at every picture while the player reads the results or walks, except
// what enemies share (BOSS_COMMON, BOSS_GROUP_...), loaded in one piece: 4 to 5 seconds without a
// picture. The same queue takes them too. It keeps the order, so they are ready before the enemy, and
// the engine empties it by itself where it cannot wait. Nobody uses the answer of this call.
static void *(*p_package)(void *outer, const uint16_t *name, unsigned long flags);
static void (*p_later)(const fstring *name, void (*done)(void *, void *), void *data, const void *guid, fname kind);
// Nothing refers to these packages before the enemy itself comes: a collection of unused objects in
// between (the character's screen asks for one) would throw them away. It waits for the queue to end.
static uint64_t (*p_garbage)(unsigned long long keep, unsigned full);
static array *queue; // the engine's own list of packages being loaded
static int holding, owed;
static unsigned long long owed_keep;
static unsigned owed_full;
static int still_loading(void) { return holding && (holding = queue->num > 0); }
static uint64_t garbage(unsigned long long keep, unsigned full) {
    if (!still_loading()) return p_garbage(keep, full);
    if (!owed) l_info("game: collection of unused objects put off");
    owed_full = owed ? owed_full | full : full;
    owed_keep = keep;
    owed = 1;
    return 0;
}
static void package_done(void *package, void *data) { l_info("game: %s ready", package ? name_of(package) : "nothing"); }
static void later(const uint16_t *name) {
    int n = 0;
    while (name[n]) n++;
    fstring s = { (uint16_t *)name, n + 1, n + 1 };
    holding = 1;
    p_later(&s, package_done, NULL, NULL, (fname){ 0, 0 });
}
static const uint16_t *base_of(const uint16_t *path) {
    const uint16_t *b = path;
    for (; path && *path; path++) if (*path == '\\' || *path == '/') b = path + 1;
    return b;
}
static int starts(const uint16_t *name, const char *with) { // capitals or not
    int i = 0;
    while (with[i] && name && (name[i] | 32) == (with[i] | 32)) i++;
    return !with[i];
}
static int starting, common; // inside StartLoading; its BOSS_COMMON still to put in the queue
static void queue_common(void) {
    static const char n[] = "BOSS_COMMON_SF";
    uint16_t w[sizeof(n)];
    for (unsigned i = 0; i < sizeof(n); i++) w[i] = n[i];
    if (common) { common = 0; later(w); }
}
static void *package(void *outer, const uint16_t *name, unsigned long flags) {
    const uint16_t *b = base_of(name);
    if (outer || flags || !(starts(b, "BOSS_COMMON") || starts(b, "BOSS_GROUP_"))) return p_package(outer, name, flags);
    if (starting && starts(b, "BOSS_COMMON_SF")) common = 1; // later: the engine empties the queue before it opens the enemy's file
    else later(name);
    return NULL;
}
// Which group an enemy needs: the engine finds it again each time, by comparing the thousands of names
// in these files (1 to 2 s, and the queue has to be emptied first). The files never change: here is
// the answer for the 74 enemies of the game, the same as the engine's own.
static const struct { const char *enemy, *group; } groups[] = {
    { "BOSS_10ft_2", "10ft_2S" }, { "BOSS_10ft_SnS_", "10ft_SnS" }, { "BOSS_10ft_S_Saydhi_", "10ft_St_F" }, { "BOSS_10ft_S_FelSiren_", "10ft_St_F" },
    { "BOSS_10ft_S_", "10ft_St" }, { "BOSS_15ft_", "15ft" }, { "BOSS_20ft_", "20ft" }, { "BOSS_6ft_2H_Sith_", "6ft_SnS" }, { "BOSS_6ft_2H_", "6ft_2H" },
    { "BOSS_6ft_SnS_", "6ft_SnS" },
};
static uint64_t (*p_start)(void *point, unsigned block);
static void *(*p_linker)(void *outer, const uint16_t *name, unsigned long flags, void *map, void *guid);
static uint64_t start(void *point, unsigned block) {
    starting++;
    uint64_t r = p_start(point, block);
    starting--;
    queue_common(); // not done yet only if no enemy was asked for
    return r;
}
static void *linker(void *outer, const uint16_t *name, unsigned long flags, void *map, void *guid) {
    if (!starting || name || !outer) return p_linker(outer, name, flags, map, guid);
    // Asked by the enemy's loading, for the names in one of these files: none.
    char n[64];
    uint16_t w[64];
    const char *path = name_of(outer), *b = path;
    for (; *path; path++) if (*path == '\\' || *path == '/') b = path + 1;
    int k = 0;
    do w[k] = b[k]; while (b[k++]);
    if (starts(w, "BOSS_COMMON") || starts(w, "BOSS_GROUP_")) return NULL;
    for (unsigned i = 0; i < sizeof(groups) / sizeof(*groups); i++) {
        if (!starts(w, groups[i].enemy)) continue;
        snprintf(n, sizeof(n), "BOSS_GROUP_%s_SF", groups[i].group);
        k = 0;
        do w[k] = n[k]; while (n[k++]);
        queue_common();
        later(w);
        return NULL;
    }
    if (starts(w, "BOSS_")) l_error("game: enemy %s without a known group", b);
    return p_linker(outer, name, flags, map, guid);
}

void watch_thread(void); // watch.c
void watch_init(void);
void *watch_of(void *engine);
static void tick(void *self, float dt) {
    static const char *const names[] = { "none", "fight", "clash", "explore", "cinematic", "menu", "magic" };
    static int n;
    watch_thread();
    p_tick(self, dt);
    if (owed && !still_loading()) { owed = 0; p_garbage(owed_keep, owed_full); }
    if (++n <= 60) return;
    int c = context();
    static int seen;
    if (seen != game_arrow) { seen = game_arrow; l_info("game: arrow %d, %s", seen, names[c]); }
    if (c != game_context) { game_context = c; l_info("game: %s", names[c]); }
    smoothing();
    if (bench_bot) bench_bot();
}

// The engine lays all its shadows in one picture, 2048x2048 by default, with at most 512x512 for a
// character. 1024x1024 holds four of them just as finely, for a quarter of the memory and of the
// work. ombres-2048.txt: the engine's own size, for comparisons.
int shadow_size = 2048;
static void smaller_shadow_map(void) {
    int *x = engine_symbol("GMaxPerObjectShadowDepthBufferSizeX"), *y = engine_symbol("GMaxPerObjectShadowDepthBufferSizeY");
    if (!x || !y || *x != 2048 || *y != 2048) { l_warn("game: shadow map limits not as expected, left alone"); return; }
    SceUID f = test_file(DATA_PATH "ombres-2048.txt");
    if (f >= 0) sceIoClose(f);
    else shadow_size = *x = *y = 1024;
    l_info("game: shadow map of %d", shadow_size);
}

// The touch points of the scene (the way on, treasures, locks). The game has the same icons in several
// sizes, each with the factor that brings it to about 128 units: 31 x 4 in the set for a screen of
// this height, 101 x 1.25 in the big one. The script gives that factor to the sprite (Scale3D), but
// the function that draws it forgets it: circles 4 times too small, to see and to touch.
static void (*p_point)(void *, void *, void *, int, int, int, int, int, int); // two vectors, passed as six words
static void point(void *self, void *controller, void *canvas, int a, int b, int c, int d, int e, int f) {
    float *size = field(self, "DrawScale", NULL), *factor = field(geto(self, "AnimatedSprite"), "Scale3D", NULL), was = size ? *size : 0;
    int fix = size && factor && *factor > 1 && *factor <= 8;
    if (fix) *size = was * *factor;
    p_point(self, controller, canvas, a, b, c, d, e, f);
    if (fix) *size = was;
}
// A virtual function: its address in the classes' tables is replaced, the code stays as it is.
int in_tables(void *from, void *to) {
    int n = 0;
    for (int s = 0; from && s < so_mod.n_data; s++)
        for (uintptr_t *p = (uintptr_t *)so_mod.data_base[s], *e = p + so_mod.data_size[s] / 4; p < e; p++)
            if (*p == (uintptr_t)from) { *p = (uintptr_t)to; n++; }
    return n;
}

void game_init(void) {
    smaller_shadow_map();
    p_tostring = engine_symbol("_ZNK5FName8ToStringER7FString");
    p_find = engine_symbol("_Z9FindFieldI9UPropertyEPT_P7UStructPKw");
    p_free = engine_symbol("_Z7appFreePv");
    p_fname = engine_symbol("_ZN5FNameC1EPKc9EFindName");
    objects = engine_symbol("_ZN7UObject11GObjObjectsE");
    p_tick = engine_symbol("_ZN19UGameViewportClient4TickEf");
    if (!p_tick || !p_tostring || !p_find || !p_free || !p_fname || !objects) { l_error("game: engine symbols missing, no buttons"); return; }
    extern const uint16_t *(*game_language)(void); // keymenu.c
    game_language = engine_symbol("_ZN7UObject11GetLanguageEv");
    p_point = engine_symbol("_ZN22ASwordMobileTouchActor19NativePostRenderForEP17APlayerControllerP7UCanvas7FVectorS4_");
    l_info("game: touch points drawn from %d place(s)", in_tables(p_point, point));
    watch_init();
    p_later = engine_symbol("_ZN7UObject16LoadPackageAsyncERK7FStringPFvPS_PvES4_PK5FGuid5FName");
    p_package = watch_of(engine_symbol("_ZN7UObject11LoadPackageEP8UPackagePKwm"));
    p_garbage = watch_of(engine_symbol("_ZN7UObject14CollectGarbageEyj"));
    queue = engine_symbol("_ZN7UObject17GObjAsyncPackagesE");
    p_start = watch_of(engine_symbol("_ZN20ASwordBossSpawnPoint12StartLoadingEj"));
    p_linker = watch_of(engine_symbol("_ZN7UObject16GetPackageLinkerEP8UPackagePKwmP11UPackageMapP5FGuid"));
    if (p_later && p_package && p_garbage && queue && p_start && p_linker)
        l_info("game: enemies loaded little by little, from %d, %d, %d and %d place(s)", in_tables(p_package, package), in_tables(p_garbage, garbage), in_tables(p_start, start), in_tables(p_linker, linker));
    else l_error("game: enemies' shared packages stay loaded in one piece");
    int n = in_tables(p_tick, tick);
    if (n) l_info("game: watched from %d place(s)", n);
    else l_error("game: UGameViewportClient::Tick found in no table, no buttons");
}
