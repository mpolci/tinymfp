#pragma once
#include <stdbool.h>
#include <stdint.h>

// Screen coordinates shared with LVGL. The action is centered on both axes.
enum { BUTTON_X=18, BUTTON_Y=354, BUTTON_W=444, BUTTON_H=92, HOLD_MS=2000 };
typedef enum { PANEL_NONE, PANEL_ENABLE, PANEL_PAUSE, PANEL_DIAG } panel_action_t;
typedef struct { unsigned fingers,x,y; } contact_t;
typedef struct {
    uint32_t start,last,job;
    panel_action_t target;
    unsigned progress;
    bool down;
} hold_t;

static inline bool on_button(contact_t point)
{
    return point.x>=BUTTON_X && point.x<BUTTON_X+BUTTON_W &&
           point.y>=BUTTON_Y && point.y<BUTTON_Y+BUTTON_H;
}

static inline void cancel_hold(hold_t *g)
{
    g->target=PANEL_NONE;
    g->progress=0;
}

// Feed only fresh GT911 reports. Once cancelled or fired, wait for a real
// release, even if the screen or the direction of the action has changed.
static inline panel_action_t gesture(hold_t *g,contact_t p,uint32_t now,
                                     panel_action_t button,uint32_t job,bool dark)
{
    if (!p.fingers) { *g=(hold_t){0}; return PANEL_NONE; }
    panel_action_t hit=button!=PANEL_NONE && on_button(p)?button:PANEL_DIAG;
    if (!g->down) {
        *g=(hold_t){.down=true,.start=now,.last=now,.target=hit,.job=job};
    }
    if (p.fingers!=1 || p.x>=480 || p.y>=800 || dark || hit!=g->target ||
        job!=g->job || now-g->last>300) {
        cancel_hold(g);
        return PANEL_NONE;
    }
    g->last=now;
    uint32_t elapsed=now-g->start;
    if (elapsed<(hit==PANEL_DIAG?1000:HOLD_MS)) {
        if (hit!=PANEL_DIAG) g->progress=1+elapsed*99/HOLD_MS;
        return PANEL_NONE;
    }
    cancel_hold(g);
    return hit;
}
