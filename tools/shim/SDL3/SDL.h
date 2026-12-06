/* Minimal SDL3 shim for the PC-only battle-UI harness: the runtime's ui_panel.c uses only
 * these three macros. */
#pragma once
#define SDL_min(a, b) ((a) < (b) ? (a) : (b))
#define SDL_max(a, b) ((a) > (b) ? (a) : (b))
#define SDL_clamp(x, a, b) (SDL_min(SDL_max((x), (a)), (b)))
#define SDL_arraysize(a) (sizeof(a) / sizeof((a)[0]))
typedef int SDL_Scancode;
typedef struct SDL_Event SDL_Event;
