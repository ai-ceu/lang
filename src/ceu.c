// Ceu: compiler to C, in one pass.
//  ceu [--no-line] env.ceu file.ceu > file.c

#include <ctype.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef CEU_DIR
#define CEU_DIR "src"           // where `import` finds its files
#endif

static const char* FILE_;
static bool LINE = true;        // generates `#line`

static void error (int lin, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "%s : line %d : ", FILE_, lin);
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    exit(1);
}

///////////////////////////////////////////////////////////////////////////////
// STRINGS (never freed)
///////////////////////////////////////////////////////////////////////////////

typedef struct { char* s; size_t n; } Buf;

static void put (Buf* b, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    b->s = realloc(b->s, b->n+n+1);
    va_start(ap, fmt);
    vsnprintf(b->s+b->n, n+1, fmt, ap);
    va_end(ap);
    b->n += n;
}

static char* cat (const char* a, const char* b) {
    Buf r = {0};
    put(&r, "%s%s", a, b);
    return r.s;
}

///////////////////////////////////////////////////////////////////////////////
// LEXER
///////////////////////////////////////////////////////////////////////////////

typedef enum { T_EOF, T_ID, T_TAG, T_INT, T_FLOAT, T_CLOCK, T_STR, T_CHR, T_NAT, T_SYM } TK;

typedef struct {
    TK    tk;
    char* s;
    int   lin;
    bool  nl;       // first of its line
} Tok;

static char* P;             // input
static int   LIN = 1;
static Tok   T0, T1;        // previous, and next

static char* slice (char* a, char* b) {
    char* s = malloc(b-a+1);
    memcpy(s, a, b-a);
    s[b-a] = '\0';
    return s;
}

static void next (void) {
    static const char* SYMS[] = {       // the longest first
        "<--", "<-", "->", "=>", "==", "!=", "<=", ">=", "&&", "||", "+=", "-=",
        "*=", "/=", "{", "}", "(", ")", "[", "]", ",", ".", "=", "+", "-",
        "*", "/", "%", "<", ">", "!", "&", "@", NULL
    };
    T0 = T1;
    bool nl = (T1.s == NULL);
    while (1) {
        if (*P == '\n') {
            LIN++; P++; nl = true;
        } else if (isspace((unsigned char)*P)) {
            P++;
        } else if (P[0]==';' && P[1]==';') {
            while (*P && *P!='\n') P++;
        } else {
            break;
        }
    }
    char* a = P;
    TK tk = T_EOF;
    if (*P == '\0') {
        T1 = (Tok) { T_EOF, "end of file", LIN, true };
        return;
    } else if (isalpha((unsigned char)*P) || *P=='_') {
        while (isalnum((unsigned char)*P) || *P=='_') P++;
        tk = T_ID;
    } else if (*P==':' && isalpha((unsigned char)P[1])) {
        P++;
        while (isalnum((unsigned char)*P) || *P=='_' || (*P=='.' && isalpha((unsigned char)P[1]))) P++;
        tk = T_TAG;
    } else if (isdigit((unsigned char)*P)) {
        long n = strtol(P, &P, 10);
        tk = T_INT;
        if (*P=='.' && isdigit((unsigned char)P[1])) {
            P++;
            while (isdigit((unsigned char)*P)) P++;
            tk = T_FLOAT;
        }
        if (isalpha((unsigned char)*P)) {       // 1s  500ms
            static const struct { const char* u; long us; } US[] = {
                {"us",1}, {"ms",1000}, {"s",1000000}, {"min",60000000}, {"h",3600000000}
            };
            char* u = P;
            while (isalnum((unsigned char)*P)) P++;
            char* x = slice(u, P);
            for (size_t i=0; tk==T_INT && i<sizeof(US)/sizeof(US[0]); i++) {
                if (!strcmp(x, US[i].u)) {
                    Buf b = {0};
                    put(&b, "%ld", n*US[i].us);
                    T1 = (Tok) { T_CLOCK, b.s, LIN, nl };
                    return;
                }
            }
            error(LIN, "invalid number : %s", slice(a,P));
        }
    } else if (*P=='"' || *P=='\'') {
        char q = *P++;
        while (*P != q) {
            if (*P=='\0' || *P=='\n') {
                error(LIN, "unterminated string");
            }
            P += (*P=='\\' && P[1]!='\0') ? 2 : 1;
        }
        P++;
        tk = (q == '"') ? T_STR : T_CHR;
        if (tk==T_CHR && P-a!=3) {
            error(LIN, "expected a single character : %s", slice(a,P));
        }
    } else if (*P == '`') {                     // `...`  ```...```
        int n = 0;
        while (*P == '`') { P++; n++; }
        char* q = slice(a, P);
        char* e = strstr(P, q);
        if (e == NULL) {
            error(LIN, "unterminated native");
        }
        while (isspace((unsigned char)*P)) { LIN += (*P == '\n'); P++; }
        T1 = (Tok) { T_NAT, NULL, LIN, nl };
        char* z = (e > P) ? e : P;
        while (z>P && isspace((unsigned char)z[-1])) z--;
        T1.s = slice(P, z);
        while (P < e) { LIN += (*P == '\n'); P++; }
        P += n;
        return;
    } else {
        for (int i=0; SYMS[i]; i++) {
            size_t n = strlen(SYMS[i]);
            if (!strncmp(P, SYMS[i], n)) {
                P += n;
                tk = T_SYM;
                break;
            }
        }
        if (tk == T_EOF) {
            error(LIN, "invalid character : %c", *P);
        }
    }
    T1 = (Tok) { tk, slice(a,P), LIN, nl };
}

static bool is (const char* s) {
    return (T1.tk==T_ID || T1.tk==T_SYM) && !strcmp(T1.s, s);
}
static bool accept (const char* s) {
    if (is(s)) { next(); return true; }
    return false;
}
static void expected (const char* s) {
    error(T1.lin, "expected %s : have %s", s, T1.s);
}
static void expect (const char* s) {
    if (!accept(s)) {
        expected(s);
    }
}
static char* expect_tk (TK tk, const char* s) {
    if (T1.tk != tk) {
        expected(s);
    }
    next();
    return T0.s;
}
static char* expect_id (void) {
    static const char* KEYS[] = {
        "await", "break", "data", "else", "false", "func", "if", "import", "in",
        "loop", "on", "par", "pool", "set", "spawn", "task", "true", "until", "val", "var", "watching",
        "where", "while", "with", NULL
    };
    for (int i=0; KEYS[i]; i++) {
        if (is(KEYS[i])) {
            expected("a name");
        }
    }
    return expect_tk(T_ID, "a name");
}

///////////////////////////////////////////////////////////////////////////////
// TYPES
///////////////////////////////////////////////////////////////////////////////

