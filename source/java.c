// Java side: com.epicgames.EpicCitadel.UE3JavaApp, as far as the engine calls it.
// Each answer is what the real class gives (read from classes.dex), for a device
// without network. What is not done yet says so in the log.
#include <falso_jni/FalsoJNI.h>
#include <falso_jni/FalsoJNI_Impl.h>
#include <falso_jni/FalsoJNI_Logger.h>
#include <psp2/io/fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ib2.h"
#include "utils/logger.h"

volatile int java_surface_ready, java_quit;

// ---- native methods the engine registers
static JNINativeMethod natives[64];
static int n_natives;
static jint register_natives(JNIEnv *env, jclass c, const JNINativeMethod *m, jint n) {
    for (int i = 0; i < n && n_natives < 64; i++) natives[n_natives++] = m[i];
    l_info("[java] %d native methods registered", n);
    return JNI_OK;
}
void *java_native(const char *name) {
    for (int i = 0; i < n_natives; i++) if (!strcmp(natives[i].name, name)) return natives[i].fnPtr;
    l_error("[java] the engine did not register %s", name);
    return NULL;
}
void java_init(void) {
    jni_init();
    ((struct JNINativeInterface *)jni)->RegisterNatives = register_natives;
}

static const char *utf(jstring s) { return s ? jni->GetStringUTFChars(&jni, s, NULL) : ""; }
static jstring str(const char *s) { return jni->NewStringUTF(&jni, s); }

// X(return type, id, name): every method JNI_OnLoad looks up, plus two others
enum { M_NONE, M_FD_INIT, M_PACKAGE_PATH,
    M_initEGL, M_makeCurrent, M_swapBuffers, M_unMakeCurrent, M_hasValue, M_getValue, M_setValue,
    M_Perf, M_ResScale, M_Refresh, M_Depth, M_Model, M_InApk, M_MainExp, M_PatchExp, M_CmdLine, M_Assets, M_Network,
    M_StartVideo, M_StopVideo, M_VideoPlaying, M_VideoText, M_PlaySong, M_StopSong, M_UpdateSong, M_MusicVolume,
    M_LoadSound, M_PlaySound, M_StopSound, M_SoundVolume, M_UnloadSound,
    M_HideSplash, M_HideReloader, M_ShutDown, M_ShowKeyboard, M_HideKeyboard, M_UserInput, M_WebPage, M_Settings,
    M_SurfaceScale, M_FixedScale, M_RateCap, M_PerfHints, M_LowFpsAsk, M_LowFpsRestart, M_RestartNote, M_DevLog, M_Language,
    M_ModStatus, M_ModsRestart, M_ImportMod, M_RemoveMods, M_ImportSave, M_ExportSave, M_Http,
    M_ApInit, M_ApStart, M_ApEnd, M_ApEvent, M_ApParam, M_ApArray, M_ApEngine };

