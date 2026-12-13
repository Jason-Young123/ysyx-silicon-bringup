// Host-only logic regression test; hardware functions discarded by --gc-sections.
#include <assert.h>
#include <stdio.h>
#include "../../apps/minesweeper.c"

static MsAction sample(MsInput *in, uint8_t key, uint32_t *now, unsigned ms) {
    MsAction result = MS_NONE;
    for (unsigned t = 0; t < ms; t += 5) {
        *now += MS_TICKS(5u);
        MsAction a = ms_input(in, key, *now);
        if (a != MS_NONE) result = a;
    }
    return result;
}
static void test_board(void) {
    for (unsigned first = 0; first < MS_CELLS; ++first) {
        assert(ms_row(first) == first/9 && ms_col(first,ms_row(first)) == first%9);
        for (unsigned seed = 1; seed <= 100; ++seed) {
            MsGame g = {0}; uint8_t q[MS_CELLS];
            ms_generate(&g, first, seed*7919u);
            assert(g.generated && g.cells[first] == 0);
            unsigned mines = 0;
            for (unsigned i = 0; i < MS_CELLS; ++i) {
                if (g.cells[i] & MS_MINE) ++mines;
                int x = i%9, y = i/9;
                unsigned count = 0;
                for (int dy=-1; dy<=1; ++dy) for (int dx=-1; dx<=1; ++dx) {
                    int nx=x+dx, ny=y+dy;
                    if ((dx||dy) && (unsigned)nx<9 && (unsigned)ny<9 && (g.cells[ny*9+nx]&MS_MINE)) ++count;
                }
                assert((g.cells[i]&MS_COUNT)==count);
            }
            assert(mines == MS_MINES);
            assert(ms_open(&g, first, q) >= 4);
            assert(ms_open(&g, first, q) == 0);
            assert(!ms_flag(&g, first, true));
            for (unsigned i=0; i<MS_CELLS; ++i) {
                if (g.cells[i]&MS_MINE) { assert(ms_open(&g,i,q)==0); continue; }
                ms_open(&g,i,q);
            }
            assert(g.opened == MS_SAFE);
        }
    }
    MsGame g = {0}; uint8_t q[MS_CELLS];
    assert(ms_flag(&g,1,true)); assert(g.flags==1);
    assert(!ms_flag(&g,1,true)); assert(ms_open(&g,1,q)==0);
    ms_generate(&g,0,123);
    assert(g.cells[1]&MS_FLAG); ms_open(&g,0,q);
    assert(!(g.cells[1]&MS_OPEN));
    assert(ms_flag(&g,1,false)); assert(g.flags==0);
    assert(ms_open(&g,1,q)>0);
    g.x=g.y=8; ms_move(&g,MS_DOWN); ms_move(&g,MS_RIGHT);
    assert(g.x==0 && g.y==0);
}
static void test_input(void) {
    MsInput in={0}; uint32_t now=0;
    assert(sample(&in,1,&now,30)==MS_NONE);
    assert(sample(&in,0,&now,25)==MS_DOWN);
    assert(sample(&in,2,&now,400)==MS_RIGHT);
    assert(sample(&in,0,&now,25)==MS_NONE);
    assert(sample(&in,1,&now,25)==MS_NONE);
    assert(sample(&in,3,&now,100)==MS_NONE);
    assert(sample(&in,2,&now,50)==MS_NONE);
    assert(sample(&in,0,&now,25)==MS_REVEAL);
    assert(sample(&in,3,&now,1000)==MS_NONE);
    assert(sample(&in,0,&now,25)==MS_PLACE_FLAG);
    assert(sample(&in,3,&now,2990)==MS_NONE);
    assert(sample(&in,3,&now,40)==MS_EXIT);
    // Low-32-bit MTIME overflow during a single chord.
    in=(MsInput){0}; now=UINT32_MAX-MS_TICKS(200u);
    assert(sample(&in,3,&now,1000)==MS_NONE);
    assert(sample(&in,0,&now,25)==MS_PLACE_FLAG);
}
int main(void) {
    test_board(); test_input();
    puts("PASS: 8100 boards, neighbour counts, first-safe flood, flags, win, wrap, short/long/exit/wrap gestures");
    return 0;
}