typedef struct Type Type;

typedef struct { char* id; Type* type; } Field;

struct Type {
    char*  tag;         // :int  :pin
    char*  c;           // its name in C: long  Ceu_pin     NULL: has no value
    enum { PRIM, RECORD, OPAQUE, ALIAS, EMPTY, CONST, POOL } kind;
    Type*  alias;       // ALIAS, CONST: the actual type
    char*  val;         // CONST: the value in C
    Field  fs[32];      // RECORD
    int    n;
    bool   evt;
    struct Task* task;  // POOL: of its elements
    int    size;        //       0 if it is in the heap
    char*  trl;         //       its first trail
};

static Type TNIL   = { .tag=":nil",   .c="void" };
static Type TBOOL  = { .tag=":bool",  .c="bool" };
static Type TINT   = { .tag=":int",   .c="long" };
static Type TFLOAT = { .tag=":float", .c="double" };
static Type TFLAG  = { .tag=":flag",  .c="uint8_t" };      // internal
static Type TBYTES = { .tag=":bytes", .c="const char*" };

static Type* TYPES[256] = { &TNIL, &TBOOL, &TINT, &TFLOAT, &TBYTES };
static int   NTYPES = 5;

static Type* type_find (const char* tag) {
    for (int i=0; i<NTYPES; i++) {
        if (!strcmp(TYPES[i]->tag, tag)) {
            return TYPES[i];
        }
    }
    return NULL;
}

// The type of a declaration.
static Type* type (void) {
    char* tag = expect_tk(T_TAG, "a type");
    Type* t = type_find(tag);
    if (t == NULL) {
        error(T0.lin, "type %s is not declared", tag);
    }
    if (t->kind == ALIAS) {
        t = t->alias;
    }
    if (t->c == NULL) {
        error(T0.lin, "type %s has no value", tag);
    }
    return t;
}

static Type* field (Type* t, const char* id, int lin) {
    for (int i=0; t->kind==RECORD && i<t->n; i++) {
        if (!strcmp(t->fs[i].id, id)) {
            return t->fs[i].type;
        }
    }
    error(lin, "type %s has no field '%s'", t->tag, id);
    return NULL;
}

// :mouse.button.dn  -->  mouse_button_dn
static char* under (const char* s) {
    char* r = cat(s, "");
    for (char* p=r; *p; p++) if (*p == '.') *p = '_';
    return r;
}

///////////////////////////////////////////////////////////////////////////////
// VARIABLES AND FUNCTIONS
///////////////////////////////////////////////////////////////////////////////

typedef struct { char* id; char* c; bool mut; Type* type; } Var;

static Var VARS[256];       // the visible ones, the innermost last
static int NVARS = 0;
static int NDCLS = 0;       // all variables, to have unique names in C

typedef struct { char* id; char* c; char* ids[16]; Type* pars[16]; int n; Type* ret; } Func;

static Func FUNCS[256];     // from the environment
static int  NFUNCS = 0;

typedef struct Task {
    Func f;             // name and parameters
    int  trails;
    int  lbls;          // its labels are less than it
} Task;

static Task  TASKS[64];
static int   NTASKS = 0;
static Task* TASK = NULL;   // being compiled

// The output, in this order; inside a task, DCLS and CODE are its own.
static Buf HEAD, STRUCTS, DCLS, BODIES, CODE;
static int NLBLS = 1;       // `case` labels (0 is the start)
static int TRAILS = 1;      // a vector needs at least one
static bool CLOCK = false;
static bool HEAP  = false;

static Var* var_get (const char* id) {
    for (int i=NVARS-1; i>=0; i--) {
        if (!strcmp(VARS[i].id, id)) {
            return &VARS[i];
        }
    }
    return NULL;
}

static Func* func_get (const char* id) {
    for (int i=0; i<NFUNCS; i++) {
        if (!strcmp(FUNCS[i].id, id)) {
            return &FUNCS[i];
        }
    }
    return NULL;
}

static void line (Buf* b, int lin) {
    if (LINE) {
        put(b, "#line %d \"%s\"\n", lin, FILE_);
    }
}

static Var* var_add (char* id, char* c, bool mut, Type* type, int lin) {
    if (NVARS == 256) {
        error(lin, "too many variables");
    }
    VARS[NVARS] = (Var) { id, c, mut, type };
    return &VARS[NVARS++];
}

// Every variable is static, or a field of its task: its value survives an
// `await`.
static Var* var_new (char* id, bool mut, Type* type, int lin) {
    Buf c = {0};
    put(&c, "%s_%d", id, ++NDCLS);
    line(&DCLS, lin);
    put(&DCLS, "%s%s %s;\n", TASK ? "    " : "static ", type->c, c.s);
    return var_add(id, TASK ? cat("self->",c.s) : c.s, mut, type, lin);
}

///////////////////////////////////////////////////////////////////////////////
// EXPRESSIONS: the C text, and the type
//
// Precedences and arithmetic are the ones of C: an expression is copied.
// A literal inside an operation is `long`, the type `:int` (`int` has 16
// bits in AVR).
//
// `want` is the type that the context expects, or NULL: only a record
// requires it.
///////////////////////////////////////////////////////////////////////////////

typedef struct { char* s; Type* type; bool lit; } Exp;      // lit: int literal

static Exp expr (Type* want);

static bool isnum (Type* t) {
    return t==&TINT || t==&TFLOAT;
}

// `:int` is promoted to `:float`, never the opposite.
static void check (Type* to, Type* fr, int lin) {
    if (to!=fr && !(to==&TFLOAT && fr==&TINT)) {
        error(lin, "expected type %s : have %s", to->tag, fr->tag);
    }
}

static Exp expr_as (Type* to) {
    int lin = T1.lin;
    Exp e = expr(to);
    check(to, e.type, lin);
    return e;
}

// digitalRead($n)  -->  digitalRead(n)
static char* native (char* s) {
    Buf b = {0};
    put(&b, "%s", "");
    while (*s) {
        if (*s == '$') {
            char* a = ++s;
            while (isalnum((unsigned char)*s) || *s=='_') s++;
            char* id = slice(a, s);
            Var* v = var_get(id);
            if (v == NULL) {
                error(T0.lin, "variable '%s' is not declared", id);
            }
            put(&b, "%s", v->c);
        } else {
            put(&b, "%c", *s++);
        }
    }
    return b.s;
}

// `:int code`: accepts the tag, and returns the code
static char* native_tag (const char* s, char** tag) {
    const char* p = s;
    if (*p == ':') {
        while (*p && !isspace((unsigned char)*p)) p++;
    }
    *tag = slice((char*)s, (char*)p);
    while (isspace((unsigned char)*p)) p++;
    return (char*) p;
}

