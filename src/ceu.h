// Ceu: runtime, included by the generated code, which defines
//  - CEU_TRAILS: number of trails of the program
//  - CEU_CLOCK:  only if the program awaits time (`await 1s`)

#include <stdint.h>
#include <stdbool.h>

// Events: the ones of the environment start at EVT_ENV.
enum { EVT_NONE, EVT_AWAKE, EVT_TIMER, EVT_ENV };

typedef struct {
    uint8_t evt;    // event it awaits
    uint8_t lbl;    // where it resumes
#ifdef CEU_CLOCK
    long    us;     // EVT_TIMER: time left
#endif
} Ceu_Trail;

static Ceu_Trail ceu_trails[CEU_TRAILS];
static void*     ceu_val;       // value of the current event

// Generated: runs from `lbl` until the trail awaits or terminates.
static void ceu_go (int lbl);

static void ceu_await (int trl, int evt, int lbl) {
    ceu_trails[trl].evt = evt;
    ceu_trails[trl].lbl = lbl;
}

// Runs the trails that were marked to awake, in order.
static void ceu_run (void) {
    for (int i=0; i<CEU_TRAILS; i++) {
        if (ceu_trails[i].evt == EVT_AWAKE) {
            ceu_trails[i].evt = EVT_NONE;
            ceu_go(ceu_trails[i].lbl);
        }
    }
}

// Event `evt` occurs: marks the trails first, so that a trail that awaits
// again in this reaction does not awake twice.
__attribute__((unused))
static void ceu_emit (int evt, void* val) {
    ceu_val = val;
    for (int i=0; i<CEU_TRAILS; i++) {
        if (ceu_trails[i].evt == evt) {
            ceu_trails[i].evt = EVT_AWAKE;
        }
    }
    ceu_run();
}

#ifdef CEU_CLOCK

static void ceu_await_clock (int trl, long us, int lbl) {
    ceu_trails[trl].us = us;
    ceu_await(trl, EVT_TIMER, lbl);
}

// `dt` microseconds have passed: expires the timers in order, the nearest
// first, so that the excess of one counts for the next.
static void ceu_clock (long dt) {
    while (1) {
        long min = dt;
        bool any = false;
        for (int i=0; i<CEU_TRAILS; i++) {
            if (ceu_trails[i].evt==EVT_TIMER && ceu_trails[i].us<=min) {
                min = ceu_trails[i].us;
                any = true;
            }
        }
        for (int i=0; i<CEU_TRAILS; i++) {
            if (ceu_trails[i].evt == EVT_TIMER) {
                ceu_trails[i].us -= min;
                if (ceu_trails[i].us == 0) {
                    ceu_trails[i].evt = EVT_AWAKE;
                }
            }
        }
        if (!any) {
            return;
        }
        ceu_run();
        dt -= min;
    }
}

#endif
