// Environment of the tests: no device, and a fixed sequence of events.
//  - each output prints a line, with the current time
//  - 2000ms in steps of 300ms, and a `:key` at each step

#include <stdio.h>

enum { EVT_key = EVT_ENV, EVT_tick };
enum { TAG_on = 1, TAG_key_up = 2 };
typedef struct { long n; bool v; } Ceu_key;
typedef long Ceu_tick;

static long tst_ms = 0;

static void tst_int   (long v)   { printf("%4ld int %ld\n",   tst_ms, v); }
static void tst_float (double v) { printf("%4ld float %g\n",  tst_ms, v); }
static void tst_str   (const char* v) { printf("%4ld str %s\n", tst_ms, v); }
static long tst_add   (long a, long b) { return a + b; }

typedef struct { char mode; long x, y; } Tst_Pos;
static void tst_pos_ (Tst_Pos p) { printf("%4ld pos %c %ld %ld\n", tst_ms, p.mode, p.x, p.y); }
#define tst_pos(...) tst_pos_((Tst_Pos) __VA_ARGS__)

int main (void) {
    ceu_go(0);
    for (int i=1; i<=7; i++) {
        tst_ms += 300;
#ifdef CEU_CLOCK
        ceu_clock(300000);
#endif
        long us = 300000;
        ceu_emit(EVT_tick, &us);
        Ceu_key e = { i%3, i%2 };
        ceu_emit(EVT_key, &e);
    }
    return 0;
}
