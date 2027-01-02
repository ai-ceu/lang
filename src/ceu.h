// Ceu: runtime, included by the generated code, which defines
//  - CEU_TRAILS: number of trails of the program
//  - CEU_CLOCK:  only if the program awaits time (`await 1s`)
//  - CEU_TASKS:  only if the program has tasks
//  - CEU_HEAP:   only if it has a pool with no limit
//  - CEU_AWAIT_TASK: only if it awaits a task (`await T()`)
//  - CEU_EMIT:   only if it has an `emit`
//  - CEU_REFS:   only if it has references to tasks (`loop b in birds`)
//  - CEU_WEAK:   only if it keeps references to tasks (`var b :Bird??`)
//  - CEU_SUPER:  only if it awaits an event with subtypes (`await :pin`)

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

// Events: the ones of the environment start at EVT_ENV.
enum { EVT_NONE, EVT_TIMER, EVT_POOL, EVT_TASK, EVT_BUSY, EVT_DEAD, EVT_REF, EVT_ENV };

// The trail is to run in the current reaction. An `emit` starts a reaction
// inside another, whose trails have to wait, so each level has its own mark.
#ifdef CEU_EMIT
#include <stdlib.h>
#define CEU_LVLS 16
static uint8_t ceu_lvl;
#define EVT_AWAKE (255-ceu_lvl)
#else
#define ceu_lvl 0
#define EVT_AWAKE 255
#endif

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

// `trl` of an instance that is not running, or that terminated in the current
// reaction: there may be references to it, and its memory is not reused yet.
#define CEU_FREE ((Ceu_Trl) -1)
#define CEU_DEAD ((Ceu_Trl) -2)

// Is a value of the type `T`, or of a subtype?
#define CEU_IS(tag,T) ((tag)>=EVT_##T && (tag)<=EVT_##T+CEU_SUBS_##T)

static void*     ceu_val;       // value of the current event

// Generated: runs from `lbl` until the trail awaits or terminates.
static void ceu_go (int lbl);
#ifdef CEU_SUPER
static int ceu_subs (int evt);      // number of subtypes, which come after it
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
#ifdef CEU_EMIT
static Ceu_Slot* ceu_trash;     // may be running: freed after the reaction
#endif
#ifdef CEU_REFS
static void* ceu_item (Ceu_Slot* s) {
    return s ? s+1 : NULL;
}
#endif
#endif

#ifdef CEU_WEAK
// The trail stands for the variable `ref`, a `:T??`.
static void ceu_weak (int trl, void* ref) {
    ceu_trails[trl].evt  = EVT_REF;
    ceu_trails[trl].self = ref;
}

// The task `t` ends: the references to it become `nil`.
static void ceu_nil (void* t) {
    for (int i=0; i<ceu_trails_n; i++) {
        if (ceu_trails[i].evt == EVT_REF) {
            void* p;
            memcpy(&p, ceu_trails[i].self, sizeof(p));
            if (p == t) {
                memset(ceu_trails[i].self, 0, sizeof(p));
            }
        }
    }
}

// The value of a `:T??`: a task that already terminated is `nil`.
static void* ceu_ref (void* t) {
    return (t && *(Ceu_Trl*)t<CEU_DEAD) ? t : NULL;
}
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
#ifdef CEU_WEAK
        if (ceu_trails[i].self && ceu_trails[i].self!=self && ceu_trails[i].evt!=EVT_REF) {
            ceu_nil(ceu_trails[i].self);        // the task is aborted
        }
#endif
        ceu_trails[i].evt = EVT_NONE;
#ifdef CEU_TASKS
        ceu_trails[i].self = self;
#endif
    }
}

// A branch of a `par` leaves it while it starts the others: with an `emit`, the
// one that starts may be running, and has to stop.
#ifdef CEU_EMIT
#define CEU_ABORT(trl,n,self) ceu_stop(trl,n,self)
#else
#define CEU_ABORT(trl,n,self)
#endif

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
#ifdef CEU_EMIT
        s->next = ceu_trash;
        ceu_trash = s;
#else
        free(s);
#endif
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