NameToMethodID nameToMethodId[] = {
    { M_FD_INIT, "java/io/FileDescriptor/<init>", METHOD_TYPE_OBJECT },
    { M_PACKAGE_PATH, "getPackageCodePath", METHOD_TYPE_OBJECT },
    { M_initEGL, "JavaCallback_initEGL", METHOD_TYPE_BOOLEAN },
    { M_makeCurrent, "JavaCallback_makeCurrent", METHOD_TYPE_BOOLEAN },
    { M_swapBuffers, "JavaCallback_swapBuffers", METHOD_TYPE_BOOLEAN },
    { M_unMakeCurrent, "JavaCallback_unMakeCurrent", METHOD_TYPE_BOOLEAN },
    { M_hasValue, "JavaCallback_hasAppLocalValue", METHOD_TYPE_BOOLEAN },
    { M_getValue, "JavaCallback_getAppLocalValue", METHOD_TYPE_OBJECT },
    { M_setValue, "JavaCallback_setAppLocalValue", METHOD_TYPE_VOID },
    { M_Perf, "JavaCallback_GetPerformanceLevel", METHOD_TYPE_INT },
    { M_ResScale, "JavaCallback_GetResolutionScale", METHOD_TYPE_FLOAT },
    { M_Refresh, "JavaCallback_GetRefreshRate", METHOD_TYPE_FLOAT },
    { M_Depth, "JavaCallback_GetDepthSize", METHOD_TYPE_INT },
    { M_Model, "JavaCallback_GetDeviceModel", METHOD_TYPE_OBJECT },
    { M_InApk, "JavaCallback_IsExpansionInAPK", METHOD_TYPE_BOOLEAN },
    { M_MainExp, "JavaCallback_GetMainAPKExpansionName", METHOD_TYPE_OBJECT },
    { M_PatchExp, "JavaCallback_GetPatchAPKExpansionName", METHOD_TYPE_OBJECT },
    { M_CmdLine, "JavaCallback_GetAppCommandLine", METHOD_TYPE_OBJECT },
    { M_Assets, "JavaCallback_GetAssetManager", METHOD_TYPE_OBJECT },
    { M_Network, "JavaCallback_HasNetworkConnection", METHOD_TYPE_BOOLEAN },
    { M_StartVideo, "JavaCallback_StartVideo", METHOD_TYPE_VOID },
    { M_StopVideo, "JavaCallback_StopVideo", METHOD_TYPE_VOID },
    { M_VideoPlaying, "JavaCallback_IsVideoPlaying", METHOD_TYPE_BOOLEAN },
    { M_VideoText, "JavaCallback_VideoAddTextOverlay", METHOD_TYPE_VOID },
    { M_PlaySong, "JavaCallback_PlaySong", METHOD_TYPE_VOID },
    { M_StopSong, "JavaCallback_StopSong", METHOD_TYPE_VOID },
    { M_UpdateSong, "JavaCallback_UpdateSongPlayer", METHOD_TYPE_VOID },
    { M_MusicVolume, "JavaCallback_SetMusicVolume", METHOD_TYPE_VOID },
    { M_LoadSound, "JavaCallback_LoadSoundFile", METHOD_TYPE_INT },
    { M_PlaySound, "JavaCallback_PlaySound", METHOD_TYPE_INT },
    { M_StopSound, "JavaCallback_StopSound", METHOD_TYPE_VOID },
    { M_SoundVolume, "JavaCallback_SetVolume", METHOD_TYPE_VOID },
    { M_UnloadSound, "JavaCallback_UnloadSoundID", METHOD_TYPE_VOID },
    { M_HideSplash, "JavaCallback_HideSplash", METHOD_TYPE_VOID },
    { M_HideReloader, "JavaCallback_HideReloader", METHOD_TYPE_VOID },
    { M_ShutDown, "JavaCallback_ShutDownApp", METHOD_TYPE_VOID },
    { M_ShowKeyboard, "JavaCallback_ShowKeyBoard", METHOD_TYPE_VOID },
    { M_HideKeyboard, "JavaCallback_HideKeyBoard", METHOD_TYPE_VOID },
    { M_UserInput, "JavaCallback_GetUserInput", METHOD_TYPE_VOID },
    { M_WebPage, "JavaCallback_ShowWebPage", METHOD_TYPE_VOID },
    { M_Settings, "JavaCallback_OpenSettingsMenu", METHOD_TYPE_VOID },
    { M_SurfaceScale, "JavaCallback_IB2SurfaceScale", METHOD_TYPE_VOID },
    { M_FixedScale, "JavaCallback_SetFixedSizeScale", METHOD_TYPE_VOID },
    { M_RateCap, "JavaCallback_SetFrameRateCap", METHOD_TYPE_VOID },
    { M_PerfHints, "JavaCallback_IB2PerfHints", METHOD_TYPE_OBJECT },
    { M_LowFpsAsk, "JavaCallback_LowFpsAsk", METHOD_TYPE_VOID },
    { M_LowFpsRestart, "JavaCallback_LowFpsRestart", METHOD_TYPE_VOID },
    { M_RestartNote, "JavaCallback_RestartNote", METHOD_TYPE_VOID },
    { M_DevLog, "JavaCallback_SetDevLog", METHOD_TYPE_VOID },
    { M_Language, "JavaCallback_SetLanguageChoice", METHOD_TYPE_VOID },
    { M_ModStatus, "JavaCallback_ModStatus", METHOD_TYPE_VOID },
    { M_ModsRestart, "JavaCallback_ModsRestart", METHOD_TYPE_VOID },
    { M_ImportMod, "JavaCallback_ImportMod", METHOD_TYPE_VOID },
    { M_RemoveMods, "JavaCallback_RemoveMods", METHOD_TYPE_VOID },
    { M_ImportSave, "JavaCallback_ImportSave", METHOD_TYPE_VOID },
    { M_ExportSave, "JavaCallback_ExportSave", METHOD_TYPE_VOID },
    { M_Http, "JavaCallback_HttpRequest", METHOD_TYPE_VOID },
    { M_ApInit, "JavaCallback_ApsalarInit", METHOD_TYPE_VOID },
    { M_ApStart, "JavaCallback_ApsalarStartSession", METHOD_TYPE_VOID },
    { M_ApEnd, "JavaCallback_ApsalarEndSession", METHOD_TYPE_VOID },
    { M_ApEvent, "JavaCallback_ApsalarEvent", METHOD_TYPE_VOID },
    { M_ApParam, "JavaCallback_ApsalarEventParam", METHOD_TYPE_VOID },
    { M_ApArray, "JavaCallback_ApsalarEventParamArray", METHOD_TYPE_VOID },
    { M_ApEngine, "JavaCallback_ApsalarLogEngineData", METHOD_TYPE_VOID },
};
static const char *name_of(jmethodID id) {
    for (unsigned i = 0; i < sizeof(nameToMethodId) / sizeof(*nameToMethodId); i++)
        if (nameToMethodId[i].id == (int)id) return nameToMethodId[i].name;
    return "?";
}

