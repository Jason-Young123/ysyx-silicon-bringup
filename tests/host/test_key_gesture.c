#include "Vkeyboard.h"
#include "timer.h"
#include <assert.h>
#include <stdio.h>

static key_gesture_t g;
static uint32_t t;
static key_action_t events[64];
static uint32_t n;
static bool rep;
static void reset(bool r,uint32_t start) { g=(key_gesture_t){0}; t=start; n=0; rep=r; }
static void run(uint8_t keys,uint32_t ms) {
    for (uint32_t i=0;i<ms;i+=5u) {
        key_action_t a=key_gesture_step(&g,keys,t,rep);
        if (a!=KG_NONE) { assert(n<64); events[n++]=a; }
        t+=5u*TICKS_PER_MS;
    }
}

int main(void) {
    reset(true,0); run(1,50); run(0,25); assert(n==1 && events[0]==KG_K0);
    reset(true,0); run(2,50); run(0,25); run(2,50); run(0,25); assert(n==2 && events[0]==KG_K1 && events[1]==KG_K1);
    reset(true,0); run(1,50); run(0,25); run(1,50); run(0,25); assert(n==2 && events[0]==KG_K0 && events[1]==KG_K0);
    reset(true,0); run(1,35); run(3,100); run(2,40); run(0,25); assert(n==1 && events[0]==KG_BOTH);
    reset(true,0); run(3,1900); run(0,25); assert(n==1 && events[0]==KG_BOTH);
    // Long event must be emitted before release, only once.
    reset(true,0); run(3,2000); assert(!n); run(3,25); assert(n==1 && events[0]==KG_BOTH_LONG && g.stable==3);
    run(3,4000); run(1,100); run(0,350); assert(n==1 && !g.blocked);
    // Details can ignore KG_BOTH_LONG; releasing cannot synthesize KG_BOTH.
    reset(false,0); run(3,2200); assert(n==1 && events[0]==KG_BOTH_LONG);
    run(3,100); run(2,50); run(0,50); assert(n==1); run(3,50); run(0,25); assert(n==2 && events[1]==KG_BOTH);
    reset(true,UINT32_MAX-1000000u); run(3,2050); assert(n==1 && events[0]==KG_BOTH_LONG); run(0,350); assert(n==1);
    reset(true,0); run(2,800); run(0,350); assert(n>=3 && n<=5); for (uint32_t i=0;i<n;++i) assert(events[i]==KG_K1);
    reset(true,0); run(1,5); run(0,5); run(1,5); run(0,350); assert(!n);
    puts("Key gesture PASS"); return 0;
}
