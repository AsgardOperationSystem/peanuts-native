// Peanuts Native on Asgard OS: the front end, in the APK launcher's place (android/app/src/main/cpp/nxlaunch.c, GameActivity.java).
//   peanuts-linux <pack folder>      with the DM_* environment the launcher sets (asgard/peanuts.sh)
// The main thread owns SDL: a full-screen Vulkan window handed to the replay (nxhost_set_window, through the shim's ANativeWindow), gamepads forwarded as
// Android key codes and axes (nxhost_input_*), rumble back to the pad. The host (nxhost_main) runs on a thread of its own with an 8 MiB stack, as on Android.
// The game's software keyboard (the Switch's swkbd: a name, a nickname) is Asgard's, on the bottom screen (text_input below).
// A companion (an Eden Duo DSMod package beside the pack, dm/peanuts/rt) gets a second window, "Peanuts Native - Screen 2": Asgard's "Screen 2" sway rules put it
// on the bottom screen and turn its touch on. It shows the runtime's page and sends its touches back (companion below), as the APK's CompanionPresentation does.
// Closing (window close, SIGTERM, Home's kill, or Select + Start held for 2 s) stops the game as Android stops its app: onPause, onStop, then the process ends.
#include <SDL3/SDL.h>
#include <pthread.h>
#include <errno.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "android/input_android.h"
#include "asgard_shim.h"
#include "../dm/peanuts/peanuts.h"   // the companion page (libnxhost exports these)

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

// ---------- The software keyboard ----------
// The host's text input box (front_text_input → input_android.c android_text_input, which holds the pad meanwhile) is Asgard's keyboard on the bottom screen:
// /usr/share/asgard/thor_text_input.py (Asgard TXT-1/TXT-2, as Eden Duo's software keyboard calls it). The guest thread that opened the keyboard waits here.
// Its answer: the text on stdout and exit 0, exit 1 cancelled, anything else failed (treated as cancel, and said in the log). Without this callback the host
// answered every keyboard with a cancel at once: Pokémon Legends: Z-A went back from its character choice at "What is your name?"
extern char **environ;
static const char *TEXT_INPUT = "/usr/share/asgard/thor_text_input.py";
static int text_input(void *ctx, const char *title, const char *sub, const char *guide, const char *initial, int max_chars, int min_chars, char *out, int out_cap) {
    (void)ctx;
    if (out_cap > 0) out[0] = 0;   // every way out but an answer leaves the text empty
    const char *t = title && *title ? title : guide && *guide ? guide : sub ? sub : "";
    char a_title[600], a_init[1100], a_max[32], a_min[32];
    snprintf(a_title, sizeof a_title, "--title=%s", t); snprintf(a_init, sizeof a_init, "--initial=%s", initial ? initial : "");
    snprintf(a_max, sizeof a_max, "--max=%d", max_chars > 0 ? max_chars : 0); snprintf(a_min, sizeof a_min, "--min=%d", min_chars > 0 ? min_chars : 0);
    char *argv[] = { (char *)TEXT_INPUT, a_title, a_init, a_max, a_min, NULL };
    int fd[2]; if (pipe(fd)) { fprintf(stderr, "[RED] [peanuts-linux] keyboard: pipe: %s\n", strerror(errno)); return 0; }
    posix_spawn_file_actions_t fa; posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, fd[1], STDOUT_FILENO); posix_spawn_file_actions_addclose(&fa, fd[0]); posix_spawn_file_actions_addclose(&fa, fd[1]);
    posix_spawnattr_t sa; posix_spawnattr_init(&sa);   // the child starts with no signal blocked and every signal at its default (this process catches SIGTERM)
    sigset_t none, all; sigemptyset(&none); sigfillset(&all);
    posix_spawnattr_setsigmask(&sa, &none); posix_spawnattr_setsigdefault(&sa, &all); posix_spawnattr_setflags(&sa, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
    pid_t pid; int rc = posix_spawn(&pid, TEXT_INPUT, &fa, &sa, argv, environ);
    posix_spawn_file_actions_destroy(&fa); posix_spawnattr_destroy(&sa); close(fd[1]);
    if (rc) { fprintf(stderr, "[RED] [peanuts-linux] keyboard: cannot run %s: %s\n", TEXT_INPUT, strerror(rc)); close(fd[0]); return 0; }
    size_t n = 0; char buf[256];
    for (;;) {
        ssize_t k = read(fd[0], buf, sizeof buf);
        if (k > 0) { for (ssize_t i = 0; i < k && out_cap > 0; i++) if (n + 1 < (size_t)out_cap) out[n++] = buf[i]; }
        else if (k == 0 || errno != EINTR) break;
    }
    close(fd[0]);
    if (out_cap > 0) out[n] = 0;
    int st = 0; while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    if (WIFEXITED(st) && WEXITSTATUS(st) == 0) return 1;
    if (!WIFEXITED(st) || WEXITSTATUS(st) != 1) fprintf(stderr, "[RED] [peanuts-linux] keyboard: %s failed (status %#x): treated as cancel\n", TEXT_INPUT, st);
    if (out_cap > 0) out[0] = 0;
    return 0;
}