// ---- fields
enum { F_descriptor = 1, F_red, F_green, F_blue, F_alpha, F_stencil, F_depth, F_filled, F_key, F_action = F_key + 65 }; // android.view.KeyEvent, then MotionEvent
NameToFieldID nameToFieldId[] = {
    { F_descriptor, "descriptor", FIELD_TYPE_INT }, { F_red, "redSize", FIELD_TYPE_INT }, { F_green, "greenSize", FIELD_TYPE_INT },
    { F_blue, "blueSize", FIELD_TYPE_INT }, { F_alpha, "alphaSize", FIELD_TYPE_INT }, { F_stencil, "stencilSize", FIELD_TYPE_INT },
    { F_depth, "depthSize", FIELD_TYPE_INT }, { F_filled, "filled", FIELD_TYPE_INT },
    { F_action, "ACTION_DOWN", FIELD_TYPE_INT }, { F_action + 1, "ACTION_UP", FIELD_TYPE_INT }, { F_action + 2, "ACTION_MOVE", FIELD_TYPE_INT },
    { F_action + 3, "ACTION_CANCEL", FIELD_TYPE_INT }, { F_action + 4, "ACTION_OUTSIDE", FIELD_TYPE_INT },
    { F_action + 5, "ACTION_POINTER_DOWN", FIELD_TYPE_INT }, { F_action + 6, "ACTION_POINTER_UP", FIELD_TYPE_INT },
    { F_key + 0, "KEYCODE_HOME", FIELD_TYPE_INT }, { F_key + 1, "KEYCODE_BACK", FIELD_TYPE_INT }, { F_key + 2, "KEYCODE_STAR", FIELD_TYPE_INT }, { F_key + 3, "KEYCODE_DPAD_UP", FIELD_TYPE_INT },
    { F_key + 4, "KEYCODE_DPAD_DOWN", FIELD_TYPE_INT }, { F_key + 5, "KEYCODE_DPAD_LEFT", FIELD_TYPE_INT }, { F_key + 6, "KEYCODE_DPAD_RIGHT", FIELD_TYPE_INT }, { F_key + 7, "KEYCODE_COMMA", FIELD_TYPE_INT },
    { F_key + 8, "KEYCODE_PERIOD", FIELD_TYPE_INT }, { F_key + 9, "KEYCODE_ALT_LEFT", FIELD_TYPE_INT }, { F_key + 10, "KEYCODE_ALT_RIGHT", FIELD_TYPE_INT }, { F_key + 11, "KEYCODE_SHIFT_LEFT", FIELD_TYPE_INT },
    { F_key + 12, "KEYCODE_SHIFT_RIGHT", FIELD_TYPE_INT }, { F_key + 13, "KEYCODE_TAB", FIELD_TYPE_INT }, { F_key + 14, "KEYCODE_SPACE", FIELD_TYPE_INT }, { F_key + 15, "KEYCODE_ENTER", FIELD_TYPE_INT },
    { F_key + 16, "KEYCODE_DEL", FIELD_TYPE_INT }, { F_key + 17, "KEYCODE_GRAVE", FIELD_TYPE_INT }, { F_key + 18, "KEYCODE_MINUS", FIELD_TYPE_INT }, { F_key + 19, "KEYCODE_EQUALS", FIELD_TYPE_INT },
    { F_key + 20, "KEYCODE_LEFT_BRACKET", FIELD_TYPE_INT }, { F_key + 21, "KEYCODE_RIGHT_BRACKET", FIELD_TYPE_INT }, { F_key + 22, "KEYCODE_BACKSLASH", FIELD_TYPE_INT }, { F_key + 23, "KEYCODE_SEMICOLON", FIELD_TYPE_INT },
    { F_key + 24, "KEYCODE_APOSTROPHE", FIELD_TYPE_INT }, { F_key + 25, "KEYCODE_SLASH", FIELD_TYPE_INT }, { F_key + 26, "KEYCODE_NUM", FIELD_TYPE_INT }, { F_key + 27, "KEYCODE_PLUS", FIELD_TYPE_INT },
    { F_key + 28, "KEYCODE_MENU", FIELD_TYPE_INT }, { F_key + 29, "KEYCODE_0", FIELD_TYPE_INT }, { F_key + 30, "KEYCODE_1", FIELD_TYPE_INT }, { F_key + 31, "KEYCODE_2", FIELD_TYPE_INT },
    { F_key + 32, "KEYCODE_3", FIELD_TYPE_INT }, { F_key + 33, "KEYCODE_4", FIELD_TYPE_INT }, { F_key + 34, "KEYCODE_5", FIELD_TYPE_INT }, { F_key + 35, "KEYCODE_6", FIELD_TYPE_INT },
    { F_key + 36, "KEYCODE_7", FIELD_TYPE_INT }, { F_key + 37, "KEYCODE_8", FIELD_TYPE_INT }, { F_key + 38, "KEYCODE_9", FIELD_TYPE_INT }, { F_key + 39, "KEYCODE_A", FIELD_TYPE_INT },
    { F_key + 40, "KEYCODE_B", FIELD_TYPE_INT }, { F_key + 41, "KEYCODE_C", FIELD_TYPE_INT }, { F_key + 42, "KEYCODE_D", FIELD_TYPE_INT }, { F_key + 43, "KEYCODE_E", FIELD_TYPE_INT },
    { F_key + 44, "KEYCODE_F", FIELD_TYPE_INT }, { F_key + 45, "KEYCODE_G", FIELD_TYPE_INT }, { F_key + 46, "KEYCODE_H", FIELD_TYPE_INT }, { F_key + 47, "KEYCODE_I", FIELD_TYPE_INT },
    { F_key + 48, "KEYCODE_J", FIELD_TYPE_INT }, { F_key + 49, "KEYCODE_K", FIELD_TYPE_INT }, { F_key + 50, "KEYCODE_L", FIELD_TYPE_INT }, { F_key + 51, "KEYCODE_M", FIELD_TYPE_INT },
    { F_key + 52, "KEYCODE_N", FIELD_TYPE_INT }, { F_key + 53, "KEYCODE_O", FIELD_TYPE_INT }, { F_key + 54, "KEYCODE_P", FIELD_TYPE_INT }, { F_key + 55, "KEYCODE_Q", FIELD_TYPE_INT },
    { F_key + 56, "KEYCODE_R", FIELD_TYPE_INT }, { F_key + 57, "KEYCODE_S", FIELD_TYPE_INT }, { F_key + 58, "KEYCODE_T", FIELD_TYPE_INT }, { F_key + 59, "KEYCODE_U", FIELD_TYPE_INT },
    { F_key + 60, "KEYCODE_V", FIELD_TYPE_INT }, { F_key + 61, "KEYCODE_W", FIELD_TYPE_INT }, { F_key + 62, "KEYCODE_X", FIELD_TYPE_INT }, { F_key + 63, "KEYCODE_Y", FIELD_TYPE_INT },
    { F_key + 64, "KEYCODE_Z", FIELD_TYPE_INT },
};
FieldsInt fieldsInt[] = { { F_descriptor, -1 }, { F_red, 0 }, { F_green, 0 }, { F_blue, 0 }, { F_alpha, 0 }, { F_stencil, 0 }, { F_depth, 0 }, { F_filled, 0 },
    { F_action, 0 }, { F_action + 1, 1 }, { F_action + 2, 2 }, { F_action + 3, 3 }, { F_action + 4, 4 }, { F_action + 5, 5 }, { F_action + 6, 6 },
    { F_key + 0, 3 }, { F_key + 1, 4 }, { F_key + 2, 17 }, { F_key + 3, 19 },
    { F_key + 4, 20 }, { F_key + 5, 21 }, { F_key + 6, 22 }, { F_key + 7, 55 },
    { F_key + 8, 56 }, { F_key + 9, 57 }, { F_key + 10, 58 }, { F_key + 11, 59 },
    { F_key + 12, 60 }, { F_key + 13, 61 }, { F_key + 14, 62 }, { F_key + 15, 66 },
    { F_key + 16, 67 }, { F_key + 17, 68 }, { F_key + 18, 69 }, { F_key + 19, 70 },
    { F_key + 20, 71 }, { F_key + 21, 72 }, { F_key + 22, 73 }, { F_key + 23, 74 },
    { F_key + 24, 75 }, { F_key + 25, 76 }, { F_key + 26, 78 }, { F_key + 27, 81 },
    { F_key + 28, 82 }, { F_key + 29, 7 }, { F_key + 30, 8 }, { F_key + 31, 9 },
    { F_key + 32, 10 }, { F_key + 33, 11 }, { F_key + 34, 12 }, { F_key + 35, 13 },
    { F_key + 36, 14 }, { F_key + 37, 15 }, { F_key + 38, 16 }, { F_key + 39, 29 },
    { F_key + 40, 30 }, { F_key + 41, 31 }, { F_key + 42, 32 }, { F_key + 43, 33 },
    { F_key + 44, 34 }, { F_key + 45, 35 }, { F_key + 46, 36 }, { F_key + 47, 37 },
    { F_key + 48, 38 }, { F_key + 49, 39 }, { F_key + 50, 40 }, { F_key + 51, 41 },
    { F_key + 52, 42 }, { F_key + 53, 43 }, { F_key + 54, 44 }, { F_key + 55, 45 },
    { F_key + 56, 46 }, { F_key + 57, 47 }, { F_key + 58, 48 }, { F_key + 59, 49 },
    { F_key + 60, 50 }, { F_key + 61, 51 }, { F_key + 62, 52 }, { F_key + 63, 53 },
    { F_key + 64, 54 },
};
#define FIELD(k) fieldsInt[(k) - 1].value