// ['%', x=10]  -->  (Ceu_Rect) { .mode='%', .x=10 }
// A value with no name takes the next field, and an omitted field is zero.
static Exp record (Type* want) {
    int lin = T1.lin;
    if (want==NULL || want->kind!=RECORD) {
        error(lin, want ? "unexpected record : expected type %s" : "unexpected record", want ? want->tag : "");
    }
    Buf  b = {0};
    bool set[32] = {false};
    int  pos = 0;
    accept("&");
    expect("[");
    put(&b, "(%s) {", want->c);
    while (!is("]")) {
        Field* f;
        char* p = P;
        while (*p==' ' || *p=='\t') p++;
        if (T1.tk==T_ID && p[0]=='=' && p[1]!='=' && p[1]!='>') {
            char* id = expect_id();
            field(want, id, T0.lin);
            for (f=want->fs; strcmp(f->id,id); f++);
            expect("=");
            pos = -1;
        } else {
            if (pos == -1) {
                expected("a field");
            }
            if (pos == want->n) {
                error(T1.lin, "too many values for type %s", want->tag);
            }
            f = &want->fs[pos++];
        }
        if (set[f - want->fs]) {
            error(T0.lin, "field '%s' is already set", f->id);
        }
        set[f - want->fs] = true;
        put(&b, " .%s=%s", f->id, expr_as(f->type).s);
        if (!is("]")) {
            expect(",");
            if (!is("]")) {
                put(&b, ",");
            }
        }
    }
    expect("]");
    put(&b, "%s }", (b.s[b.n-1] == '{') ? " 0" : "");
    return (Exp) { b.s, want, false };
}

static void arg (Buf* b, Func* f, int i) {
    if (i == f->n) {
        error(T1.lin, "too many arguments to '%s'", f->id);
    }
    put(b, "%s%s", i ? ", " : "", expr_as(f->pars[i]).s);
}

// x   e.v   math.pi   f(a,b)   f <- a   f &[...]   f(a) <-- b
static Exp call_or_name (bool* call) {
    int   lin = T1.lin;
    char* id  = expect_id();
    Var*  var = var_get(id);
    Buf   b   = {0};
    *call = false;

    if (var) {
        Type* t = var->type;
        put(&b, "%s", var->c);
        while (is(".") && !T1.nl) {
            next();
            char* x = expect_tk(T_ID, "a name");
            t = field(t, x, T0.lin);
            put(&b, ".%s", x);
        }
        if (!T1.nl && (is("(") || is("<-") || is("<--") || is("&"))) {
            error(lin, "'%s' is a variable, not a function", id);
        }
        return (Exp) { b.s, t, false };
    }

    bool dot = false;
    while (is(".") && !T1.nl) {
        next();
        dot = true;
        id = cat(cat(id,"."), expect_tk(T_ID,"a name"));
    }
    var = var_get(id);
    if (var) {
        return (Exp) { var->c, var->type, false };
    }
    Func* f = func_get(id);
    if (f == NULL) {
        error(lin, "%s '%s' is not declared", dot ? "function" : "variable", id);
    }

    int n = 0;
    put(&b, "%s(", f->c);
    if (is("(") && !T1.nl) {
        *call = true;
        next();
        while (!is(")")) {
            arg(&b, f, n++);
            if (!is(")")) {
                expect(",");
            }
        }
        expect(")");
    }
    if (is("<-") || is("<--") || (is("&") && !T1.nl)) {
        *call = true;
        if (!accept("<-")) accept("<--");
        arg(&b, f, n++);
    }
    if (!*call) {
        error(lin, "'%s' is a function, and must be called", id);
    }
    if (n < f->n) {
        error(lin, "too few arguments to '%s'", id);
    }
    put(&b, ")");
    return (Exp) { b.s, f->ret, false };
}

static char* operand (Exp e) {
    return e.lit ? cat(e.s,"L") : e.s;
}

static Exp prim (Type* want) {
    int lin = T1.lin;
    switch (T1.tk) {
        case T_INT:
        case T_CLOCK:
            next();
            return (Exp) { T0.s, &TINT, true };
        case T_CHR:
            next();
            return (Exp) { T0.s, &TINT, false };
        case T_FLOAT:
            next();
            return (Exp) { T0.s, &TFLOAT, false };
        case T_STR:
            next();
            return (Exp) { T0.s, &TBYTES, false };
        case T_TAG: {
            next();
            Type* t = type_find(T0.s);
            if (t==NULL || t->kind!=CONST) {
                error(lin, "tag %s has no value", T0.s);
            }
            return (Exp) { t->val, t->alias, false };
        }
        case T_NAT: {
            next();
            char* tag;
            char* s = native_tag(T0.s, &tag);
            Type* t = type_find(tag);
            if (t && t->kind==ALIAS) {
                t = t->alias;
            }
            if (t==NULL || t->c==NULL) {
                error(lin, "expected a native with a type, as `:int ...`");
            }
            Buf b = {0};
            put(&b, "(%s)", native(s));
            return (Exp) { b.s, t, false };
        }
        default:
            break;
    }
    if (is("[") || is("&")) {
        return record(want);
    } else if (is("true") || is("false")) {
        next();
        return (Exp) { T0.s, &TBOOL, false };
    } else if (accept("!")) {
        Exp e = prim(NULL);
        check(&TBOOL, e.type, lin);
        return (Exp) { cat("!",e.s), &TBOOL, false };
    } else if (accept("-")) {
        Exp e = prim(NULL);
        check(&TFLOAT, e.type, lin);
        return (Exp) { cat(e.s[0]=='-' ? "- " : "-", e.s), e.type, e.lit };
    } else if (accept("(")) {
        Exp e = expr(want);
        expect(")");
        if (!e.lit) {
            Buf b = {0};
            put(&b, "(%s)", e.s);
            e.s = b.s;
        }
        return e;
    } else if (accept("if")) {          // if c => a => b
        Exp c = expr_as(&TBOOL);
        expect("=>");
        Exp t = expr(want);
        expect("=>");
        lin = T1.lin;
        Exp f = expr(want);
        Type* tp = (t.type==&TINT && f.type==&TFLOAT) ? f.type : t.type;
        check(tp, f.type, lin);
        Buf b = {0};
        put(&b, "(%s ? %s : %s)", c.s, operand(t), operand(f));
        return (Exp) { b.s, tp, false };
    } else if (T1.tk == T_ID) {
        bool call;
        return call_or_name(&call);
    }
    expected("an expression");
    return (Exp) {0};
}

