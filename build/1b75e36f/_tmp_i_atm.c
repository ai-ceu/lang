#include "atmos.h"


const char* atm_files[] = {
    "/tmp/i.atm",
};



static AVal atm_K[3] = { [0 ... 2] = A_NIL_INIT };

static void atm_consts_init (void) {
    atm_K[0] = a_str_lit("a", 1);
    atm_K[1] = a_str_lit("b", 1);
    atm_K[2] = a_str_lit("c", 1);
}

static AStatus atm_T0_1 (ATask* t, ATrail* tr, AKind k);
static AStatus atm_T0_2 (ATask* t, ATrail* tr, AKind k);
static AStatus atm_T0 (ATask* t, ATrail* tr, AKind k);

// line 2
static AStatus atm_T0_1 (ATask* t, ATrail* tr, AKind k) {
    AVal* L = t->L;
    AFunc* self A_UNUSED = t->proto;
    int D = t->depth;
    AStatus st = A_OK;
    int base = a_top;
    int n0 A_UNUSED = 0;
    int n1 A_UNUSED = 0;
    switch (tr->pc) {
        case 1: goto AW_1;
    }
    {
        a_depth = D + 3;
#line 3 "/tmp/i.atm"
        a_lin = 3;
        a_pushc(atm_K[0]);
        n0 = 1;
        {
            int b = a_top - n0;
            a_lin = 3;
            if ((st = a_call(atm_g_print, b)) != A_OK) goto CL_1;
            a_settop(b);
        }
        if (a_ndrop && (st = a_drop_flush(A_OK)) != A_OK) goto CL_1;
#line 4 "/tmp/i.atm"
        a_lin = 4;
        n1 = 0;
        {
            a_pay_pull(n1);
            st = A_BREAK;
            goto CL_1;
        }
        a_clr(&L[1]);
CL_1: A_UNUSED;
        a_depth = D + 3;
LW_1: ;
        if (a_orph_end(tr, &st, base)) {
            tr->pc = 1;
            return A_AWAIT;
AW_1:
            base = a_top;
            a_lin = 4;
            a_depth = D + 3;
            st = a_pin_resumed(tr);
            goto LW_1;
        }
        a_depth = D + 2;
        if (a_ndrop) st = a_drop_flush(st);
        if (st != A_OK) {
            a_settop(base);
            goto CL_0;
        }
    }
    a_pay_clear();
    a_pay_addc(L[1]);
    a_clr(&L[1]);
    goto CL_0;
CL_0:
    return st;
}

// line 5
static AStatus atm_T0_2 (ATask* t, ATrail* tr, AKind k) {
    AVal* L = t->L;
    AFunc* self A_UNUSED = t->proto;
    int D = t->depth;
    AStatus st = A_OK;
    int base = a_top;
    int n0 A_UNUSED = 0;
    switch (tr->pc) {
        case 1: goto AW_1;
    }
    {
        a_depth = D + 3;
#line 6 "/tmp/i.atm"
        a_lin = 6;
        a_pushc(atm_K[1]);
        n0 = 1;
        {
            int b = a_top - n0;
            a_lin = 6;
            if ((st = a_call(atm_g_print, b)) != A_OK) goto CL_1;
            a_ret1(&L[2], b);
        }
CL_1: A_UNUSED;
        a_depth = D + 3;
LW_1: ;
        if (a_orph_end(tr, &st, base)) {
            tr->pc = 1;
            return A_AWAIT;
AW_1:
            base = a_top;
            a_lin = 6;
            a_depth = D + 3;
            st = a_pin_resumed(tr);
            goto LW_1;
        }
        a_depth = D + 2;
        if (a_ndrop) st = a_drop_flush(st);
        if (st != A_OK) {
            a_settop(base);
            goto CL_0;
        }
    }
    a_pay_clear();
    a_pay_addc(L[2]);
    a_clr(&L[2]);
    goto CL_0;
CL_0:
    return st;
}

