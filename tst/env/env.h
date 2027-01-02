// Environment of the tests: no device, and a fixed sequence of events.
//  - each output prints a line, with the current time
//  - steps of 300ms up to 2100ms, and a `:tick`, a `:key`, and a `:btn` at each

#include <stdio.h>

static long tst_ms = 0;
static int  tst_i  = 0;

static long tst_sleep (void) {
    tst_ms += 300;
    tst_i++;
    return 300000;
}

static bool tst_step (void) {
    int i = tst_i;
    long us = 300000;
    ceu_emit(EVT_tick, &us);
    Ceu_key e = { i%3, i%2 };
    ceu_emit(EVT_key, &e);
#define BTN(evt,n) if (n == 2-i%2) { Ceu_btn b = { evt, i<4 }; ceu_emit(evt, &b); }
    CEU_AWAITS_btn(BTN)
    return i == 7;
}
