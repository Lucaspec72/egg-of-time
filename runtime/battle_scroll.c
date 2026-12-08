/* The touch lists' scroll physics (touch_menu.c, main.c's shop lists) - always compiled, shared with the
 * enhanced battle UI when the build has it (docs/battle_ui_v2.md). */
#include "battle_ui.h"

#include <SDL3/SDL.h>

int battle_ui_scroll(BuiScroll *s, float *offset, float max, int down, float ly, uint64_t ms) {
    float dt = s->t && ms > s->t ? (float)(ms - s->t) : 0.0f;
    if (down && !s->down) { /* a press: it stops a fling */
        s->down = 1, s->dragging = 0, s->y = ly, s->vel = 0;
        s->t = ms;
        return 0;
    }
    s->t = ms;
    if (down) {
        float moved = s->y - ly; /* up: later entries */
        if (!s->dragging && SDL_fabsf(moved) < BUI_DRAG_START) return 0;
        if (!s->dragging) moved = moved > 0 ? moved - BUI_DRAG_START : moved + BUI_DRAG_START; /* no jump */
        s->dragging = 1;
        if (dt > 0) s->vel = 0.5f * s->vel + 0.5f * moved / dt;
        *offset = SDL_clamp(*offset + moved, 0.0f, max);
        s->y = ly;
        return 1;
    }
    if (s->down) { /* let go: a drag flings on at its speed */
        s->down = 0;
        if (!s->dragging) s->vel = 0;
        s->dragging = 0;
        return 0;
    }
    if (s->vel != 0 && dt > 0) {
        *offset += s->vel * dt;
        s->vel *= SDL_expf(-dt / 325.0f); /* a fling slows to 1/e every 325 ms; under 0.02 rows per ms it stops */
        if (*offset <= 0 || *offset >= max || SDL_fabsf(s->vel) < 0.02f) s->vel = 0;
        *offset = SDL_clamp(*offset, 0.0f, max);
    }
    return 0;
}
