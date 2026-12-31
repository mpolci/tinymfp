#include "preferences.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
    preferences_t p=DEFAULT_PREFERENCES;
    assert(preferences_valid(p) && !start_automatic(p,0x18,true));
    assert(idle_level(p,89999,true)==40 && idle_level(p,90000,true)==7);
    assert(idle_level(p,300000,false)==7 && idle_level(p,300000,true)==0);
    p.automatic=1;
    for (int port=-3;port<=255;port++) {
        assert(start_automatic(p,port,true)==(port==0x18 || port==0x90 || port==0x98));
        assert(!start_automatic(p,port,false));
    }
    p.off_minutes=0;
    assert(preferences_valid(p) && idle_level(p,3600000,true)==7);
    p.off_minutes=1;
    assert(!preferences_valid(p));
    p.off_minutes=2; p.normal=20; p.dim=5;
    assert(preferences_valid(p) && idle_level(p,100000,true)==5 && idle_level(p,120000,true)==0);
    p.dim=21;
    assert(!preferences_valid(p) && !start_automatic(p,0x18,true));
    p.dim=1; p.normal=0;
    assert(!preferences_valid(p));
    p.normal=100; p.version=0;
    assert(!preferences_valid(p));
    puts("Startup and brightness OK");
}
