#include "key_gesture.h"
#include "timer.h"
#include <assert.h>
#include <stdio.h>

static key_gesture_t g;
static uint32_t t;
static key_action_t events[64];
static uint32_t n;
static bool dbl, rep;
static void reset(bool d,bool r,uint32_t start) { g=(key_gesture_t){0}; t=start; n=0; dbl=d; rep=r; }
static void run(uint8_t keys,uint32_t ms) {
    for (uint32_t i=0;i<ms;i+=5u) {
        key_action_t a=key_gesture_step(&g,keys,t,dbl,rep);
        if (a!=KG_NONE) { assert(n<64); events[n++]=a; }
        t+=5u*TICKS_PER_MS;
    }
}

int main(void) {
    reset(true,true,0); run(1,50); run(0,100); assert(!n); run(0,200); assert(n==1 && events[0]==KG_K0);
    reset(true,true,0); run(2,50); run(0,60); run(2,50); run(0,350); assert(n==1 && events[0]==KG_DOUBLE1);
    reset(true,true,0); run(1,50); run(0,60); run(1,50); run(0,350); assert(n==1 && events[0]==KG_DOUBLE0);
    reset(true,true,0); run(1,50); run(0,230); run(1,120); run(0,350); assert(n==1 && events[0]==KG_DOUBLE0);
    reset(true,true,0); run(1,50); run(0,75); run(2,50); run(0,350); assert(n==2 && events[0]==KG_K0 && events[1]==KG_K1);
    reset(true,true,0); run(1,35); run(3,100); run(2,40); run(0,350); assert(n==1 && events[0]==KG_BOTH);
    reset(true,true,0); run(3,1900); run(0,350); assert(n==1 && events[0]==KG_BOTH);
    reset(true,true,0); run(3,2200); run(1,100); run(0,350); assert(n==1 && events[0]==KG_BOTH_LONG);
    reset(true,true,UINT32_MAX-1000000u); run(3,2200); run(0,350); assert(n==1 && events[0]==KG_BOTH_LONG);
    reset(true,true,0); run(2,800); run(0,350); assert(n>=3 && n<=5); for (uint32_t i=0;i<n;++i) assert(events[i]==KG_K1);
    reset(false,true,0); run(1,50); run(0,30); assert(n==1 && events[0]==KG_K0);
    reset(true,true,0); run(1,5); run(0,5); run(1,5); run(0,350); assert(!n);
    puts("Key gesture PASS"); return 0;
}