// An instance terminated, and its memory is free: with references, only after
// the reaction, and until then its first trail has the mark.
#ifdef CEU_REFS
static void ceu_dead (void* self) {
    Ceu_Trl* trl = self;
#ifdef CEU_WEAK
    ceu_nil(self);
#endif
    ceu_trails[*trl].evt  = EVT_DEAD;
    ceu_trails[*trl].self = self;
    *trl = CEU_DEAD;
}
#elif defined(CEU_TASKS)
#define ceu_dead(self) ((self)->trl = CEU_FREE)
#endif

// After the reaction.
static void ceu_clean (void) {
#ifdef CEU_REFS
    for (int i=0; i<ceu_trails_n; i++) {
        if (ceu_trails[i].evt == EVT_DEAD) {
            ceu_trails[i].evt = EVT_NONE;
            *(Ceu_Trl*)ceu_trails[i].self = CEU_FREE;
        }
    }
#endif
#if defined(CEU_HEAP) && defined(CEU_EMIT)
    while (ceu_trash) {
        Ceu_Slot* s = ceu_trash;
        ceu_trash = s->next;
        free(s);
    }
#endif
}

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
    if (ceu_lvl == 0) {
        ceu_clean();
    }
}

// Marks the ones of the `n` trails from `trl` that await `evt`.
static void ceu_mark (int evt, int trl, int n) {
    for (int i=trl; i<trl+n; i++) {
        int e = ceu_trails[i].evt;
#ifdef CEU_SUPER
        if (e<=evt && evt<=e+ceu_subs(e)) {
#else
        if (e == evt) {
#endif
            ceu_trails[i].evt = EVT_AWAKE;
        }
    }
}

// Event `evt` occurs: marks the trails first, so that a trail that awaits
// again in this reaction does not awake twice.
__attribute__((unused))
static void ceu_emit (int evt, void* val) {
    ceu_val = val;
    ceu_mark(evt, 0, ceu_trails_n);
    ceu_run();
}

#ifdef CEU_EMIT

// Was the code of `trl`, which was EVT_BUSY, aborted meanwhile?
static bool ceu_back (int trl) {
    if (trl<ceu_trails_n && ceu_trails[trl].evt==EVT_BUSY) {
        ceu_trails[trl].evt = EVT_NONE;
        return true;
    }
    return false;
}

#ifdef CEU_HEAP
// The instances of a pool in the heap are out of the trails of its task.
static void ceu_mark_pools (int evt, int trl, int n) {
    for (int i=trl; i<trl+n; i++) {
        if (ceu_trails[i].evt == EVT_POOL) {
            for (Ceu_Slot* s=*(Ceu_Slot**)ceu_trails[i].self; s; s=s->next) {
                ceu_mark(evt, s->trl, s->n);
                ceu_mark_pools(evt, s->trl, s->n);
            }
        }
    }
}
#endif

// `emit` in the trail `trl`, for all trails, or only the `n` ones from `to`.
// Returns false if the trail was aborted.
#define CEU_ALL -1
static bool ceu_emit_at (int trl, int evt, void* val, Ceu_Trl to, int n) {
    if (n != CEU_ALL && to >= CEU_DEAD) {
        return true;
    }
    if (ceu_lvl == CEU_LVLS) {
        abort();
    }
    void* old = ceu_val;
    ceu_val = val;
    ceu_trails[trl].evt = EVT_BUSY;
    ceu_lvl++;
    if (n == CEU_ALL) {
        ceu_mark(evt, 0, ceu_trails_n);
    } else {
        ceu_mark(evt, to, n);
#ifdef CEU_HEAP
        ceu_mark_pools(evt, to, n);
#endif
    }
    ceu_run();
    ceu_lvl--;
    ceu_val = old;
    return ceu_back(trl);
}

#endif

// The time until the next timer, or -1.
static long ceu_next (void) {
    long min = -1;
#ifdef CEU_CLOCK
    for (int i=0; i<ceu_trails_n; i++) {
        if (ceu_trails[i].evt==EVT_TIMER && (min<0 || ceu_trails[i].us<min)) {
            min = ceu_trails[i].us;
        }
    }
#endif
    return min;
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
