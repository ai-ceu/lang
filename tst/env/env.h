// Environment of the tests: no device, and a fixed sequence of events.
//  - each output prints a line, with the current time
//  - 2000ms in steps of 300ms, and a `:key` at each step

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
    }
    return 0;
}