// Operators with precedence `lvl` or higher.
static Exp binary (Type* want, int lvl) {
    static const struct { const char* op; int lvl; } OPS[] = {
        {"||",1}, {"&&",2}, {"==",3}, {"!=",3}, {"<=",4}, {">=",4}, {"<",4},
        {">",4}, {"+",5}, {"-",5}, {"*",6}, {"/",6}, {"%",6}, {NULL,0}
    };
    Exp e = prim(want);
    while (!T1.nl) {
        int i = 0;
        while (OPS[i].op && !is(OPS[i].op)) i++;
        if (OPS[i].op==NULL || OPS[i].lvl<lvl) {
            break;
        }
        next();
        int   lin = T0.lin;
        int   l   = OPS[i].lvl;
        char* op  = T0.s;
        Exp   f   = binary(NULL, l+1);
        Type* a   = e.type;
        Type* b   = f.type;
        Type* t   = (l <= 4) ? &TBOOL : (a==&TFLOAT || b==&TFLOAT) ? &TFLOAT : &TINT;
        bool ok =
            (l <= 2)          ? (a==&TBOOL && b==&TBOOL) :
            !strcmp(op,"%")   ? (a==&TINT && b==&TINT)   :
            (isnum(a) && isnum(b)) ||
                (l==3 && a==b && (a==&TBOOL || a->kind==OPAQUE));
        if (!ok) {
            error(lin, "invalid operation : %s %s %s", a->tag, op, b->tag);
        }
        Buf s = {0};
        put(&s, "%s %s %s", operand(e), op, operand(f));
        e = (Exp) { s.s, t, false };
    }
    return e;
}

static Exp expr (Type* want) {
    return binary(want, 1);
}

///////////////////////////////////////////////////////////////////////////////
// STATEMENTS: generate CODE, and return the number of trails they use
//
// Inside a task, a trail is relative to the first one of its instance.
///////////////////////////////////////////////////////////////////////////////

static int  TAB  = 3;
static bool LOOP_ON = false;    // inside a `loop on`
static int  EVTS = 0;
static bool NEVER = false;      // the last statement never terminates

typedef struct Loop {           // the innermost loop
    bool brk;                   // has a `break`
    bool held;                  // which may skip the end of tasks
    struct Start* out;          // the `par` outside it
} Loop;
static Loop* LOOP = NULL;

typedef struct Start {          // the innermost `par`
    char* v;                    // variable: true while it starts its branches
    bool  brk;                  // a `break` leaves it
    struct Start* up;
} Start;
static Start* START = NULL;

static int   HOLD = 0;          // trails that the last statement keeps until the end of its block

static void out (const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char s[4096];
    if (vsnprintf(s,sizeof(s),fmt,ap) >= (int)sizeof(s)) {
        error(T0.lin, "statement is too long");
    }
    va_end(ap);
    put(&CODE, "%*s%s\n", TAB*4, "", s);
}

static int block (int trl);

static char* trail (int trl) {
    Buf b = {0};
    if (TASK == NULL) {
        put(&b, "%d", trl);
    } else if (trl == 0) {
        put(&b, "self->trl");
    } else {
        put(&b, "self->trl+%d", trl);
    }
    return b.s;
}

// :pin  :mouse.button.dn
static Type* event (void) {
    char* tag = expect_tk(T_TAG, "an event");
    Type* t = type_find(tag);
    if (t==NULL || !t->evt) {
        error(T0.lin, "event %s is not declared", tag);
    }
    return t;
}

// &[n=2]  -->  evt->n != 2 || ...      NULL: no pattern
static char* pattern (Type* evt) {
    if (T1.nl || !(is("&") || is("["))) {
        return NULL;
    }
    Buf b = {0};
    accept("&");
    expect("[");
    do {
        char* id = expect_id();
        Type* t  = field(evt, id, T0.lin);
        expect("=");
        int lin = T1.lin;
        Exp e = prim(NULL);
        check(t, e.type, lin);
        put(&b, "%s((%s*)ceu_val)->%s != %s", b.n ? " || " : "", evt->c, id, e.s);
    } while (accept(","));
    expect("]");
    return b.s;
}

// Stops the trails, and the tasks in them.
static void stop (int trl, int n) {
    if (n == 0) {
        return;
    }
    out("ceu_stop(%s, %d, %s);", trail(trl), n, TASK ? "self" : "NULL");
}

static void no_loop_on (const char* s) {
    if (LOOP_ON) {
        error(T0.lin, "unexpected `%s` inside `loop on`", s);
    }
}

static int stmt_await (int trl) {
    no_loop_on("await");
    if (T1.tk == T_TAG) {
        if (!strcmp(T1.s, ":never")) {
            next();
            out("return;");
            NEVER = true;
            return 0;
        }
        Type* evt = event();
        char* pat = pattern(evt);
        int lbl = NLBLS++;
        if (pat) {
            out("do {");
            TAB++;
        }
        out("ceu_await(%s, EVT_%s, %d); return; case %d:;", trail(trl), under(evt->tag+1), lbl, lbl);
        if (pat) {
            TAB--;
            out("} while (%s);", pat);
        }
    } else {
        CLOCK = true;
        char* us = expr_as(&TINT).s;
        int lbl = NLBLS++;
        out("ceu_await_clock(%s, %s, %d); return; case %d:;", trail(trl), us, lbl, lbl);
    }
    return 1;
}

// The body of a loop. A `break` skips the end of the body, which stops its
// tasks, so they stop after the loop.
static int body (int trl) {
    Loop  loop = { .out=START };
    Loop* old  = LOOP;
    LOOP = &loop;
    int n = block(trl);
    LOOP = old;
    out("}");
    if (loop.brk && loop.held) {
        stop(trl, n);
    }
    NEVER = !loop.brk;
    return n;
}

static int stmt_loop (int trl) {
    int lin = T0.lin;
    if (is("{")) {                      // loop { ... }
        out("while (1) {");
        return body(trl);
    }

    int   old = NVARS;
    char* id  = is("on") ? NULL : expect_id();

    if (id && accept("in")) {           // loop i in (1, 6) { ... }
        expect("(");
        char* a = expr_as(&TINT).s;
        expect(",");
        Exp b = expr_as(&TINT);
        const char* lt = "<";
        char* inc = "++";
        if (accept(",")) {
            bool neg = accept("-");
            lt  = neg ? ">" : "<";
            inc = cat(neg ? " -= " : " += ", expect_tk(T_INT,"a literal step"));
        }
        expect(")");
        if (!b.lit) {
            Var* v = var_new("end", false, &TINT, lin);
            out("%s = %s;", v->c, b.s);
            b.s = v->c;
            NVARS--;
        }
        Var* v = var_new(id, false, &TINT, lin);
        out("for (%s = %s; %s %s %s; %s%s) {", v->c, a, v->c, lt, b.s, v->c, inc);
        int n = body(trl);
        NEVER = false;
        NVARS = old;
        return n;
    }

    no_loop_on("loop on");              // loop v on :evt { ... }   loop on 1s { ... }
    expect("on");
    if (T1.tk == T_TAG) {
        Type* evt = event();
        char* pat = pattern(evt);
        int   lbl = NLBLS++;
        out("while (1) {");
        TAB++;
        out("ceu_await(%s, EVT_%s, %d); return; case %d:;", trail(trl), under(evt->tag+1), lbl, lbl);
        if (pat) {
            out("if (%s) continue;", pat);
        }
        if (id) {
            if (evt->c == NULL) {
                error(lin, "event %s has no value", evt->tag);
            }
            Var* v = var_new(id, false, evt->kind==ALIAS ? evt->alias : evt, lin);
            out("%s = *(%s*)ceu_val;", v->c, evt->c);
        }
    } else {
        if (id) {
            error(lin, "a timer has no value");
        }
        out("while (1) {");
        TAB++;
        stmt_await(trl);
    }
    TAB--;
    LOOP_ON = true;
    int n = body(trl);
    LOOP_ON = false;
    NVARS = old;
    return n ? n : 1;
}

