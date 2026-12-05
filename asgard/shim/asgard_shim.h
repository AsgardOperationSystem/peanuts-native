// Asgard OS shim: what the front end (asgard/peanuts_linux.c) and the Linux branches of the replay (dm/gfx/vk_android, ASGARD_LINUX) share with the shim
#pragma once
typedef struct ANativeWindow ANativeWindow;
typedef struct SDL_Window SDL_Window;
#ifdef __cplusplus
extern "C" {
#endif
__attribute__((visibility("default"))) ANativeWindow *asgard_window_wrap(SDL_Window *w);   // a window for nxhost_set_window, holding one reference
__attribute__((visibility("default"))) SDL_Window *asgard_window_sdl(ANativeWindow *w);
#ifdef __cplusplus
}
#endif
