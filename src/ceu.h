// Ceu: runtime, included by the generated code, which defines
//  - CEU_TRAILS: number of trails of the program
//  - CEU_CLOCK:  only if the program awaits time (`await 1s`)
//  - CEU_TASKS:  only if the program has tasks
//  - CEU_HEAP:   only if it has a pool with no limit
//  - CEU_AWAIT_TASK: only if it awaits a task (`await T()`)
//  - CEU_SUPER:  only if it awaits an event with subtypes (`await :pin`)

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

// Events: the ones of the environment start at EVT_ENV.
enum { EVT_NONE, EVT_AWAKE, EVT_TIMER, EVT_POOL, EVT_TASK, EVT_ENV };

typedef struct {
    uint8_t evt;    // event it awaits
    uint8_t lbl;    // where it resumes
#ifdef CEU_CLOCK
    long    us;     // EVT_TIMER: time left
#endif
#ifdef CEU_TASKS
    void*   self;   // instance of a task, or NULL
#endif
} Ceu_Trail;

#ifdef CEU_HEAP
#include <stdlib.h>
#include <string.h>
static Ceu_Trail  ceu_trails_0[CEU_TRAILS];
static Ceu_Trail* ceu_trails  = ceu_trails_0;   // it grows
static int        ceu_trails_n = CEU_TRAILS;
typedef uint16_t  Ceu_Trl;
#else
static Ceu_Trail ceu_trails[CEU_TRAILS];
#define ceu_trails_n CEU_TRAILS
typedef uint8_t  Ceu_Trl;
#endif

#define CEU_FREE ((Ceu_Trl) -1)     // `trl` of an instance that is not running

static void*     ceu_val;       // value of the current event

// Generated: runs from `lbl` until the trail awaits or terminates.
static void ceu_go (int lbl);
#ifdef CEU_SUPER
static int ceu_super (int evt);     // :pin.2  -->  :pin
#endif
#ifdef CEU_TASKS
static void ceu_go_task (void* self, int lbl);

#endif

#ifdef CEU_HEAP
typedef struct Ceu_Slot {       // the instance comes after it
    struct Ceu_Slot* next;
    Ceu_Trl trl;
    Ceu_Trl n;                  // number of trails
} Ceu_Slot;
static void ceu_pool_free (Ceu_Slot** pool);
#endif

// The `n` trails from `trl` stop, and now belong to `self`: an instance that
// starts, or the parent of the ones that are aborted.
__attribute__((unused))
static void ceu_stop (int trl, int n, void* self) {
    (void) self;
    for (int i=trl; i<trl+n; i++) {
#ifdef CEU_HEAP
        if (ceu_trails[i].evt == EVT_POOL) {
            ceu_pool_free(ceu_trails[i].self);
        }
#endif
        ceu_trails[i].evt = EVT_NONE;
#ifdef CEU_TASKS
        ceu_trails[i].self = self;
#endif
    }
}

#ifdef CEU_HEAP

// The trail `trl` stands for the pool: when it stops, so do the instances.
static void ceu_pool (int trl, Ceu_Slot** pool) {
    *pool = NULL;
    ceu_trails[trl].evt  = EVT_POOL;
    ceu_trails[trl].self = pool;
}

static void ceu_pool_free (Ceu_Slot** pool) {
    while (*pool) {
        Ceu_Slot* s = *pool;
        *pool = s->next;
        ceu_stop(s->trl, s->n, NULL);
        free(s);
    }
}

// A slot that is free, or a new one at the end of the pool, with `n` trails
// that belong to no instance, or at the end of the vector.
static Ceu_Slot* ceu_slot (Ceu_Slot** pool, size_t size, int n) {
    while (*pool) {
        if (*(Ceu_Trl*)(*pool+1) == CEU_FREE) {
            return *pool;
        }
        pool = &(*pool)->next;
    }
    int trl = CEU_TRAILS;
    for (int i=trl; i<ceu_trails_n && i<trl+n; i++) {
        if (ceu_trails[i].self) {
            trl = i + 1;
        }
    }
    if (trl+n > ceu_trails_n) {
        size_t old = ceu_trails_n * sizeof(Ceu_Trail);
        size_t new = (trl+n) * sizeof(Ceu_Trail);
        if (trl+n >= CEU_FREE) {
            return NULL;
        }
        void* v = realloc(ceu_trails==ceu_trails_0 ? NULL : ceu_trails, new);
        if (v == NULL) {
            return NULL;
        }
        if (ceu_trails == ceu_trails_0) {
            memcpy(v, ceu_trails_0, old);
        }
        memset((char*)v+old, 0, new-old);
        ceu_trails   = v;
        ceu_trails_n = trl + n;
    }
    Ceu_Slot* s = malloc(sizeof(Ceu_Slot) + size);
    if (s) {
        *s = (Ceu_Slot) { NULL, trl, n };
        *pool = s;
    }
    return s;
}

#endif

static void ceu_await (int trl, int evt, int lbl) {
    ceu_trails[trl].evt = evt;
    ceu_trails[trl].lbl = lbl;
}

// A task terminated: awakes who awaits it, in the trail after the ones of the
// task. Another task may have that trail: who awaits tests its own.
#ifdef CEU_AWAIT_TASK
static void ceu_end (int trl) {
    if (trl<ceu_trails_n && ceu_trails[trl].evt==EVT_TASK) {
        ceu_trails[trl].evt = EVT_AWAKE;
    }
}
#else
#define ceu_end(trl)
#endif

// Runs the trails that were marked to awake, in order.
static void ceu_run (void) {
    for (int i=0; i<ceu_trails_n; i++) {
        if (ceu_trails[i].evt == EVT_AWAKE) {
            ceu_trails[i].evt = EVT_NONE;
#ifdef CEU_TASKS
            if (ceu_trails[i].self) {
                ceu_go_task(ceu_trails[i].self, ceu_trails[i].lbl);
                continue;
            }
#endif
            ceu_go(ceu_trails[i].lbl);
        }
    }
}

// Event `evt` occurs: marks the trails first, so that a trail that awaits
// again in this reaction does not awake twice.
__attribute__((unused))
static void ceu_emit (int evt, void* val) {
    ceu_val = val;
    for (int i=0; i<ceu_trails_n; i++) {
        if (ceu_trails[i].evt == evt) {
            ceu_trails[i].evt = EVT_AWAKE;
        }
#ifdef CEU_SUPER
        int sup = ceu_super(evt);
        if (sup!=EVT_NONE && ceu_trails[i].evt==sup) {
            ceu_trails[i].evt = EVT_AWAKE;
        }
#endif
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
        for (int i=0; i<ceu_trails_n; i++) {
            if (ceu_trails[i].evt==EVT_TIMER && ceu_trails[i].us<=min) {
                min = ceu_trails[i].us;
                any = true;
            }
        }
        for (int i=0; i<ceu_trails_n; i++) {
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