// line 1
static AStatus atm_T0 (ATask* t, ATrail* tr, AKind k) {
    AVal* L = t->L;
    AFunc* self A_UNUSED = t->proto;
    int D = t->depth;
    AStatus st = A_OK;
    int base = a_top;
    int n0 A_UNUSED = 0;
    switch (tr->pc) {
        case 1: goto AW_1;
        case 2: goto AW_2;
        case 3: goto AW_3;
        case 4: goto AW_4;
    }
    {
        a_depth = D + 0;
#line 1 "/tmp/i.atm"
        a_lin = 1;
        while (1) {
            {
                a_depth = D + 1;
#line 2 "/tmp/i.atm"
                a_lin = 2;
                {
                    a_depth = D + 2;
                    a_lin = 2;
                    if ((st = a_trail_spawn(t, 1)) != A_OK) goto CL_5;
                    a_lin = 5;
                    if ((st = a_trail_spawn(t, 2)) != A_OK) goto CL_5;
                    st = a_await_val(tr, a_bool(0));
                    if (st == A_AWAIT) {
                        tr->pc = 1;
                        return A_AWAIT;
AW_1:
                        base = a_top;
                        a_lin = 2;
                        a_depth = D + 2;
                        st = a_resumed(tr, k);
                    }
                    if (st != A_OK) goto CL_5;
                    a_pay_clear();
CL_5: A_UNUSED;
                    a_depth = D + 2;
LW_2: ;
                    if (a_trail_end(tr, 1, &st, base)) {
                        a_trail_doom(t, 2);
                        tr->pc = 2;
                        return A_AWAIT;
AW_2:
                        base = a_top;
                        a_lin = 2;
                        a_depth = D + 2;
                        st = a_pin_resumed(tr);
                        goto LW_2;
                    }
LW_3: ;
                    if (a_trail_end(tr, 2, &st, base)) {
                        tr->pc = 3;
                        return A_AWAIT;
AW_3:
                        base = a_top;
                        a_lin = 2;
                        a_depth = D + 2;
                        st = a_pin_resumed(tr);
                        goto LW_3;
                    }
                    a_clrs(&L[1], 2);
                    a_depth = D + 1;
                    if (a_ndrop) st = a_drop_flush(st);
                    if (st != A_OK) {
                        a_settop(base);
                        goto CL_4;
                    }
                }
CL_4: A_UNUSED;
                a_depth = D + 1;
                a_clrs(&L[1], 2);
                a_depth = D + 0;
                if (a_ndrop) st = a_drop_flush(st);
                if (st == A_BREAK) {
                    st = A_OK;
                    a_settop(base);
                    a_pay_clear();
                    goto LE_2;
                }
                if (st == A_SKIP) {
                    st = A_OK;
                    a_settop(base);
                    goto LE_3;
                }
                if (st != A_OK) {
                    a_settop(base);
                    goto CL_1;
                }
            }
LE_3: ;
        }
LE_2: ;
        if (a_ndrop && (st = a_drop_flush(A_OK)) != A_OK) goto CL_1;
#line 9 "/tmp/i.atm"
        a_lin = 9;
        a_pushc(atm_K[2]);
        n0 = 1;
        {
            int b = a_top - n0;
            a_lin = 9;
            if ((st = a_call(atm_g_print, b)) != A_OK) goto CL_1;
            a_settop(b);
        }
CL_1: A_UNUSED;
        a_depth = D + 0;
LW_4: ;
        if (a_orph_end(tr, &st, base)) {
            tr->pc = 4;
            return A_AWAIT;
AW_4:
            base = a_top;
            a_lin = 9;
            a_depth = D + 0;
            st = a_pin_resumed(tr);
            goto LW_4;
        }
        a_clrs(&L[1], 2);
        a_depth = D + -1;
        if (a_ndrop) st = a_drop_flush(st);
        if (st != A_OK) {
            a_settop(base);
            goto CL_0;
        }
    }
    goto CL_0;
CL_0:
    if (st == A_RETURN) {
        st = A_OK;
        a_task_ret(t, -1);
    }
    return st;
}

static const ATrailD atm_P0_T[] = {
    { atm_T0, -1, 1, -1, 0 },
    { atm_T0_1, 0, -1, 2, 3 },
    { atm_T0_2, 0, -1, -1, 3 },
};
static const AProto atm_P0 = { 3, 0, 1, 3, atm_P0_T, 0, NULL, 0 };

AStatus atm_main (void) {
    atm_consts_init();
    return a_main(&atm_P0);
}

void atm_free (void) {
    atm_env_quit();
    a_clrs(atm_K, 3);
}