// Leaves the loop from inside `s` and the ones outside it. While one still
// starts its branches, it is the `par` that leaves (its variable is 2).
static char* leave (Start* s) {
    Buf b = {0};
    for (; s!=LOOP->out; s=s->up) {
        if (s->v == NULL) {
            s->v = var_new("start", false, &TFLAG, T0.lin)->c;
            NVARS--;
        }
        s->brk = true;
        LOOP->held = true;
        put(&b, "if (%s) { %s = 2; return; } ", s->v, s->v);
    }
    put(&b, "break;");
    return b.s;
}

// until (c)   while (c)   break
static void stmt_break (void) {
    char* s = T0.s;
    if (LOOP == NULL) {
        error(T0.lin, "`%s` must be in a loop", s);
    }
    LOOP->brk = true;
    if (!strcmp(s, "break")) {
        out("%s", leave(START));
        NEVER = true;
    } else {
        char* c = expr_as(&TBOOL).s;
        out(!strcmp(s,"until") ? "if (%s) { %s }" : "if (!(%s)) { %s }", c, leave(START));
    }
}

// if c { ... } else { ... }
static int stmt_if (int trl) {
    out("if (%s) {", expr_as(&TBOOL).s);
    NEVER = false;
    int  n = block(trl);
    bool never = NEVER;
    NEVER = false;
    if (accept("else")) {
        out("} else {");
        int m = block(trl);
        n = (m > n) ? m : n;
    }
    NEVER = never && NEVER;
    out("}");
    return n;
}

// Each branch is a `case`, in its own trail. The first one uses the trail
// of the `par`, which never resumes.
//
// `par :any` and `par :all` rejoin at a label after the branches:
//  - :all counts the branches that terminated, and the last one proceeds
//  - :any stops the others; but if a branch terminates while the `par` still
//    starts them (its variable is true), it is the `par` that proceeds
//
// `watching P { ... }` is `par :any { await P } with { ... }`.
typedef enum { PAR, PAR_ANY, PAR_ALL, WATCHING } Par;

static int stmt_par (int trl, Par par) {
    no_loop_on(T0.s);
    int lin = T0.lin;
    if (par==PAR && T1.tk==T_TAG) {
        next();
        if (!strcmp(T0.s, ":any")) {
            par = PAR_ANY;
        } else if (!strcmp(T0.s, ":all")) {
            par = PAR_ALL;
        } else {
            error(lin, "expected :any or :all : have %s", T0.s);
        }
    }
    bool  any = (par==PAR_ANY || par==WATCHING);
    char* v   = NULL;
    char* end = NULL;
    if (par != PAR) {
        v   = var_new(any ? "any" : "all", false, any ? &TFLAG : &TINT, lin)->c;
        end = strrchr(v,'>') ? strrchr(v,'>')+1 : v;
        NVARS--;
    }
    Start start = { .v=(any ? v : NULL), .up=START };
    START = &start;
    Buf up = CODE;
    Buf brs = {0};
    int  n = 0;
    int  k = 0;             // branches
    int  lbls[256];
    int  nevers = 0;
    bool more;
    do {
        if (k == 256) {
            error(lin, "too many branches");
        }
        lbls[k] = NLBLS++;
        CODE = (Buf) {0};
        if (par==WATCHING && k==0) {
            TAB++;
            NEVER = false;
            n += stmt_await(trl);
            TAB--;
            more = true;
        } else {
            n += block(trl + n);
            more = (par != WATCHING) && accept("with");
        }
        put(&brs, "%*scase %d:\n%s", (TAB-1)*4, "", lbls[k], CODE.s ? CODE.s : "");
        k++;
        CODE = (Buf) {0};
        if (par==PAR || NEVER) {
            nevers++;
            out("return;");
        } else if (any) {
            out("if (%s) { %s = 0; return; }", v, v);
            out("goto %s;", end);
        } else {
            out("if (--%s > 0) return;", v);
            out("goto %s;", end);
        }
        put(&brs, "%s", CODE.s);
    } while (more);
    START = start.up;
    CODE  = up;
    if (par == PAR_ALL) {
        out("%s = %d;", v, k);
    }
    if (start.v) {
        out("%s = 1;", start.v);
    }
    for (int i=0; i<k; i++) {
        char* cond = cat("", "");
        if (start.v && i>0) {
            Buf c = {0};
            put(&c, start.brk ? "if (%s == 1) " : "if (%s) ", start.v);
            cond = c.s;
        }
        if (TASK) {
            out("%sceu_go_%s(self, %d);", cond, TASK->f.id, lbls[i]);
        } else {
            out("%sceu_go(%d);", cond, lbls[i]);
        }
    }
    if (start.brk) {
        out("if (%s == 2) { %s = 0; %s }", start.v, start.v, leave(START));
    }
    if (any) {
        out("if (%s) { %s = 0; return; }", v, v);
        out("goto %s;", end);
    } else {
        if (start.v) {
            out("%s = 0;", start.v);
        }
        out("return;");
    }
    NEVER = (par==PAR) || (any ? nevers==k : nevers>0);
    put(&CODE, "%s", brs.s);
    if (par != PAR) {
        put(&CODE, "%*s%s:;\n", (TAB-1)*4, "", end);
        if (any) {
            stop(trl, n);
        }
    }
    return n;
}

