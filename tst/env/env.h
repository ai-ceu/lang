// Environment of the tests: no device, and a fixed sequence of events.
//  - each output prints a line, with the current time
//  - 2000ms in steps of 300ms, and a `:key` and a `:btn` at each step

#include <stdio.h>

static long tst_ms = 0;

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
#define BTN(evt,n) if (n == 2-i%2) { Ceu_btn b = { n, i<4 }; ceu_emit(evt, &b); }
        CEU_AWAITS_btn(BTN)
    }
    return 0;
}