// ---- booleans
static jboolean initEGL(jmethodID id, va_list a) {
    l_info("[java] initEGL: colour %d %d %d %d, depth %d, stencil %d", FIELD(F_red), FIELD(F_green), FIELD(F_blue), FIELD(F_alpha),
           FIELD(F_depth), FIELD(F_stencil));
    return gfx_start();
}
static jboolean makeCurrent(jmethodID id, va_list a) { return java_surface_ready; }
static jboolean swapBuffers(jmethodID id, va_list a) { return java_surface_ready ? gfx_swap() : 0; }
static jboolean yes(jmethodID id, va_list a) { return 1; }
static jboolean no(jmethodID id, va_list a) { return 0; }

// UE3JavaApp.UpdateAppValues
static struct { const char *key; char value[256]; } values[16] = {
    { "STORAGE_ROOT", CONTENT_PATH }, { "BASE_DIR", "UnrealEngine3" }, { "EXTERNAL_ROOT", FILES_PATH }, { "LOCAL_IP", "" },
};
// IB2Library.HasBothLibraries: the settings menu then offers the developer's engine.
void java_two_engines(void) { values[15].key = "IB2_TWO_LIBS"; strcpy(values[15].value, "1"); }
static int value_of(const char *k) {
    for (int i = 0; i < 16; i++) if (values[i].key && !strcmp(values[i].key, k)) return i;
    return -1;
}
static jboolean hasValue(jmethodID id, va_list a) {
    const char *k = utf(va_arg(a, jstring));
    int i = value_of(k);
    l_info("[java] hasAppLocalValue(%s): %d", k, i >= 0);
    return i >= 0;
}
static jobject getValue(jmethodID id, va_list a) {
    const char *k = utf(va_arg(a, jstring));
    int i = value_of(k);
    l_info("[java] getAppLocalValue(%s): %s", k, i >= 0 ? values[i].value : "(none)");
    return str(i >= 0 ? values[i].value : "");
}
static void setValue(jmethodID id, va_list a) {
    const char *k = utf(va_arg(a, jstring)), *v = utf(va_arg(a, jstring));
    int i = value_of(k);
    for (int j = 0; i < 0 && j < 16; j++) if (!values[j].key) { values[j].key = strdup(k); i = j; }
    if (i >= 0) { strncpy(values[i].value, v, 255); values[i].value[255] = 0; }
    l_info("[java] setAppLocalValue(%s, %s)", k, v);
}

