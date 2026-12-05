// Peanuts Native on Asgard OS: the front end, in the APK launcher's place (android/app/src/main/cpp/nxlaunch.c, GameActivity.java).
//   peanuts-linux <pack folder>      with the DM_* environment the launcher sets (asgard/peanuts.sh)
// The main thread owns SDL: a full-screen Vulkan window handed to the replay (nxhost_set_window, through the shim's ANativeWindow), gamepads forwarded as
// Android key codes and axes (nxhost_input_*), rumble back to the pad. The host (nxhost_main) runs on a thread of its own with an 8 MiB stack, as on Android.
// Closing (window close, SIGTERM, Home's kill, or Select + Start held for 2 s) stops the game as Android stops its app: onPause, onStop, then the process ends.
#include <SDL3/SDL.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "android/input_android.h"
#include "asgard_shim.h"

int nxhost_main(int argc, char **argv);
void nxhost_set_window(ANativeWindow *w);

// The rewritten guest code reaches its per-thread slots through [tpidr_el0 + 0x10] (android/PORTING.md "Thread slots"), Bionic's TLS_SLOT_APP. On glibc
// (aarch64, TLS variant I) tpidr_el0 points at the 16-byte TCB and the executable's own TLS block starts right after it: this variable, the executable's
// only one, is that word, and plat_android.c keeps the slot block's address in it as it would in Bionic's slot. main checks the address.
__thread void *asgard_tls_slot_app __attribute__((tls_model("local-exec"), aligned(16), used));

static SDL_Window *g_win;
static const Uint32 EV_HOST_DONE = SDL_EVENT_USER;
static volatile sig_atomic_t g_quit;
static void on_signal(int s) { (void)s; g_quit = 1; }

// ---------- The host thread ----------
static struct { int argc; char **argv; } g_run;
static void *host_thread(void *x) {
    (void)x;
    int rc = nxhost_main(g_run.argc, g_run.argv);
    fprintf(stderr, "[peanuts-linux] nxhost_main returned %d: the game ended\n", rc);
    SDL_Event e = {0}; e.type = EV_HOST_DONE; SDL_PushEvent(&e);
    return NULL;
}

// ---------- Gamepads ----------
#define MAXPAD 8
static struct { SDL_JoystickID id; SDL_Gamepad *g; } g_pads[MAXPAD];
static SDL_Gamepad *pad_of_player(int player) {
    for (int i = 0; i < MAXPAD; i++) if (g_pads[i].g && nxhost_input_device_player((int)g_pads[i].id) == player) return g_pads[i].g;
    return NULL;
}
static void rumble(void *ctx, int player, float intensity, float sharpness) {
    (void)ctx;
    SDL_Gamepad *g = pad_of_player(player); if (!g) return;
    // the low-frequency motor for the strong part, the high one for the sharp part
    float lo = intensity * (1.f - 0.5f * sharpness), hi = intensity * (0.5f + 0.5f * sharpness);
    SDL_RumbleGamepad(g, (Uint16)(lo * 65535.f), (Uint16)(hi * 65535.f), intensity > 0 ? 1000 : 0);
}
static int key_of(int b) {   // SDL's positional buttons as Android's (BUTTON_A bottom, B right, X left, Y top): the host maps them by position to the Switch's
    switch (b) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return AK_BUTTON_A;
    case SDL_GAMEPAD_BUTTON_EAST: return AK_BUTTON_B;
    case SDL_GAMEPAD_BUTTON_WEST: return AK_BUTTON_X;
    case SDL_GAMEPAD_BUTTON_NORTH: return AK_BUTTON_Y;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return AK_BUTTON_L1;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return AK_BUTTON_R1;
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return AK_BUTTON_THUMBL;
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return AK_BUTTON_THUMBR;
    case SDL_GAMEPAD_BUTTON_START: return AK_BUTTON_START;
    case SDL_GAMEPAD_BUTTON_BACK: return AK_BUTTON_SELECT;
    case SDL_GAMEPAD_BUTTON_GUIDE: return AK_BUTTON_MODE;
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return AK_DPAD_UP;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return AK_DPAD_DOWN;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return AK_DPAD_LEFT;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return AK_DPAD_RIGHT;
    default: return -1;
    }
}
static void pad_added(SDL_JoystickID id) {
    SDL_Gamepad *g = SDL_OpenGamepad(id); if (!g) return;
    for (int i = 0; i < MAXPAD; i++) if (!g_pads[i].g) { g_pads[i].id = id; g_pads[i].g = g; break; }
    const char *name = SDL_GetGamepadName(g);
    int player = nxhost_input_device_added((int)id, name ? name : "gamepad", 0);
    if (player >= 0) nxhost_rumble_route(player, true);
    fprintf(stderr, "[peanuts-linux] gamepad %u \"%s\": player %d\n", (unsigned)id, name ? name : "", player + 1);
}
static void pad_removed(SDL_JoystickID id) {
    for (int i = 0; i < MAXPAD; i++) if (g_pads[i].g && g_pads[i].id == id) { SDL_CloseGamepad(g_pads[i].g); g_pads[i].g = NULL; }
    nxhost_input_device_removed((int)id);
}
static void pad_axis(SDL_JoystickID id, int axis, Sint16 v) {
    int a; float f;
    switch (axis) {
    case SDL_GAMEPAD_AXIS_LEFTX: a = AA_X; break;
    case SDL_GAMEPAD_AXIS_LEFTY: a = AA_Y; break;
    case SDL_GAMEPAD_AXIS_RIGHTX: a = AA_Z; break;
    case SDL_GAMEPAD_AXIS_RIGHTY: a = AA_RZ; break;
    case SDL_GAMEPAD_AXIS_LEFT_TRIGGER: a = AA_LTRIGGER; break;
    case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: a = AA_RTRIGGER; break;
    default: return;
    }
    f = a == AA_LTRIGGER || a == AA_RTRIGGER ? (v < 0 ? 0.f : v / 32767.f) : (v < -32767 ? -1.f : v / 32767.f);
    int axes[1] = {a}; float vals[1] = {f};
    nxhost_input_axes((int)id, axes, vals, 1);
}