// ---------- The companion's window ----------
// Opened once the runtime has a package loaded and a page to show (nxhost_peanuts_rt_state 1, a frame size), never for a game with no companion. Polled every
// 16 ms: the host counts the page as shown while its window keeps asking (nxhost_peanuts_frame_size / _frame), and says so to the package. The pad stays the game's:
// SDL hands its events to this process whichever window has focus.
static struct { SDL_Window *win; SDL_Renderer *ren; SDL_Texture *tex; void *px; int fw, fh, pw, ph; Uint64 last; bool gave_up; } g_comp;
static void companion_close(void) {
    if (!g_comp.win) return;
    nxhost_peanuts_present(0);
    if (g_comp.tex) SDL_DestroyTexture(g_comp.tex);
    if (g_comp.ren) SDL_DestroyRenderer(g_comp.ren);
    SDL_DestroyWindow(g_comp.win);
    free(g_comp.px);
    memset(&g_comp, 0, sizeof g_comp);
    g_comp.gave_up = true;   // closed by hand: not opened again this run
}
static void companion_tick(void) {
    Uint64 now = SDL_GetTicks();
    if (g_comp.gave_up || now - g_comp.last < 16) return;
    g_comp.last = now;
    int state = nxhost_peanuts_rt_state();
    if (state >= 2) {   // no package (2) or the runtime refused it (3): nothing to show, ever
        if (!g_comp.win) { fprintf(stderr, "[peanuts-linux] companion: %s\n", state == 2 ? "none for this game" : "package refused (see the peanuts log lines)"); g_comp.gave_up = true; }
        return;
    }
    int w = 0, h = 0;
    nxhost_peanuts_frame_size(&w, &h);
    if (state != 1 || w <= 0 || h <= 0) return;
    if (!g_comp.win) {
        g_comp.win = SDL_CreateWindow("Peanuts Native - Screen 2", 1240, 1080, SDL_WINDOW_HIGH_PIXEL_DENSITY);
        g_comp.ren = g_comp.win ? SDL_CreateRenderer(g_comp.win, NULL) : NULL;
        if (!g_comp.ren) {
            fprintf(stderr, "[RED] [peanuts-linux] companion window: %s\n", SDL_GetError());
            if (g_comp.win) SDL_DestroyWindow(g_comp.win);
            g_comp.win = NULL; g_comp.gave_up = true;
            return;
        }
        SDL_GetWindowSizeInPixels(g_comp.win, &g_comp.pw, &g_comp.ph);
        nxhost_peanuts_panel(g_comp.pw, g_comp.ph);   // again when sway has filled the bottom screen (SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED)
        nxhost_peanuts_present(1);
        // Sway's "Screen 2" rules move it to the bottom screen but leave it tiled (only Eden Duo's has a fill rule): fill it there, and give focus back to the game's
        // screen, as Eden Duo's rule does. In the background, retried while the window maps; sh is reaped by init (the subshell's parent exits at once)
        { char *sw[] = { "/bin/sh", "-c", "(for i in $(seq 20); do sleep 0.25; swaymsg -q '[title=\"^Peanuts Native - Screen 2$\"] fullscreen enable, focus output DSI-2' "
                         "2>/dev/null && break; done) >/dev/null 2>&1 &", NULL };
          pid_t pid; if (!posix_spawn(&pid, sw[0], NULL, NULL, sw, environ)) waitpid(pid, NULL, 0); }
        nxhost_peanuts_frame_again();
        fprintf(stderr, "[peanuts-linux] companion: page %dx%d in a %dx%d window\n", w, h, g_comp.pw, g_comp.ph);
    }
    if (w != g_comp.fw || h != g_comp.fh) {   // the first frame, or the package switched to another canvas
        if (g_comp.tex) SDL_DestroyTexture(g_comp.tex);
        free(g_comp.px);
        g_comp.px = malloc((size_t)w * h * 4);
        g_comp.tex = SDL_CreateTexture(g_comp.ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, w, h);   // R, G, B, A bytes
        g_comp.fw = w; g_comp.fh = h;
        nxhost_peanuts_frame_again();
        if (!g_comp.px || !g_comp.tex) { fprintf(stderr, "[RED] [peanuts-linux] companion texture: %s\n", SDL_GetError()); companion_close(); return; }
    }
    if (nxhost_peanuts_frame(g_comp.px, w, h)) {
        SDL_UpdateTexture(g_comp.tex, NULL, g_comp.px, w * 4);
        SDL_RenderClear(g_comp.ren);
        SDL_RenderTexture(g_comp.ren, g_comp.tex, NULL, NULL);   // the page fills the panel; touches are in panel pixels (nxhost_peanuts_panel)
        SDL_RenderPresent(g_comp.ren);
    }
}
static bool companion_window(SDL_WindowID id) { return g_comp.win && SDL_GetWindowID(g_comp.win) == id; }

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
    nxhost_text_input_callback(text_input, NULL);
    nxhost_set_window(asgard_window_wrap(g_win));

    g_run.argc = 2; g_run.argv = calloc(3, sizeof(char *)); g_run.argv[0] = "nxhost"; g_run.argv[1] = argv[1];
    pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 8u << 20);
    pthread_t th; if (pthread_create(&th, &a, host_thread, NULL)) { fprintf(stderr, "[RED] [peanuts-linux] no host thread\n"); return 1; }
    pthread_detach(th);

    Uint64 combo_since = 0;
    for (;;) {
        SDL_Event e;
        companion_tick();
        while (SDL_WaitEventTimeout(&e, 16)) {
            companion_tick();
            switch (e.type) {
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                if (companion_window(e.window.windowID)) { companion_close(); break; }
                stop_game("window closed");
            case SDL_EVENT_QUIT: stop_game("window closed");
            case SDL_EVENT_GAMEPAD_ADDED: pad_added(e.gdevice.which); break;
            case SDL_EVENT_GAMEPAD_REMOVED: pad_removed(e.gdevice.which); break;
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN: case SDL_EVENT_GAMEPAD_BUTTON_UP: {
                int k = key_of(e.gbutton.button); if (k >= 0) nxhost_input_key((int)e.gbutton.which, k, e.gbutton.down);
                break;
            }
            case SDL_EVENT_GAMEPAD_AXIS_MOTION: pad_axis(e.gaxis.which, e.gaxis.axis, e.gaxis.value); break;
            case SDL_EVENT_FINGER_DOWN: case SDL_EVENT_FINGER_UP: case SDL_EVENT_FINGER_MOTION: {
                if (companion_window(e.tfinger.windowID)) {   // the companion's page, in panel pixels
                    nxhost_peanuts_touch((int)(e.tfinger.fingerID & 0x7fffffff), e.tfinger.x * g_comp.pw, e.tfinger.y * g_comp.ph, e.type != SDL_EVENT_FINGER_UP);
                    break;
                }
                int act = e.type == SDL_EVENT_FINGER_DOWN ? AM_DOWN : e.type == SDL_EVENT_FINGER_UP ? AM_UP : AM_MOVE;
                nxhost_input_touch(act, (int)(e.tfinger.fingerID & 0x7fffffff), e.tfinger.x, e.tfinger.y);
                break;
            }
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: {
                if (companion_window(e.window.windowID)) {
                    SDL_GetWindowSizeInPixels(g_comp.win, &g_comp.pw, &g_comp.ph); nxhost_peanuts_panel(g_comp.pw, g_comp.ph);
                    break;
                }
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