// ---- numbers and strings
static jint saved_level(jmethodID id, va_list a) { return -1; }     // no saved preference
static jfloat saved_scale(jmethodID id, va_list a) { return -1.0f; } // no saved preference
static jfloat refresh(jmethodID id, va_list a) { return 60.0f; }
static jint depth(jmethodID id, va_list a) { return 24; }
static jobject fd_init(jmethodID id, va_list a) { return (jobject)0x42424242; }
static jobject package_path(jmethodID id, va_list a) { return str(APK_PATH); }
static jobject main_expansion(jmethodID id, va_list a) { return str(EXPANSION_NAME); }
static jobject empty(jmethodID id, va_list a) { return str(""); } // no patch file, no UE3CommandLine.txt in this APK
__attribute__((weak)) const char *bench_command_line(void); // bench build only: opens a chosen level
static jobject command_line(jmethodID id, va_list a) { return str(bench_command_line ? bench_command_line() : ""); }
static jobject model(jmethodID id, va_list a) { return str("PlayStation Vita"); }
static jobject assets(jmethodID id, va_list a) { return NULL; } // only used when the zip directory fails
static jobject hints(jmethodID id, va_list a) { return str("sdk=0"); }

// ---- not done yet: said once per method
static void todo(const char *what) {
    static const char *said[64];
    for (int i = 0; i < 64; i++) {
        if (said[i] == what) return;
        if (!said[i]) { said[i] = what; l_warn("[java] %s: TEMPORARY, nothing is done yet", what); return; }
    }
}
static void later(jmethodID id, va_list a) { todo(name_of(id)); }
static jint no_sound(jmethodID id, va_list a) { todo(name_of(id)); return -1; }
static void quiet(jmethodID id, va_list a) { // some come at every frame: each is said once in a row
    static jmethodID last;
    if (id != last) l_debug("[java] %s", name_of(id));
    last = id;
}