// ---------- Closing ----------
static void stop_game(const char *why) {
    fprintf(stderr, "[peanuts-linux] closing (%s): onPause, onStop, then the process ends\n", why);
    nxhost_lifecycle(0); nxhost_lifecycle(1);
    SDL_Delay(500);
    fflush(NULL); _exit(0);
}

int main(int argc, char **argv) {
    void *tp; __asm__ volatile("mrs %0, tpidr_el0" : "=r"(tp));
    if ((char *)&asgard_tls_slot_app != (char *)tp + 0x10) {
        fprintf(stderr, "[RED] [peanuts-linux] the thread slot word is at tp + %#lx, not tp + 0x10: the rewritten code cannot find its slots\n",
                (unsigned long)((char *)&asgard_tls_slot_app - (char *)tp));
        return 1;
    }
    if (argc != 2) { fprintf(stderr, "usage: %s <pack folder>   (run through peanuts.sh, which sets the DM_* environment)\n", argv[0]); return 2; }
    setvbuf(stderr, NULL, _IOLBF, 0);
    struct sigaction sa = {0}; sa.sa_handler = on_signal; sigaction(SIGTERM, &sa, NULL); sigaction(SIGINT, &sa, NULL); sigaction(SIGHUP, &sa, NULL);

    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_AUDIO)) { fprintf(stderr, "[RED] [peanuts-linux] SDL_Init: %s\n", SDL_GetError()); return 1; }
    g_win = SDL_CreateWindow("Peanuts Native", 1920, 1080, SDL_WINDOW_VULKAN | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!g_win) { fprintf(stderr, "[RED] [peanuts-linux] window: %s\n", SDL_GetError()); return 1; }
    SDL_HideCursor();
    { int w = 0, h = 0; SDL_GetWindowSizeInPixels(g_win, &w, &h); fprintf(stderr, "[peanuts-linux] window %dx%d\n", w, h); }

    nxhost_touch_controls_enable(false);   // the Thor has its pad: every touch goes to the game's touchscreen
    nxhost_rumble_callback(rumble, NULL);
    nxhost_set_window(asgard_window_wrap(g_win));

    g_run.argc = 2; g_run.argv = calloc(3, sizeof(char *)); g_run.argv[0] = "nxhost"; g_run.argv[1] = argv[1];
    pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 8u << 20);
    pthread_t th; if (pthread_create(&th, &a, host_thread, NULL)) { fprintf(stderr, "[RED] [peanuts-linux] no host thread\n"); return 1; }
    pthread_detach(th);

    Uint64 combo_since = 0;
    for (;;) {
        SDL_Event e;
        while (SDL_WaitEventTimeout(&e, 100)) {
            switch (e.type) {
            case SDL_EVENT_QUIT: case SDL_EVENT_WINDOW_CLOSE_REQUESTED: stop_game("window closed");
            case SDL_EVENT_GAMEPAD_ADDED: pad_added(e.gdevice.which); break;
            case SDL_EVENT_GAMEPAD_REMOVED: pad_removed(e.gdevice.which); break;
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN: case SDL_EVENT_GAMEPAD_BUTTON_UP: {
                int k = key_of(e.gbutton.button); if (k >= 0) nxhost_input_key((int)e.gbutton.which, k, e.gbutton.down);
                break;
            }
            case SDL_EVENT_GAMEPAD_AXIS_MOTION: pad_axis(e.gaxis.which, e.gaxis.axis, e.gaxis.value); break;
            case SDL_EVENT_FINGER_DOWN: case SDL_EVENT_FINGER_UP: case SDL_EVENT_FINGER_MOTION: {
                int act = e.type == SDL_EVENT_FINGER_DOWN ? AM_DOWN : e.type == SDL_EVENT_FINGER_UP ? AM_UP : AM_MOVE;
                nxhost_input_touch(act, (int)(e.tfinger.fingerID & 0x7fffffff), e.tfinger.x, e.tfinger.y);
                break;
            }
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: {
                int w = 0, h = 0; SDL_GetWindowSizeInPixels(g_win, &w, &h); nxhost_touch_layout((float)w, (float)h, 0, 0, 1, 1);
                break;
            }
            default:
                if (e.type == EV_HOST_DONE) { fflush(NULL); _exit(0); }
                break;
            }
        }
        if (g_quit) stop_game("signal");
        // Select + Start held 2 s on any pad: quit (Asgard's hotkey daemon may also kill the process; either way the same stop)
        bool combo = false;
        for (int i = 0; i < MAXPAD; i++)
            if (g_pads[i].g && SDL_GetGamepadButton(g_pads[i].g, SDL_GAMEPAD_BUTTON_BACK) && SDL_GetGamepadButton(g_pads[i].g, SDL_GAMEPAD_BUTTON_START)) combo = true;
        if (!combo) combo_since = 0;
        else if (!combo_since) combo_since = SDL_GetTicks();
        else if (SDL_GetTicks() - combo_since > 2000) stop_game("Select + Start");
    }
}
