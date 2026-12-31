#include "gesture.h"
#include <assert.h>
#include <stdio.h>
static const contact_t center={1,240,400},footer={1,240,765},up={0},two={2,240,400};

static void check_hold(contact_t p,panel_action_t button,panel_action_t expected,unsigned duration)
{
    hold_t g={0};
    uint32_t t=UINT32_MAX-400;
    for (unsigned ms=0;ms<duration;ms+=100)
        assert(!gesture(&g,p,t+ms,button,5,false));
    assert(g.progress==(expected==PANEL_DIAG?0:95));
    assert(gesture(&g,p,t+duration,button,5,false)==expected);
    assert(!g.progress);
    for (unsigned ms=duration+100;ms<5000;ms+=100)
        assert(!gesture(&g,p,t+ms,PANEL_PAUSE,5,false));
    assert(!gesture(&g,up,t+5000,button,5,false) && !g.down);
}

int main(void)
{
    assert(on_button((contact_t){1,18,354}) && on_button((contact_t){1,461,445}));
    assert(!on_button((contact_t){1,462,400}) && !on_button((contact_t){1,240,446}));
    check_hold(center,PANEL_ENABLE,PANEL_ENABLE,2000);
    check_hold(center,PANEL_PAUSE,PANEL_PAUSE,2000);
    check_hold(footer,PANEL_ENABLE,PANEL_DIAG,1000);
    check_hold(center,PANEL_NONE,PANEL_DIAG,1000);
    for (unsigned test=0;test<9;test++) {
        hold_t g={0};
        for (unsigned ms=0;ms<4000;ms+=100) {
            contact_t p=center;
            unsigned job=5;
            panel_action_t button=PANEL_ENABLE;
            if (ms==400) {
                if (test==0) p=footer;
                if (test==1) p=two;
                if (test==2) p.fingers=255;
                if (test==3) job++;
                if (test==4) button=PANEL_PAUSE;
                if (test==5) button=PANEL_NONE;
                if (test==6) p.y=800;
            }
            if (test==7 && ms>=300 && ms<600) continue;
            assert(!gesture(&g,p,ms,button,job,test==8 && ms==0));
        }
        assert(!g.progress);
        for (unsigned i=0;i<4;i++) {
            assert(!gesture(&g,up,4000+500*i,PANEL_ENABLE,5,false));
            assert(!gesture(&g,center,4200+500*i,PANEL_ENABLE,5,false));
        }
    }
    puts("Session hold, single fire, release, wake only, slides, touch faults, stale job and timer rollover OK");
}