// The language chosen in the game's options, used from the next start on ("": the console's).
// Android keeps it in the preference "ib2language".
#define LANGUAGE_PATH DATA_PATH "language.txt"
static void languageChoice(jmethodID id, va_list a) {
    const char *s = utf(va_arg(a, jstring));
    SceUID f = sceIoOpen(LANGUAGE_PATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    int n = f >= 0 ? sceIoWrite(f, s, strlen(s)) : f;
    if (f >= 0) sceIoClose(f);
    l_info("[java] SetLanguageChoice(%s): %d", s, n);
}
const char *java_language(void) {
    static char s[16];
    SceUID f = sceIoOpen(LANGUAGE_PATH, SCE_O_RDONLY, 0);
    if (f < 0) return "";
    int n = sceIoRead(f, s, sizeof(s) - 1);
    sceIoClose(f);
    s[n > 0 ? n : 0] = 0;
    s[strcspn(s, " \r\n\t")] = 0;
    return s;
}

// A movie the player cannot open ends at once: UE3JavaApp.MovieError.
static void startVideo(jmethodID id, va_list a) {
    va_arg(a, jobject);
    long long off = va_arg(a, jlong), len = va_arg(a, jlong);
    int tap = va_arg(a, int);
    l_info("[java] StartVideo(descriptor %d, offset %lld, %lld bytes, a tap skips it: %d)", (int)FIELD(F_descriptor), off, len, tap);
    ib2_close(FIELD(F_descriptor)); // the converted copy is read instead
    if (movie_start(len, tap)) return;
    void (*finished)(JNIEnv *, jobject) = java_native("NativeCallback_MovieFinished");
    if (finished) finished(&jni, (jobject)0x42424242);
}
static void playSong(jmethodID id, va_list a) {
    va_arg(a, jobject);
    long long off = va_arg(a, jlong), len = va_arg(a, jlong);
    const char *name = utf(va_arg(a, jstring));
    l_info("[java] PlaySong(descriptor %d, offset %lld, %lld bytes, %s)", (int)FIELD(F_descriptor), off, len, name);
    song_play(FIELD(F_descriptor), off, len, name);
}
static void stopSong(jmethodID id, va_list a) { l_info("[java] StopSong"); song_stop(); }
static void updateSong(jmethodID id, va_list a) { song_update((float)va_arg(a, jdouble)); }
static void musicVolume(jmethodID id, va_list a) { float v = (float)va_arg(a, jdouble); l_info("[java] SetMusicVolume(%g)", v); song_volume(v); }
static void stopVideo(jmethodID id, va_list a) { l_info("[java] StopVideo"); movie_stop(); }
static jboolean videoPlaying(jmethodID id, va_list a) { return movie_playing(); }
// IB2RunHttpRequest without network: the engine gets a failure, from another thread than its own.
static volatile struct { int id; char url[256]; } http[8];
static volatile unsigned http_in, http_out;
static void httpRequest(jmethodID id, va_list a) {
    int n = va_arg(a, int);
    va_arg(a, jstring); // method
    const char *url = utf(va_arg(a, jstring));
    if (http_in - http_out >= 8) { l_error("[java] HttpRequest: too many at once"); return; }
    http[http_in % 8].id = n;
    snprintf((char *)http[http_in % 8].url, 256, "%s", url);
    http_in++;
}
void java_network(void) { // called by the loader's own loop
    while (http_out != http_in) {
        int id = http[http_out % 8].id;
        jstring url = str((char *)http[http_out % 8].url);
        void (*answer)(JNIEnv *, jobject, jint, jboolean, jint, jstring, jobjectArray, jobjectArray, jbyteArray, jstring) = java_native("NativeCallback_HttpResponse");
        l_info("[java] HttpRequest %d: no network", id);
        if (answer) answer(&jni, (jobject)0x42424242, id, 0, 0, url, NULL, NULL, NULL, str("java.net.UnknownHostException"));
        http_out++;
    }
}
static void hideSplash(jmethodID id, va_list a) { l_info("[java] HideSplash: the engine is up"); movie_splash_hidden(); }
static void shutDown(jmethodID id, va_list a) { l_info("[java] ShutDownApp"); java_quit = 1; }
static void number(jmethodID id, va_list a) { l_info("[java] %s(%g)", name_of(id), va_arg(a, jdouble)); }
static void rateCap(jmethodID id, va_list a) { int n = va_arg(a, int); l_info("[java] SetFrameRateCap(%d, exact %d)", n, va_arg(a, int)); }
static void text(jmethodID id, va_list a) { l_info("[java] %s(%s)", name_of(id), utf(va_arg(a, jstring))); }

MethodsBoolean methodsBoolean[] = {
    { M_initEGL, initEGL }, { M_makeCurrent, makeCurrent }, { M_swapBuffers, swapBuffers }, { M_unMakeCurrent, yes },
    { M_hasValue, hasValue }, { M_InApk, yes }, { M_Network, no }, { M_VideoPlaying, videoPlaying },
};
MethodsInt methodsInt[] = { { M_Perf, saved_level }, { M_Depth, depth }, { M_LoadSound, no_sound }, { M_PlaySound, no_sound } };
MethodsFloat methodsFloat[] = { { M_ResScale, saved_scale }, { M_Refresh, refresh } };
MethodsObject methodsObject[] = {
    { M_FD_INIT, fd_init }, { M_PACKAGE_PATH, package_path }, { M_getValue, getValue }, { M_Model, model }, { M_MainExp, main_expansion },
    { M_PatchExp, empty }, { M_CmdLine, command_line }, { M_Assets, assets }, { M_PerfHints, hints },
};
MethodsVoid methodsVoid[] = {
    { M_setValue, setValue }, { M_StartVideo, startVideo }, { M_StopVideo, stopVideo }, { M_VideoText, text }, { M_PlaySong, playSong },
    { M_StopSong, stopSong }, { M_UpdateSong, updateSong }, { M_MusicVolume, musicVolume }, { M_StopSound, later }, { M_SoundVolume, later },
    { M_UnloadSound, later }, { M_HideSplash, hideSplash }, { M_HideReloader, quiet }, { M_ShutDown, shutDown }, { M_ShowKeyboard, later },
    { M_HideKeyboard, quiet }, { M_UserInput, later }, { M_WebPage, later }, { M_Settings, later }, { M_SurfaceScale, number },
    { M_FixedScale, number }, { M_RateCap, rateCap }, { M_LowFpsAsk, text }, { M_LowFpsRestart, text }, { M_RestartNote, text },
    { M_DevLog, quiet }, { M_Language, languageChoice }, { M_ModStatus, quiet }, { M_ModsRestart, later }, { M_ImportMod, later },
    { M_RemoveMods, later }, { M_ImportSave, later }, { M_ExportSave, later }, { M_Http, httpRequest }, { M_ApInit, quiet }, { M_ApStart, quiet },
    { M_ApEnd, quiet }, { M_ApEvent, quiet }, { M_ApParam, quiet }, { M_ApArray, quiet }, { M_ApEngine, quiet },
};
MethodsByte methodsByte[] = {};
MethodsChar methodsChar[] = {};
MethodsDouble methodsDouble[] = {};
MethodsLong methodsLong[] = {};
MethodsShort methodsShort[] = {};
FieldsBoolean fieldsBoolean[] = {};
FieldsByte fieldsByte[] = {};
FieldsChar fieldsChar[] = {};
FieldsDouble fieldsDouble[] = {};
FieldsFloat fieldsFloat[] = {};
FieldsObject fieldsObject[] = {};
FieldsLong fieldsLong[] = {};
FieldsShort fieldsShort[] = {};

__FALSOJNI_IMPL_CONTAINER_SIZES