static void stmt_dcl (void) {
    char* kind = T0.s;
    int   lin  = T0.lin;
    if (!strcmp(kind,"pin") && (TAB!=3 || TASK)) {
        error(lin, "`pin` in an inner block is not implemented");
    }
    char* id = expect_id();
    if (is(".")) {                      // val math.pi = `:float M_PI`
        while (accept(".")) {
            id = cat(cat(id,"."), expect_tk(T_ID,"a name"));
        }
        expect("=");
        if (T1.tk != T_NAT) {
            expected("a native");
        }
        Exp e = prim(NULL);
        var_add(id, e.s, false, e.type, lin);
        return;
    }
    Type* t = (T1.tk == T_TAG) ? type() : NULL;
    expect("=");
    Exp e = t ? expr_as(t) : expr(NULL);
    if (e.type->kind == POOL) {
        error(lin, "a reference to a pool is not implemented");
    }
    if (e.type == &TNIL) {
        error(lin, "variable '%s' has no value", id);
    }
    Var* v = var_new(id, !strcmp(kind,"var"), t ? t : e.type, lin);
    out("%s = %s;", v->c, e.s);
}

static void stmt_set (void) {
    int   lin = T1.lin;
    char* id  = expect_id();
    Var*  v   = var_get(id);
    if (v == NULL) {
        error(lin, "variable '%s' is not declared", id);
    }
    if (!v->mut) {
        error(lin, "variable '%s' is immutable", id);
    }
    if (!(is("=") || is("+=") || is("-=") || is("*=") || is("/="))) {
        expected("=");
    }
    next();
    char* op = T0.s;
    if (strcmp(op,"=") && !isnum(v->type)) {
        error(lin, "invalid operation : %s %s", v->type->tag, op);
    }
    out("%s %s %s;", v->c, op, expr_as(v->type).s);
}

static void outermost (const char* s) {
    if (TAB!=3 || TASK) {
        error(T0.lin, "`%s` must be in the outermost block", s);
    }
}

// data :pin = [n :int, v :bool]    a record
// data :clock = :int               another name for a type
// data :Layer = `Pico_Layer*`      a type of C, opaque
// data :draw                       an event with no value
// data :output as `:int OUTPUT`    a tag with a value
static void stmt_data (void) {
    outermost("data");
    int   lin = T0.lin;
    char* tag = expect_tk(T_TAG, "a tag");
    if (type_find(tag) || !strcmp(tag,":never")) {
        error(lin, "type %s is already declared", tag);
    }
    Type* t = calloc(1, sizeof(Type));
    char* c = cat("Ceu_", under(tag+1));
    *t = (Type) { .tag=tag, .c=c, .evt=true };
    if (is("as")) {
        next();
        Exp e = expr(NULL);
        t->kind  = CONST;
        t->alias = e.type;
        t->val   = e.s;
        t->c     = NULL;
        t->evt   = false;
    } else if (!accept("=")) {
        t->kind = EMPTY;
        t->c    = NULL;
    } else if (accept("[")) {
        t->kind = RECORD;
        line(&HEAD, lin);
        put(&HEAD, "typedef struct {");
        do {
            if (t->n == 32) {
                error(T1.lin, "too many fields");
            }
            char* id = expect_id();
            for (int i=0; i<t->n; i++) {
                if (!strcmp(t->fs[i].id, id)) {
                    error(T0.lin, "field '%s' is already declared", id);
                }
            }
            Type* f = type();
            t->fs[t->n++] = (Field) { id, f };
            put(&HEAD, " %s %s;", f->c, id);
        } while (accept(",") && !is("]"));
        expect("]");
        put(&HEAD, " } %s;\n", c);
    } else if (T1.tk == T_NAT) {
        next();
        t->kind = OPAQUE;
        t->evt  = false;
        line(&HEAD, lin);
        put(&HEAD, "typedef %s %s;\n", T0.s, c);
    } else {
        t->kind  = ALIAS;
        t->alias = type();
        line(&HEAD, lin);
        put(&HEAD, "typedef %s %s;\n", t->alias->c, c);
    }
    if (NTYPES == 256) {
        error(lin, "too many types");
    }
    TYPES[NTYPES++] = t;
    if (t->evt) {
        if (EVTS == 256-3) {
            error(lin, "too many events");
        }
        put(&HEAD, "enum { EVT_%s = EVT_ENV+%d };\n", under(tag+1), EVTS++);
    }
}

// (y :float, speed :float)
static void params (Func* f) {
    expect("(");
    while (!is(")")) {
        if (f->n == 16) {
            error(T1.lin, "too many parameters");
        }
        f->ids[f->n]    = expect_id();
        f->pars[f->n++] = type();
        if (!is(")")) {
            expect(",");
        }
    }
    expect(")");
    expect("->");
}

// func arduino.digital.read (n :int) -> :bool { `digitalRead($n)` }
static void stmt_func (void) {
    outermost("func");
    int   lin = T0.lin;
    char* id  = expect_id();
    while (accept(".")) {
        id = cat(cat(id,"."), expect_tk(T_ID,"a name"));
    }
    if (func_get(id) || var_get(id)) {
        error(lin, "'%s' is already declared", id);
    }
    if (NFUNCS == 256) {
        error(lin, "too many functions");
    }
    Func* f   = &FUNCS[NFUNCS++];
    int   old = NVARS;
    *f = (Func) { .id=id, .c=cat("f_",under(id)) };
    params(f);
    f->ret = type();
    expect("{");
    if (T1.tk != T_NAT) {
        error(T1.lin, "`func` with a body that is not a native is not implemented");
    }
    next();
    line(&HEAD, lin);
    put(&HEAD, "static %s %s (%s", f->ret->c, f->c, f->n ? "" : "void");
    for (int i=0; i<f->n; i++) {
        put(&HEAD, "%s%s %s", i ? ", " : "", f->pars[i]->c, f->ids[i]);
        var_add(f->ids[i], f->ids[i], false, f->pars[i], lin);
    }
    put(&HEAD, ") { %s%s; }\n", f->ret==&TNIL ? "" : "return ", native(T0.s));
    expect("}");
    NVARS = old;
}

static Task* task_get (const char* id) {
    for (int i=0; i<NTASKS; i++) {
        if (!strcmp(TASKS[i].f.id, id)) {
            return &TASKS[i];
        }
    }
    return NULL;
}

// task Bird (y :float, speed :float) -> :never { ... }
//  - a struct with its parameters and variables
//  - `ceu_go_Bird`, as `ceu_go`, for an instance
//  - `ceu_spawn_Bird`, which starts an instance
static void stmt_task (void) {
    outermost("task");
    int   lin = T0.lin;
    char* id  = expect_id();
    if (task_get(id)) {
        error(lin, "task '%s' is already declared", id);
    }
    if (NTASKS == 64) {
        error(lin, "too many tasks");
    }
    Task* t = &TASKS[NTASKS];
    Func* f = &t->f;
    *t = (Task) { .f={.id=id} };
    params(f);
    bool never = !strcmp(T1.s, ":never");
    if (!never && strcmp(T1.s,":nil")) {
        error(T1.lin, "a task that returns %s is not implemented", T1.s);
    }
    next();

    Buf dcls = DCLS, code = CODE, sets = {0};
    int old = NVARS, tab = TAB, lbl = NLBLS++;
    DCLS = CODE = (Buf) {0};
    TASK = t;
    TAB  = 2;
    for (int i=0; i<f->n; i++) {
        Var* v = var_new(f->ids[i], false, f->pars[i], lin);
        put(&sets, "    %s = %s;\n", v->c, f->ids[i]);
    }
    NEVER = false;
    t->trails = block(0);
    if (!never && !NEVER) {
        TAB = 3;
        out("self->trl = CEU_FREE;");
    }
    t->lbls   = NLBLS;
    if (never && !NEVER) {
        error(lin, "task '%s' terminates : expected type :nil", id);
    }

    put(&STRUCTS, "typedef struct {\n    Ceu_Trl trl;\n%s} Ceu_task_%s;\n", DCLS.s ? DCLS.s : "", id);
    put(&BODIES, "static void ceu_go_%s (Ceu_task_%s* self, int lbl) {\n", id, id);
    put(&BODIES, "    switch (lbl) {\n        case %d:\n            ;\n%s    }\n}\n\n", lbl, CODE.s ? CODE.s : "");
    put(&BODIES, "static void ceu_spawn_%s (Ceu_task_%s* self, int trl", id, id);
    for (int i=0; i<f->n; i++) {
        put(&BODIES, ", %s %s", f->pars[i]->c, f->ids[i]);
    }
    put(&BODIES, ") {\n    self->trl = trl;\n%s", sets.s ? sets.s : "");
    put(&BODIES, "    ceu_stop(trl, %d, self);\n    ceu_go_%s(self, %d);\n}\n\n", t->trails, id, lbl);

    DCLS = dcls; CODE = code; NVARS = old; TAB = tab; TASK = NULL;
    NEVER = false;
    NTASKS++;
}

// pool birds :Bird[5]      a vector of instances, and their trails
// pool birds :Bird[]       a list in the heap, and a trail that stands for it
static int stmt_pool (int trl) {
    int   lin = T0.lin;
    char* id  = expect_id();
    char* tag = expect_tk(T_TAG, "a type");
    Task* t   = task_get(tag+1);
    if (t == NULL) {
        error(lin, "task '%s' is not declared", tag+1);
    }
    Type* p = calloc(1, sizeof(Type));
    *p = (Type) { .tag=cat(tag,"[]"), .kind=POOL, .task=t, .trl=trail(trl) };
    expect("[");
    if (T1.tk == T_INT) {
        next();
        p->size = atoi(T0.s);
        if (p->size == 0) {
            error(lin, "a pool of size 0");
        }
    }
    expect("]");
    Buf c = {0};
    put(&c, "%s_%d", id, ++NDCLS);
    line(&DCLS, lin);
    put(&DCLS, TASK ? "    " : "static ");
    if (p->size) {
        put(&DCLS, "Ceu_task_%s %s[%d];\n", t->f.id, c.s, p->size);
    } else {
        HEAP = true;
        put(&DCLS, "Ceu_Slot* %s;\n", c.s);
    }
    char* v = TASK ? cat("self->",c.s) : c.s;
    var_add(id, v, false, p, lin);
    if (p->size) {
        out("for (int i=0; i<%d; i++) %s[i].trl = CEU_FREE;", p->size, v);
        return p->size * t->trails;
    } else {
        out("ceu_pool(%s, &%s);", p->trl, v);
        return 1;
    }
}

// spawn Bird(0.33, 0.15)           the memory is static, or in the parent task
// spawn @birds Bird(0.33, 0.15)    does nothing if the pool is full
static int stmt_spawn (int trl) {
    int   lin  = T0.lin;
    Type* pool = NULL;
    char* v    = NULL;
    if (accept("@")) {
        char* p = expect_id();
        Var*  x = var_get(p);
        if (x==NULL || x->type->kind!=POOL) {
            error(lin, "pool '%s' is not declared", p);
        }
        pool = x->type;
        v    = x->c;
    }
    char* id = expect_id();
    Task* t  = task_get(id);
    if (t == NULL) {
        error(lin, "task '%s' is not declared", id);
    }
    if (pool && pool->task!=t) {
        error(lin, "expected task '%s' : have '%s'", pool->task->f.id, id);
    }
    Buf b = {0};
    put(&b, "%s", "");
    expect("(");
    int n = 0;
    while (!is(")")) {
        Buf a = {0};
        arg(&a, &t->f, n++);
        put(&b, ", %s", a.s + (n>1 ? 2 : 0));
        if (!is(")")) {
            expect(",");
        }
    }
    expect(")");
    if (n < t->f.n) {
        error(lin, "too few arguments to '%s'", id);
    }
    if (pool == NULL) {
        Buf c = {0};
        put(&c, "%s_%d", id, ++NDCLS);
        line(&DCLS, lin);
        put(&DCLS, "%sCeu_task_%s %s;\n", TASK ? "    " : "static ", id, c.s);
        out("ceu_spawn_%s(&%s%s, %s%s);", id, TASK ? "self->" : "", c.s, trail(trl), b.s);
        return t->trails;
    } else if (pool->size) {
        out("for (int i=0; i<%d; i++) {", pool->size);
        out("    if (%s[i].trl == CEU_FREE) {", v);
        out("        ceu_spawn_%s(&%s[i], %s+i*%d%s);", id, v, pool->trl, t->trails, b.s);
        out("        break;");
        out("    }");
        out("}");
    } else {
        out("{");
        out("    Ceu_Slot* slot = ceu_slot(&%s, sizeof(Ceu_task_%s), %d);", v, id, t->trails);
        out("    if (slot) ceu_spawn_%s((Ceu_task_%s*)(slot+1), slot->trl%s);", id, id, b.s);
        out("}");
    }
    return 0;
}

// `C statements`   `:prelude C declarations`
static void stmt_native (void) {
    char* tag;
    char* s = native_tag(T0.s, &tag);
    if (!strcmp(tag, ":prelude")) {
        outermost(":prelude");
        line(&HEAD, T0.lin);
        put(&HEAD, "%s\n", s);
    } else if (*tag) {
        error(T0.lin, "invalid native : %s", tag);
    } else {
        out("%s;", native(s));
    }
}

static int stmt_one (int trl) {
    line(&CODE, T1.lin);
    NEVER = false;
    if (accept("await")) {
        return stmt_await(trl);
    } else if (accept("loop")) {
        return stmt_loop(trl);
    } else if (accept("if")) {
        return stmt_if(trl);
    } else if (accept("par")) {
        return stmt_par(trl, PAR);
    } else if (accept("watching")) {
        return stmt_par(trl, WATCHING);
    } else if (accept("until") || accept("while") || accept("break")) {
        stmt_break();
    } else if (accept("val") || accept("var") || accept("pin")) {
        stmt_dcl();
    } else if (accept("set")) {
        stmt_set();
    } else if (accept("data")) {
        stmt_data();
    } else if (accept("func")) {
        stmt_func();
    } else if (T1.tk == T_NAT) {
        next();
        stmt_native();
    } else if (accept("task")) {
        stmt_task();
    } else if (accept("pool")) {
        int n = stmt_pool(trl);
        HOLD = n;
        return n;
    } else if (accept("spawn")) {
        int n = stmt_spawn(trl);
        HOLD = n;
        return n;
    } else if (T1.tk == T_ID) {
        int   lin = T1.lin;
        bool  call;
        char* s   = call_or_name(&call).s;
        if (!call) {
            error(lin, "expected a statement");
        }
        out("%s;", s);
    } else {
        expected("a statement");
    }
    return 0;
}

// s where { y = a ; z = b }        declares the names before the statement
static int stmt (int trl) {
    struct { char* p; int lin; Tok t0, t1; } old = { P, LIN, T0, T1 }, end;
    int depth = 0;
    do {                                // searches for the `where`
        if (is("{") || is("(") || is("[")) depth++;
        if (is("}") || is(")") || is("]")) depth--;
        next();
    } while (T1.tk!=T_EOF && depth>=0 && !(depth==0 && (T1.nl || is("where") || is("}"))));
    bool where = (depth==0 && !T1.nl && is("where"));
    int  v0 = NVARS;
    if (where) {
        line(&CODE, T1.lin);
        next();
        expect("{");
        while (!is("}")) {
            if (!T1.nl && strcmp(T0.s,"{")) {
                expected("a new line");
            }
            T0.s = "val";
            stmt_dcl();
        }
        expect("}");
    }
    int v1 = NVARS;
    end.p = P; end.lin = LIN; end.t0 = T0; end.t1 = T1;
    P = old.p; LIN = old.lin; T0 = old.t0; T1 = old.t1;

    HOLD = 0;
    int n = stmt_one(trl);
    if (where) {
        if (!is("where")) {
            expected("where");
        }
        P = end.p; LIN = end.lin; T0 = end.t0; T1 = end.t1;
        memmove(&VARS[v0], &VARS[v1], (NVARS-v1)*sizeof(Var));
        NVARS -= v1-v0;
    }
    return n;
}

// The tasks of a block keep their trails up to its end, which stops them.
static int stmts (int trl) {
    int max = 0;
    int cur = trl;
    while (T1.tk!=T_EOF && !is("}")) {
        if (!T1.nl && strcmp(T0.s,"{")) {
            expected("a new line");
        }
        HOLD = 0;
        int n = stmt(cur);
        int hold = HOLD;
        HOLD = 0;
        if (cur-trl+n > max) {
            max = cur-trl+n;
        }
        cur += hold;
    }
    if (cur>trl && !NEVER) {
        stop(trl, cur-trl);
    }
    if (cur>trl && LOOP) {
        LOOP->held = true;
    }
    return max;
}

static int block (int trl) {
    int old = NVARS;
    expect("{");
    TAB++;
    int n = stmts(trl);
    TAB--;
    expect("}");
    NVARS = old;
    return n;
}

///////////////////////////////////////////////////////////////////////////////

static char* read_all (const char* path) {
    FILE* f = fopen(path, "rb");
    if (f == NULL) {
        fprintf(stderr, "ceu : cannot open '%s'\n", path);
        exit(1);
    }
    Buf b = {0};
    char s[4096];
    size_t n;
    put(&b, "%s", "");
    while ((n = fread(s,1,sizeof(s)-1,f)) > 0) {
        s[n] = '\0';
        put(&b, "%s", s);
    }
    fclose(f);
    return b.s;
}

// Compiles a file, after its imports, which are in `src/`.
static void file (const char* path) {
    const char* old_file = FILE_;
    char*  old_p   = P;
    int    old_lin = LIN;
    Tok    old_0 = T0, old_1 = T1;
    FILE_ = path;
    P     = read_all(path);
    LIN   = 1;
    T0 = T1 = (Tok) {0};
    next();
    while (accept("import")) {
        static char* IMPS[16];
        static int   NIMPS = 0;
        char* id = expect_id();
        int i = 0;
        while (i<NIMPS && strcmp(IMPS[i],id)) i++;
        if (i == NIMPS) {
            if (NIMPS == 16) {
                error(T0.lin, "too many imports");
            }
            IMPS[NIMPS++] = id;
            file(cat(cat(CEU_DIR "/", id), ".ceu"));
        }
    }
    int n = stmts(0);
    if (n > TRAILS) {
        TRAILS = n;
    }
    if (T1.tk != T_EOF) {
        expected("a statement");
    }
    FILE_ = old_file; P = old_p; LIN = old_lin; T0 = old_0; T1 = old_1;
}

int main (int argc, char** argv) {
    int n = 0;
    for (int i=1; i<argc; i++) {
        if (!strcmp(argv[i], "--no-line")) {
            LINE = false;
        } else if (argv[i][0] == '-') {
            n = 0;
            break;
        } else {
            n++;
        }
    }
    if (n == 0) {
        fprintf(stderr, "usage: ceu [--no-line] env.ceu file.ceu > file.c\n");
        return 1;
    }
    for (int i=1; i<argc; i++) {
        if (argv[i][0] != '-') {
            file(argv[i]);
        }
    }
    if (NLBLS > 256) {
        fprintf(stderr, "ceu : too many awaits\n");
        return 1;
    }

    if (CLOCK) {
        printf("#define CEU_CLOCK\n");
    }
    if (TRAILS > 254) {
        fprintf(stderr, "ceu : too many trails\n");
        return 1;
    }
    if (HEAP) {
        printf("#define CEU_HEAP\n");
    }
    if (NTASKS > 0) {
        printf("#define CEU_TASKS\n");
    }
    printf("#define CEU_TRAILS %d\n", TRAILS);
    printf("#include \"ceu.h\"\n\n%s\n", HEAD.s ? HEAD.s : "");
    printf("%s\n", STRUCTS.s ? STRUCTS.s : "");
    printf("%s\n", DCLS.s ? DCLS.s : "");
    if (NTASKS > 0) {
        printf("%sstatic void ceu_go_task (void* self, int lbl) {\n", BODIES.s);
        for (int i=0; i<NTASKS; i++) {
            printf("    if (lbl < %d) { ceu_go_%s(self, lbl); return; }\n", TASKS[i].lbls, TASKS[i].f.id);
        }
        printf("}\n\n");
    }
    printf("static void ceu_go (int lbl) {\n    switch (lbl) {\n        case 0:\n            ;\n");
    printf("%s    }\n}\n", CODE.s ? CODE.s : "");
    return 0;
}
