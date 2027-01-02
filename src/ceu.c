// Ceu: compiler to C, in one pass, which then calls the C compiler.
//  ceu --env=<dir> prog.ceu                builds build/prog
//  ceu --env=<dir> --emit=c prog.ceu       only prints the C

#include <ctype.h>
#include <glob.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifndef CEU_DIR
#define CEU_DIR "src"           // ceu.h, and the files of `import`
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

typedef enum { T_EOF, T_ID, T_TAG, T_INT, T_FLOAT, T_CLOCK, T_STR, T_CHR, T_NAT, T_LBL, T_SYM } TK;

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
        "<--", "<-", "->", "=>", "==", "!=", "!~", "<=", ">=", "&&", "||", "+=", "-=",
        "*=", "//=", "//", "/=", "{", "}", "(", ")", "[", "]", ",", ".", "=", "+", "-",
        "*", "/", "%", "<", ">", "!", "&", "@", "~~", "??", "?", NULL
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
        } else if (*P == ';') {                 // as a new line
            P++; nl = true;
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
    } else if (*P==':' && isalnum((unsigned char)P[1])) {
        P++;
        while (isalnum((unsigned char)*P) || *P=='_' || (*P=='.' && isalnum((unsigned char)P[1]))) P++;
        tk = T_TAG;
    } else if (P[0]==':' && P[1]==':') {        // ::x::
        P += 2;
        while (isalnum((unsigned char)*P) || *P=='_') P++;
        if (P==a+2 || P[0]!=':' || P[1]!=':') {
            error(LIN, "invalid label : expected `::x::`");
        }
        P += 2;
        tk = T_LBL;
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
        "await", "break", "copy", "else", "emit", "false", "func", "goto", "if", "ifs", "import", "in",
        "loop", "match", "nil", "on", "own", "par", "pool", "return", "set", "spawn", "task", "true", "type", "until", "val", "var", "watching",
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

typedef struct {
    char* id;
    Type* type;
    char  word;         // see `word`
    char* def;          // default value in C, or NULL
    char* c;            // from the value in C: x   _Circle.r
} Field;

// A type with subtypes, as `type :Shape = [x :int] { :Circle = [r :int] }`, is
// a single `struct` in C, with a tag, and a union of what each subtype adds:
//
//      typedef struct { uint8_t tag; long x; union { struct { long r; } _Circle; }; } Ceu_Shape;
//
// The tag is the number of the event, `EVT_Shape_Circle`, and the subtypes of a
// type come right after it.
struct Type {
    char*  tag;         // :int  :pin.2
    char*  c;           // its name in C: long  Ceu_pin     NULL: has no value
    enum { PRIM, RECORD, OPAQUE, NEW, EMPTY, CONST, POOL, TASKREF, OPT } kind;
    Type*  alias;       // NEW, CONST: the actual type      RECORD: the same, or NULL
                        // OPT: `:T` of `:T?`
    bool   weak;        // OPT: `:T??`, which becomes `nil` when the task terminates
    bool   has;         //      `struct { bool has; T v; }`, as `T` has no spare value for `nil`
    char*  val;         // CONST, or a subtype: the value in C, or NULL
    Field  fs[32];      // RECORD: with the ones of the supertypes
    int    n, n0;       //         and the first one that is its own
    Type*  root;        // has subtypes, or is one: the outermost type
    Type*  up;          // the supertype, or NULL
    char*  path;        // of what it adds: _Circle.
    char*  pay;         // NEW in a hierarchy: path of the value: v  _wheel.v
    bool   parent;      // is declared with `{ ... }`: only its subtypes have a value
    bool   comp;        // root: has a record
    bool   eq;          // has a function that compares the content
    bool   tuple;       // RECORD: its fields are 0, 1, ...
    bool   evt;
    bool   used;        // event that the program awaits
    char   num;         // number: 'i', 'u', 'f'
    int    min, max;    //  its bits, which may depend on the target
    struct Task* task;  // POOL: of its elements    TASKREF
    int    size;        //       0 if it is in the heap     root: 1 if it is closed
    char*  trl;         //       its first trail
};

static Type TNIL   = { .tag=":nil",   .c="void" };
static Type TBOOL  = { .tag=":bool",  .c="bool" };
static Type TINT   = { .tag=":int",   .c="long",   .num='i', .min=32, .max=64 };
static Type TFLOAT = { .tag=":float", .c="double", .num='f', .min=32, .max=64 };
static Type TFLAG  = { .tag=":flag",  .c="uint8_t" };      // internal
static Type TBYTES = { .tag=":bytes", .c="const char*" };

static Type NUMS[] = {
    { .tag=":uint",  .c="unsigned long", .num='u', .min=32, .max=64 },
    { .tag=":i8",    .c="int8_t",    .num='i', .min=8,  .max=8  },
    { .tag=":i16",   .c="int16_t",   .num='i', .min=16, .max=16 },
    { .tag=":i32",   .c="int32_t",   .num='i', .min=32, .max=32 },
    { .tag=":i64",   .c="int64_t",   .num='i', .min=64, .max=64 },
    { .tag=":isize", .c="ptrdiff_t", .num='i', .min=16, .max=64 },
    { .tag=":u8",    .c="uint8_t",   .num='u', .min=8,  .max=8  },
    { .tag=":u16",   .c="uint16_t",  .num='u', .min=16, .max=16 },
    { .tag=":u32",   .c="uint32_t",  .num='u', .min=32, .max=32 },
    { .tag=":u64",   .c="uint64_t",  .num='u', .min=64, .max=64 },
    { .tag=":usize", .c="size_t",    .num='u', .min=16, .max=64 },
    { .tag=":f32",   .c="float",     .num='f', .min=32, .max=32 },
    { .tag=":f64",   .c="double",    .num='f', .min=64, .max=64 },
};
enum { NNUMS = sizeof(NUMS)/sizeof(NUMS[0]) };

static Type* TYPES[256] = { &TNIL, &TBOOL, &TINT, &TFLOAT, &TBYTES };
static int   NTYPES = 5;

static Type* type_find (const char* tag) {
    if (!strcmp(tag,":char") || !strcmp(tag,":byte")) {
        tag = ":u8";
    }
    for (int i=0; i<NTYPES; i++) {
        if (!strcmp(TYPES[i]->tag, tag)) {
            return TYPES[i];
        }
    }
    for (int i=0; i<NNUMS; i++) {
        if (!strcmp(NUMS[i].tag, tag)) {
            return &NUMS[i];
        }
    }
    return NULL;
}

static Type* tuple (void);
static Type* opt_type (Type* t, bool weak, int lin);
static Type* task_ref (const char* tag);

// The type of a declaration.
static Type* type_base (void) {
    if (accept("(")) {
        return tuple();
    }
    char* tag = expect_tk(T_TAG, "a type");
    Type* t = type_find(tag);
    if (t == NULL) {
        t = task_ref(tag);
    }
    if (t == NULL) {
        error(T0.lin, "type %s is not declared", tag);
    }
    if (t->c == NULL) {
        error(T0.lin, "type %s has no value", tag);
    }
    return t;
}

// :int   :int?   :Bird??
static Type* type (void) {
    int   lin = T1.lin;
    Type* t   = type_base();
    if (!T1.nl && (is("?") || is("??"))) {
        next();
        t = opt_type(t, !strcmp(T0.s,"??"), lin);
    }
    return t;
}

// Is a compound value, which is only used by reference?
static bool compound (Type* t) {
    if (t->kind == OPT) {
        return compound(t->alias);
    }
    return t->root ? t->root->comp : t->kind==RECORD;
}

// Has a field which is a reference?
static bool refers (Type* t) {
    for (int k=0; compound(t) && k<NTYPES; k++) {
        Type* x = TYPES[k];
        for (int i=0; (x==t || (t->root && x->root==t->root)) && i<x->n; i++) {
            if (x->fs[i].word=='v' || x->fs[i].word=='r' || refers(x->fs[i].type)) {
                return true;
            }
        }
    }
    return false;
}

// Is `t` the type `up`, or a subtype of it?
static bool sub (Type* up, Type* t) {
    while (t && t!=up) {
        t = t->up;
    }
    return t != NULL;
}

// `own`, `val`, or `var`: where is the memory of a compound value? 0: no word
static char word (void) {
    return accept("own") ? 'o' : accept("val") ? 'v' : accept("var") ? 'r' : 0;
}

static void check_word (char w, Type* t, const char* what, int lin) {
    if (w=='o' && t->kind==OPT && compound(t)) {
        error(lin, "`own` of type %s is not implemented", t->tag);
    }
    if (compound(t) && w==0) {
        error(lin, "%s of type %s requires `own` or `val`", what, t->tag);
    }
    if (!compound(t) && w=='o') {
        error(lin, "%s of type %s has no `own`", what, t->tag);
    }
}

static void type_add (Type* t, int lin);
static void type_mark (Type* t);

// `:T?` and `:T??`: a reference and a tag have a spare value for `nil`.
static Type* opt_type (Type* t, bool weak, int lin) {
    if (weak && t->kind!=TASKREF) {
        error(lin, "`??` is only for a reference to a task : have %s", t->tag);
    }
    if (t->kind==OPT || t==&TNIL || t->kind==POOL || t->c==NULL) {
        error(lin, "%s has no optional", t->tag);
    }
    char* tag = cat(t->tag, weak ? "??" : "?");
    Type* o   = type_find(tag);
    if (o) {
        return o;
    }
    o = calloc(1, sizeof(Type));
    *o = (Type) { .tag=tag, .c=t->c, .kind=OPT, .alias=t, .weak=weak, .path="" };
    o->has = !(compound(t) || t->root || t->kind==TASKREF || t==&TBYTES);
    if (o->has) {
        static int k = 0;
        Buf c = {0};
        put(&c, "Ceu_opt_%d", ++k);
        o->c = c.s;
    }
    type_add(o, lin);
    type_mark(o);
    return o;
}

// `:Bird` and `:Bird?`, which are only valid until control is yielded.
static bool in_hand (Type* t) {
    return t->kind==TASKREF || (t->kind==OPT && t->alias->kind==TASKREF && !t->weak);
}

// The number of `:T??` in the memory of a value.
static int weaks (Type* t) {
    int n = (t->kind==OPT && t->weak);
    for (int i=0; i<t->n; i++) {
        n += (t->fs[i].word=='v' || t->fs[i].word=='r') ? 0 : weaks(t->fs[i].type);
    }
    return n;
}

// The type of a field, or of a parameter of a task, which lasts.
static void check_last (Type* t, const char* what, int lin) {
    if (in_hand(t)) {
        error(lin, "%s with a reference to a task must be of type `:T??` : have %s", what, t->tag);
    }
}

// The type `(:int, own :Pos)`: two with the same fields are the same type.
static Type* tuple_type (Field* fs, int n, int lin) {
    Buf b = {0};
    for (int i=0; i<n; i++) {
        char w = fs[i].word;
        put(&b, "%s%s%s", i ? ", " : "(", w=='o' ? "own " : w=='v' ? "val " : w=='r' ? "var " : "", fs[i].type->tag);
    }
    put(&b, ")");
    Type* t = type_find(b.s);
    if (t) {
        return t;
    }
    t = calloc(1, sizeof(Type));
    *t = (Type) { .tag=b.s, .kind=RECORD, .tuple=true, .path="", .n=n };
    static int k = 0;
    Buf c = {0};
    put(&c, "Ceu_tuple_%d", ++k);
    t->c = c.s;
    for (int i=0; i<n; i++) {
        Buf id = {0};
        put(&id, "_%d", i);
        t->fs[i] = (Field) { id.s+1, fs[i].type, fs[i].word, NULL, id.s };
    }
    type_add(t, lin);
    type_mark(t);
    return t;
}

// :int, own :Pos)
static Type* tuple (void) {
    int   lin = T0.lin;
    Field fs[32];
    int   n = 0;
    do {
        if (n == 32) {
            error(lin, "too many fields");
        }
        char  w = word();
        Type* t = type();
        check_word(w, t, "field", T0.lin);
        check_last(t, "field", T0.lin);
        if (weaks(t)) {
            error(lin, "`:T??` in a tuple is not implemented");
        }
        fs[n++] = (Field) { .type=t, .word=w };
    } while (accept(","));
    expect(")");
    if (n == 1) {
        error(lin, "a tuple has two fields or more");
    }
    return tuple_type(fs, n, lin);
}

// x   0       after a dot: `t.0.1` is not a number
static char* field_id (void) {
    if (T1.tk == T_FLOAT) {
        int n = strcspn(T1.s, ".");
        P   -= strlen(T1.s) - n;
        T1.s = slice(T1.s, T1.s+n);
        T1.tk = T_INT;
    }
    return expect_tk(T1.tk==T_INT ? T_INT : T_ID, "a name");
}

static void may_be_nil (Type* t, int lin) {
    if (t->kind == OPT) {
        error(lin, "value of type %s may be `nil` : test it before, or use `!`", t->tag);
    }
}

static Field* field (Type* t, const char* id, int lin) {
    may_be_nil(t, lin);
    for (int i=0; t->kind==RECORD && i<t->n; i++) {
        if (!strcmp(t->fs[i].id, id)) {
            return &t->fs[i];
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

typedef struct {
    char* id;
    char* c;            // the value in C: x_1   (*p_1)
    bool  mut;
    Type* type;
    bool  own;
    char* ref;          // a reference: the pointer in C
    int   lo, hi;       // levels of its memory (see `Exp`)
    bool  lim;          // valid only in `epoch`
    int   epoch;
    int   use, lin;     // the last one
} Var;

static Var VARS[256];       // the visible ones, the innermost last
static int NVARS = 0;
static int NDCLS = 0;       // all variables, to have unique names in C

typedef struct { char* id; char* c; char* ids[16]; Type* pars[16]; int n; Type* ret; char words[16], word; bool control, native; } Func;

static Func FUNCS[256];     // from the environment
static int  NFUNCS = 0;
static int  ENV    = 0;    // environment being compiled, from 1, or 0

typedef struct Task {
    Func f;             // name and parameters
    Type ref;           // the type of a reference to an instance
    Type* pub;          // of its public value, or NULL
    char* points[32];    // ::x::   its number is the index plus 1
    int   npoints;
    bool emits;         // has an `emit`, also in a task that it spawns
    int  trails;
    int  lbls;          // its labels are less than it
} Task;

enum { DONE = 255 };

static Task  TASKS[64];
static int   NTASKS = 0;
static Task* TASK = NULL;   // being compiled
static Func* FUNC = NULL;   // being compiled
static bool STEP = false;   //  a step of an environment: no trail runs it
static int  TRL  = 0;       // trail of the statement
static char* CALL = NULL;   // call of a `func :control` still to be generated
static char* trail (int trl);

// The output, in this order; inside a task or a function, DCLS and CODE are its own.
static Buf HEAD, STRUCTS, DCLS, BODIES, CODE;
static int NLBLS = 1;       // `case` labels (0 is the start)
static int TRAILS = 1;      // a vector needs at least one
static bool CLOCK = false;
static bool HEAP  = false;
static bool REFS  = false;  // the program has references to tasks
static bool WEAK  = false;  //              and `:T??`
static bool EMIT  = false;  // has an `emit` (the block being compiled)
static bool EMITS = false;  //                (the program)
static bool PUB   = false;  // the task being compiled has set its `pub`

static int DEPTH = 0;       // of the block: 0 is the outermost, and 1 has the parameters

// A reference to the value of an event, or into a task, is only valid until the
// next statement that yields control, which starts another epoch.
static int EPOCH  = 0;
static int EPOCHS = 0;
static int USES   = 0;

// The `:T?` which were tested, and count as a `:T`, by their text in C. The ones
// that may change (`mut`) are forgotten when something may change them.
typedef struct Fact {
    char* s;
    bool  mut;
    struct Fact* nxt;
} Fact;
static Fact* FACTS = NULL;

static bool known (Fact* l, const char* s) {
    for (; l; l=l->nxt) {
        if (!strcmp(l->s, s)) {
            return true;
        }
    }
    return false;
}

static Fact* fact (char* s, bool mut, Fact* l) {
    Fact* f = calloc(1, sizeof(Fact));
    *f = (Fact) { s, mut, l };
    return f;
}

static Fact* facts_add (Fact* a, Fact* b) {         // both hold
    for (; a; a=a->nxt) {
        b = fact(a->s, a->mut, b);
    }
    return b;
}

static Fact* facts_meet (Fact* a, Fact* b) {        // one or the other
    Fact* r = NULL;
    for (; a; a=a->nxt) {
        r = known(b,a->s) ? fact(a->s,a->mut,r) : r;
    }
    return r;
}

static void facts_forget (void) {
    Fact* r = NULL;
    for (Fact* a=FACTS; a; a=a->nxt) {
        r = a->mut ? r : fact(a->s,a->mut,r);
    }
    FACTS = r;
}

static void yield (void) {
    EPOCH = ++EPOCHS;
    facts_forget();
}

static void var_use (Var* v, int lin) {
    if (v->lim && v->epoch!=EPOCH) {
        error(lin, "reference '%s' is lost after `await`, `emit`, or `spawn` : use `copy`", v->id);
    }
    v->use = ++USES;
    v->lin = lin;
}

static Var* var_get (const char* id) {
    if (!strcmp(id, "it")) {
        int n = 0;
        for (int i=0; i<NVARS; i++) {
            n += !strcmp(VARS[i].id, "it");
        }
        if (n > 1) {
            error(T0.lin, "ambiguous `it` : name the value with a `val`");
        }
    }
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
    VARS[NVARS] = (Var) { .id=id, .c=c, .mut=mut, .type=type, .lo=DEPTH, .hi=DEPTH };
    return &VARS[NVARS++];
}

// Every variable is static, or a field of its task: its value survives an
// `await`. In a function, which does not await, it is local.
static Var* var_mem (char* id, bool mut, Type* type, bool ref, int lin) {
    Buf c = {0};
    put(&c, "%s_%d", id, ++NDCLS);
    line(&DCLS, lin);
    put(&DCLS, "%s%s%s %s;\n", (TASK || FUNC) ? "    " : "static ", type->c, ref ? "*" : "", c.s);
    char* x = TASK ? cat("self->",c.s) : c.s;
    Var* v = var_add(id, ref ? cat(cat("(*",x),")") : x, mut, type, lin);
    v->ref = ref ? x : NULL;
    return v;
}

static Var* var_new (char* id, bool mut, Type* type, int lin) {
    return var_mem(id, mut, type, false, lin);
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

typedef struct {
    char* s;
    Type* type;
    bool  lit;          // int literal
    bool  flit;         // float literal
    // a compound value, in which `s` is the value, and not the pointer:
    bool  new;          // only an `own` holds it
    bool  tmp;          // may refer to a temporary of a call
    bool  lim;          // is lost when control is yielded
    int   lo, hi;       // the memory is of a block between these levels
                        // (new: the memory to which its fields refer)
    bool  mut;          // may change
    Type* opt;          // was a `:T?`, already tested, whose C is `os`
    char* os;
    Fact *yes, *no;     // what is known if it is true, and if it is false
} Exp;

static Exp expr (Type* want);

// A number is promoted if it always fits, or from integer to float.
static bool promotes (Type* to, Type* fr) {
    if (sub(to, fr)) {
        return true;
    } else if (to->alias || fr->alias) {    // `:clock` is not any `:int`
        return false;
    } else if (!to->num || !fr->num || (to->num=='u' && fr->num=='i')) {
        return false;
    } else if (to->num == 'f') {
        return fr->num!='f' || fr->max<=to->min;
    } else if (fr->num == 'f') {
        return false;
    } else {
        return fr->max + (to->num!=fr->num) <= to->min;
    }
}

// A literal adapts to the type that is expected.
static bool adapts (Type* to, Exp e) {
    return (e.lit && to->num) || (e.flit && to->num=='f');
}

static void check (Type* to, Exp e, int lin) {
    while (e.lit && to->num && to->alias) {
        to = to->alias;
    }
    if (e.lit && (to->num=='i' || to->num=='u')) {
        long long v = strtoll(e.s, NULL, 10);
        int bits = to->min - (to->num == 'i');
        if ((to->num=='u' && v<0) || (to!=&TINT && bits<63 && (v >> bits)!=0 && (v >> bits)!=-1)) {
            error(lin, "%s does not fit in %s", e.s, to->tag);
        }
    } else if (!promotes(to,e.type) && !adapts(to,e)) {
        error(lin, "expected type %s : have %s", to->tag, e.type->tag);
    }
}

// The type of an operation between `a` and `b`, or NULL.
static Type* common (Exp a, Exp b) {
    if (adapts(a.type,b) && !a.lit) {
        return a.type;
    } else if (adapts(b.type,a) && !b.lit) {
        return b.type;
    } else if (promotes(a.type,b.type)) {
        return a.type;
    } else if (promotes(b.type,a.type)) {
        return b.type;
    }
    for (Type* t=a.type->up; t; t=t->up) {      // two subtypes of it
        if (sub(t, b.type)) {
            return t;
        }
    }
    return NULL;
}

// (*p)  -->  p         x  -->  &x
static char* addr (char* s) {
    int n = 0;
    if (!strncmp(s, "(*", 2)) {
        for (char* p=s; *p; p++) {
            n += (*p == '(') - (*p == ')');
            if (n == 0) {
                return p[1] ? cat("&",s) : slice(s+2, p);
            }
        }
    }
    return cat("&", s);
}

// (*p) x  -->  p->x    p x  -->  p.x
static char* member (char* s, char* x) {
    char* p = addr(s);
    Buf b = {0};
    if (*p == '&') {
        put(&b, "%s.%s", s, x);
    } else {
        bool id = (p[strspn(p, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.->")] == '\0');
        put(&b, id ? "%s->%s" : "(%s)->%s", p, x);
    }
    return b.s;
}

// A value of a type made of another, `type :clock = :int`, reads as the other.
static bool reads (Exp* e) {
    Type* t = e->type;
    if (t->alias==NULL || t->kind==CONST || t->kind==OPT) {
        return false;
    }
    if (t->pay && t->root) {
        e->s = member(e->s, t->pay);
    }
    e->type = t->alias;
    return true;
}

static Exp rd (Exp e) {
    while (reads(&e));
    return e;
}

static bool is_nil (Exp e) {
    return e.type==&TNIL && e.s && !strcmp(e.s,"nil");
}

// The C of the test of `e`, a `:T?`, and its value, as a `:T`.
static char* has (Exp e) {
    Buf b = {0};
    if (e.type->has) {
        return member(e.s, "has");
    } else if (e.type->alias->root && !compound(e.type)) {
        put(&b, "%s != 0", member(e.s,"tag"));
    } else {
        put(&b, "%s != NULL", compound(e.type) ? addr(e.s) : e.s);
    }
    return b.s;
}

static Exp some (Exp e) {
    e.opt  = e.type;
    e.os   = e.s;
    e.s    = e.type->has ? member(e.s,"v") : e.s;
    e.type = e.type->alias;
    return e;
}

// As it was before the test.
static Exp unsome (Exp e) {
    if (e.opt) {
        e.type = e.opt;
        e.s    = e.os;
        e.opt  = NULL;
    }
    return e;
}

static Exp as (Type* to, Exp e, int lin);

// `nil`, a `:T`, or another `:T?`, as a `:T?`
static Exp as_opt (Type* to, Exp e, int lin) {
    Buf b = {0};
    if (is_nil(e)) {
        if (compound(to)) {
            put(&b, "(*(%s*)NULL)", to->c);
        } else if (to->has || to->alias->root) {
            put(&b, "(%s) {0}", to->c);
        } else {
            put(&b, "NULL");
        }
        return (Exp) { .s=b.s, .type=to };
    }
    bool same = (e.type->kind==OPT && (e.type==to || e.type->alias==to->alias || (!to->has && sub(to->alias,e.type->alias))));
    if (!same) {
        e = as(to->alias, e, lin);
    }
    if (to->weak && e.type!=to) {       // it may have terminated
        put(&b, "ceu_ref(%s)", e.s);
        return (Exp) { .s=b.s, .type=to };
    }
    if (to->has && !same) {
        put(&b, "(%s) { true, %s }", to->c, e.s);
        return (Exp) { .s=b.s, .type=to };
    }
    e.type = to;
    e.opt  = NULL;
    return e;
}

// The value of `e` as the type `to`.
static Exp as (Type* to, Exp e, int lin) {
    if (to->kind == OPT) {
        return as_opt(to, e, lin);
    }
    Exp f = e;
    while (!promotes(to,f.type) && !adapts(to,f) && reads(&f));
    bool ok = promotes(to,f.type) || adapts(to,f);
    check(to, ok ? f : e, lin);
    return f;
}

static Exp exp_var (Var* v, int lin) {
    var_use(v, lin);
    return (Exp) { .s=v->c, .type=v->type, .lim=v->lim, .lo=v->lo, .hi=v->hi, .mut=(v->mut || weaks(v->type)) };
}

static Exp exp_field (Exp e, Field* f) {
    e.s    = member(e.s, f->c);
    e.type = f->type;
    e.mut  = true;
    e.opt  = NULL;
    if (f->word=='v' || f->word=='r') {
        e.s   = cat(cat("(*",e.s),")");
        e.lo  = 0;
        e.new = false;
    }
    return e;
}

// The C of `e` where the word `w` holds it, in memory of the level `level`, or
// as an argument of a function (-1), which may be a temporary.
static char* hold (char w, int level, Exp e, int lin) {
    if (!compound(e.type)) {
        return e.s;
    }
    if (w == 'o') {
        if (!e.new) {
            error(lin, "`own` requires a new value : use `copy`");
        }
    } else if (e.new) {
        if (level != -1) {
            error(lin, "a new value requires `own`");
        }
        Buf b = {0};
        put(&b, "(%s[]) { %s }", e.type->c, e.s);
        return b.s;
    }
    if (level != -1) {
        if (e.tmp) {
            error(lin, "reference to a temporary value : use `copy`");
        }
        if (e.hi > level) {
            error(lin, "reference leaves the block of its memory : use `copy`");
        }
    }
    return (w == 'o') ? e.s : addr(e.s);
}

// A reference that lasts more than the next `await`.
static void keep (Exp e, int lin) {
    if (compound(e.type) && e.lim) {
        error(lin, "reference is lost after `await`, `emit`, or `spawn` : use `copy`");
    }
}

static Exp expr_as (Type* to) {
    int lin = T1.lin;
    return as(to, expr(to), lin);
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
            var_use(v, T0.lin);
            Exp e = exp_var(v, T0.lin);
            put(&b, "%s", (v->type->kind==OPT && known(FACTS,e.s)) ? some(e).s : e.s);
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
// A value with no name takes the next field, and an omitted field, its default.
static void no_parent (Type* t, int lin) {
    if (t->parent) {
        error(lin, "type %s has no value of its own, only its subtypes", t->tag);
    }
}

static Exp record (Type* want) {
    int lin = T1.lin;
    if (want) {
        no_parent(want, lin);
    }
    if (want==NULL || want->kind!=RECORD || want->tuple) {
        error(lin, want ? "unexpected record : expected type %s" : "unexpected record", want ? want->tag : "");
    }
    Buf  b = {0};
    bool set[32] = {false};
    int  pos = 0;
    Exp  ret = { .type=want, .new=compound(want) };
    accept("&");
    expect("[");
    put(&b, "(%s) {", want->c);
    const char* sep = " ";
    if (want->root) {
        put(&b, " .tag=EVT_%s", under(want->tag+1));
        sep = ", ";
    }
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
        int l = T1.lin;
        Exp e = expr_as(f->type);
        keep(e, l);
        put(&b, "%s.%s=%s", sep, f->c, hold(f->word, DEPTH, e, l));
        sep = ", ";
        ret.hi = (e.hi > ret.hi) ? e.hi : ret.hi;
        if (!is("]")) {
            expect(",");
        }
    }
    expect("]");
    for (int i=0; i<want->n; i++) {
        if (!set[i]) {
            Field* f = &want->fs[i];
            if (f->def == NULL) {
                error(lin, "field '%s' of %s is not set, and has no default", f->id, want->tag);
            }
            put(&b, "%s.%s=%s", sep, f->c, f->def);
            sep = ", ";
        }
    }
    put(&b, " }");
    ret.s = b.s;
    return ret;
}

// The argument `i`. In a task, which lives in the block `level`, a reference is
// kept; in a function (-1), it may be to a temporary: returns true.
static bool arg (Buf* b, Func* f, int i, int level) {
    if (i == f->n) {
        error(T1.lin, "too many arguments to '%s'", f->id);
    }
    int lin = T1.lin;
    Exp e = expr_as(f->pars[i]);
    if (level!=-1 || f->control) {
        keep(e, lin);
    }
    put(b, "%s%s", i ? ", " : "", hold(f->words[i], level, e, lin));
    return compound(e.type) && (e.new || e.tmp);
}

// A `:T?` that was tested, or with a `!` after it, is a `:T`.
static Exp tested (Exp e) {
    if (e.type->kind==OPT && known(FACTS,e.s)) {
        e = some(e);
    }
    if (is("!") && !T1.nl) {
        next();
        e = unsome(e);
        if (e.type->kind != OPT) {
            error(T0.lin, "value of type %s is never `nil`", e.type->tag);
        }
        e = some(e);
        e.opt = NULL;
    }
    return e;
}

// x   e.v   math.pi   f(a,b)   f <- a   f &[...]   f(a) <-- b
static Exp call_or_name (bool* call) {
    int   lin = T1.lin;
    char* id  = expect_id();
    Var*  var = var_get(id);
    Buf   b   = {0};
    *call = false;

    if (var) {
        Exp e = tested(exp_var(var, lin));
        if (!strcmp(var->c,"self->pub") && !PUB) {
            error(lin, "`pub` is not set");
        }
        while (is(".") && !T1.nl) {
            may_be_nil(e.type, lin);
            next();
            char* x = field_id();
            if (e.type->kind == TASKREF) {      // b.pub
                Task* t = e.type->task;
                if (strcmp(x,"pub") || t->pub==NULL) {
                    error(T0.lin, "task '%s' has no field '%s'", t->f.id, x);
                }
                e = (Exp) { .s=cat(e.s,"->pub"), .type=t->pub, .lim=true, .lo=0, .hi=DEPTH, .mut=true };
                continue;
            }
            e = tested(exp_field(e, field(e.type,x,T0.lin)));
        }
        if (!T1.nl && (is("(") || is("<-") || is("<--") || is("&"))) {
            error(lin, "'%s' is a variable, not a function", id);
        }
        return e;
    }

    bool dot = false;
    while (is(".") && !T1.nl) {
        next();
        dot = true;
        id = cat(cat(id,"."), expect_tk(T_ID,"a name"));
    }
    var = var_get(id);
    if (var) {
        return exp_var(var, lin);
    }
    Func* f = func_get(id);
    if (f == NULL) {
        error(lin, "%s '%s' is not declared", dot ? "function" : "variable", id);
    }

    int  n   = 0;
    bool tmp = false;
    put(&b, "%s(", f->c);
    if (f->control) {
        put(&b, "%s%s", trail(TRL), f->n ? ", " : "");
    }
    if (is("(") && !T1.nl) {
        *call = true;
        next();
        while (!is(")")) {
            tmp |= arg(&b, f, n++, -1);
            if (!is(")")) {
                expect(",");
            }
        }
        expect(")");
    }
    if (is("<-") || is("<--") || (is("&") && !T1.nl)) {
        *call = true;
        if (!accept("<-")) accept("<--");
        tmp |= arg(&b, f, n++, -1);
    }
    if (!*call) {
        error(lin, "'%s' is a function, and must be called", id);
    }
    if (n < f->n) {
        error(lin, "too few arguments to '%s'", id);
    }
    put(&b, ")");
    Exp e = { .s=b.s, .type=f->ret };
    e.lim = in_hand(f->ret);
    if (compound(f->ret)) {
        e.new = (f->word == 'o');
        e.s   = e.new ? b.s : cat(cat("(*",b.s),")");
        e.hi  = (!e.new || refers(f->ret)) ? DEPTH : 0;
        e.tmp = tmp && (!e.new || refers(f->ret));
    }
    if (f->control) {
        if (CALL) {
            error(lin, "a call of a `func :control` must be a whole statement or value");
        }
        CALL = e.s;
        return e;
    }
    if (!f->native) {
        facts_forget();
    }
    return tested(e);
}

static char* operand (Exp e) {
    return e.lit ? cat(e.s,"L") : e.s;
}

// c ? a : b
static Exp choice (Exp c, Exp a, Exp b, int lin) {
    Type* t = NULL;
    if (is_nil(a) || is_nil(b) || a.type->kind==OPT || b.type->kind==OPT) {
        t = (a.type->kind==OPT) ? a.type : (b.type->kind==OPT) ? b.type :
            opt_type(is_nil(a) ? b.type : a.type, false, lin);
        a = as(t, a, lin);
        b = as(t, b, lin);
    } else {
        t = common(a, b);
    }
    if (t == NULL) {
        a = rd(a);
        b = rd(b);
        t = common(a, b);
    }
    if (t == NULL) {
        error(lin, "expected type %s : have %s", a.type->tag, b.type->tag);
    }
    Buf s = {0};
    Exp e = { .type=t, .lim=(in_hand(t) && (a.lim || b.lim)) };
    if (compound(t)) {
        if (a.new != b.new) {
            error(lin, "expected two new values, or two references : use `copy`");
        }
        e.new = a.new;
        e.tmp = a.tmp || b.tmp;
        e.lim = a.lim || b.lim;
        e.lo  = (a.lo < b.lo) ? a.lo : b.lo;
        e.hi  = (a.hi > b.hi) ? a.hi : b.hi;
    }
    if (compound(t) && !e.new) {
        put(&s, "(*(%s ? %s : %s))", c.s, addr(a.s), addr(b.s));
    } else {
        put(&s, "(%s ? %s : %s)", c.s, operand(a), operand(b));
    }
    e.s = s.s;
    return e;
}

// Does the next token start an expression, in the same line?
static bool starts (void) {
    if (T1.nl || T1.tk==T_EOF) {
        return false;
    } else if (T1.tk == T_SYM) {
        return is("(") || is("-") || is("!");
    }
    return !is("where") && !is("with") && !is("else") && !is("in");
}

static bool is_record (void) {
    return !T1.nl && (is("[") || is("&"));
}

// The number of the label `::x::` in the task. `::done::` is the end of any task.
static int point (Task* t, char* id) {
    if (!strcmp(id,"::done::") && t->npoints) {
        return DONE;
    }
    for (int i=0; i<t->npoints; i++) {
        if (!strcmp(t->points[i], id)) {
            return i + 1;
        }
    }
    error(T0.lin, "task '%s' has no label %s", t->f.id, id);
    return 0;
}

static bool simple (const char* s);
static Exp prim    (Type* want);
static Exp binary  (Type* want, int lvl);
static Exp tagged  (Type* t, bool full);
static Exp convert (Type* t, int lin);

// a == b, between basic values, or two texts
static char* equal (Exp a, Exp b, int lin) {
    Buf s = {0};
    if (a.type->root && a.type->root==b.type->root && a.type->kind==EMPTY) {
        put(&s, "%s == %s", member(a.s,"tag"), member(b.s,"tag"));
        return s.s;
    }
    Exp x = rd(a), y = rd(b);
    Type* t = common(x, y);
    if (t==&TBYTES) {
        put(&s, "!strcmp(%s, %s)", x.s, y.s);
    } else if (t && (t->num || t==&TBOOL || t->kind==OPAQUE || t->kind==TASKREF)) {
        check(t, x, lin);
        check(t, y, lin);
        put(&s, "%s == %s", operand(x), operand(y));
    } else {
        error(lin, "expected type %s : have %s", a.type->tag, b.type->tag);
    }
    return s.s;
}

// A condition: a `:bool`, or a `:T?`, which tests if it is not `nil`.
static Exp cond (Exp e, int lin) {
    if (e.opt && e.type!=&TBOOL) {
        e = unsome(e);
    }
    if (e.type->kind != OPT) {
        Fact *yes=e.yes, *no=e.no;
        e = as(&TBOOL, e, lin);
        e.yes = yes; e.no = no;
        return e;
    }
    if (e.type->alias == &TBOOL) {
        error(lin, "a `:bool?` as a condition is ambiguous : use `!= nil`");
    }
    return (Exp) { .s=has(e), .type=&TBOOL, .yes=fact(e.s,e.mut,NULL) };
}

static char* it_new (Exp e, int lin);

// The test of an `if`, with a new `it` if it is a `:T?`.
static Exp test (void) {
    int lin = T1.lin;
    Exp e   = expr(NULL);
    if (e.opt && e.type!=&TBOOL) {
        e = unsome(e);
    }
    if (e.type->kind!=OPT || e.type->alias==&TBOOL) {
        return cond(e, lin);
    }
    char* set = it_new(e, lin);
    if (set) {
        Var* v = &VARS[NVARS-1];
        Buf b = {0};
        e.s   = v->c;
        e.mut = false;
        put(&b, "(%s, %s)", set, has(e));
        return (Exp) { .s=b.s, .type=&TBOOL, .yes=fact(e.s,false,NULL) };
    }
    return cond(e, lin);
}

// The subtype `tag` of `up`, in which the name of `up` may be omitted.
static Type* subtype (Type* up, const char* tag, int lin) {
    Type* t = type_find(cat(cat(up->tag,"."), tag+1));
    t = t ? t : type_find(tag);
    if (t==NULL || !sub(up,t)) {
        error(lin, "%s is not a subtype of %s", tag, up->tag);
    }
    return t;
}

// Is `e` a variable, or a field, which may be read many times?
static bool simple (const char* s) {
    for (const char* p=s; *p; p++) {
        if (!(isalnum((unsigned char)*p) || strchr("_.->*()&",*p))) {
            return false;
        }
        if (*p=='(' && p>s && (isalnum((unsigned char)p[-1]) || p[-1]=='_')) {
            return false;
        }
    }
    return true;
}

static void eq_mark (Type* t) {
    t = t->root ? t->root : t;
    if (t->eq) {
        return;
    }
    t->eq = true;
    for (int k=0; k<NTYPES; k++) {
        Type* x = TYPES[k];
        for (int i=0; (x==t || x->root==t) && i<x->n; i++) {
            if (x->fs[i].word=='o' || (x->fs[i].word==0 && x->fs[i].type->root)) {
                eq_mark(x->fs[i].type);
            }
        }
    }
}

// Same content: each `own` field also by content, and a `val` field by identity.
static char* content (Exp a, Exp b, int lin) {
    Type* t = a.type;
    Buf s = {0};
    if (!compound(t) || !compound(b.type) || (t->root ? t->root!=b.type->root : t!=b.type)) {
        error(lin, "invalid operation : %s ~~ %s", t->tag, b.type->tag);
    }
    eq_mark(t);
    put(&s, "ceu_eq_%s(%s, %s)", (t->root ? t->root : t)->c+4, hold('v',-1,a,lin), hold('v',-1,b,lin));
    return s.s;
}

static char* matches (Exp e, Type** as, bool* tag);

// [x=1, pos=[y=2]]     only these fields
static char* pattern (Exp e) {
    int lin = T1.lin;
    if (e.type->kind != RECORD) {
        error(lin, "unexpected record : have %s", e.type->tag);
    }
    Buf b = {0};
    int pos = 0;
    accept("&");
    expect("[");
    while (!is("]")) {
        Field* f;
        char* p = P;
        while (*p==' ' || *p=='\t') p++;
        if (T1.tk==T_ID && p[0]=='=' && p[1]!='=' && p[1]!='>') {
            char* id = expect_id();
            f = field(e.type, id, T0.lin);
            expect("=");
            pos = -1;
        } else {
            if (pos==-1 || pos==e.type->n) {
                expected("a field");
            }
            f = &e.type->fs[pos++];
        }
        put(&b, "%s%s", b.n ? " && " : "", matches(exp_field(e,f), NULL, NULL));
        if (!is("]")) {
            expect(",");
        }
    }
    expect("]");
    return b.n ? b.s : "true";
}

// e ~~ 10   e ~~ "abc"   e ~~ q   e ~~ [x=1]   e ~~ :Circle   e ~~ :Key [key=10]
// After `~~`, or a case of a `match`, to which `as` is the type of `e` when it
// holds, and `tag` tells if it only tests it.
static char* matches (Exp e, Type** as, bool* tag) {
    int lin = T1.lin;
    Buf b = {0};
    if (is("nil")) {
        e = unsome(e);
    }
    if (e.type->kind == OPT) {
        if (accept("nil")) {
            put(&b, "!(%s)", has(e));
        } else {
            put(&b, "%s && ", has(e));
            put(&b, "%s", matches(some(e), as, tag));
        }
        return b.s;
    }
    if (is("nil")) {
        error(lin, "value of type %s is never `nil`", e.type->tag);
    }
    if (T1.tk == T_LBL) {
        if (e.type->kind != TASKREF) {
            error(lin, "expected a task : have %s", e.type->tag);
        }
        next();
        put(&b, "%s->at == %d", e.s, point(e.type->task,T0.s));
        return b.s;
    }
    if (T1.tk == T_TAG) {
        Type* t = type_find(T1.s);
        if (e.type->root) {
            next();
            t = subtype(e.type, T0.s, lin);
            put(&b, "CEU_IS(%s, %s)", member(e.s,"tag"), under(t->tag+1));
            if (as) {
                *as = t;
            }
            e.type = t;
            if (is_record()) {
                put(&b, " && %s", pattern(e));
            } else if (t->kind==NEW && starts()) {
                put(&b, " && %s", matches(rd(e),NULL,NULL));
            } else if (tag) {
                *tag = true;
            }
            return b.s;
        }
        if (t && (t==e.type || t->kind==PRIM)) {
            next();
            if (t==e.type && t->kind==RECORD && is_record()) {
                return pattern(e);
            }
            if (t->kind==RECORD || !starts()) {
                error(lin, "invalid test of a type with no subtypes : %s", T0.s);
            }
            Exp v = (t->kind == PRIM) ? convert(t, lin) : tagged(t, false);
            return equal(e, v, lin);
        }
    }
    if (is("[") || is("&")) {
        return pattern(e);
    }
    Exp v = binary(e.type, 4);
    if (compound(e.type) || compound(v.type)) {
        return content(e, v, lin);
    }
    return equal(e, v, lin);
}

// match s { :Circle => a ; :Rect => b ; else => c }
//
// In a case, `it` is the value of the head, with the type of the case, which
// may be anything that `~~` accepts.
typedef struct {
    Var*  v;            // the head, if it is a variable
    Var*  it;
    Type* t;            // of the head
    bool  nil;          // has the case `nil`
    Type* cs[64];       // the cases that are only a tag
    int   n;
    int   lin;
    const char* file;
} Match;

// Cover all subtypes of the head?
static Type* uncovered (Match* m) {
    Type* t = m->t;
    if (t->kind == OPT) {
        if (!m->nil) {
            return &TNIL;
        }
        t = t->alias;
    }
    for (int i=0; i<NTYPES; i++) {
        bool ok = TYPES[i]->parent || !sub(t,TYPES[i]);
        for (int j=0; j<m->n; j++) {
            ok = ok || sub(m->cs[j], TYPES[i]);
        }
        if (!ok) {
            return TYPES[i];
        }
    }
    return NULL;
}

static Match MATCHES[256];      // with no `else`: a type may still be extended
static int   NMATCHES = 0;

// `it` is a name for `e`, and returns the C that sets it, if required.
static char* it_new (Exp e, int lin) {
    if (e.type==&TNIL || e.type->kind==POOL) {
        error(lin, "expected a value : have %s", e.type->tag);
    }
    if (simple(e.s)) {
        Var* v = var_add("it", e.s, false, e.type, lin);
        v->lo = e.lo; v->hi = e.hi; v->lim = e.lim; v->epoch = EPOCH;
        v->ref = compound(e.type) ? addr(e.s) : NULL;
        v->mut = false;
        return NULL;
    }
    bool ref = compound(e.type) && !e.new;
    char* c = hold(e.new ? 'o' : 'v', DEPTH, e, lin);
    Var* v = var_mem("it", false, e.type, ref, lin);
    if (compound(e.type)) {
        v->lo = e.new ? DEPTH : e.lo;
        v->hi = e.new ? DEPTH : e.hi;
        v->lim = e.lim;
        v->epoch = EPOCH;
    }
    if (in_hand(e.type)) {
        v->lim   = true;
        v->epoch = EPOCH;
    }
    Buf b = {0};
    put(&b, "%s = %s", ref ? v->ref : v->c, c);
    return b.s;
}

static Match match (Var* v, int lin) {
    Var* it = &VARS[NVARS-1];
    return (Match) { .v=v, .it=it, .t=it->type, .lin=lin, .file=FILE_ };
}

// The head is a variable, whose type also changes in the cases.
static Var* match_var (void) {
    char* p = P;
    while (*p==' ' || *p=='\t') p++;
    return (T1.tk==T_ID && *p=='{') ? var_get(T1.s) : NULL;
}

static void match_type (Match* m, Type* t) {    // of the variable, and of `it`
    m->it->type = t;
    if (m->v) {
        m->v->type = t;
    }
}

// The test of the next case, or NULL if it takes all that remain.
static Exp match_case (Match* m) {
    Buf   b  = {0};
    Type* as = NULL;
    int   n  = 0;
    Exp   e  = { .s=m->it->c, .type=m->t, .lim=m->it->lim, .lo=m->it->lo, .hi=m->it->hi };
    bool  mut  = (m->v && m->v->mut) || weaks(m->t);
    bool  opt  = (m->t->kind == OPT);
    bool  some = opt;
    Type* root = opt ? m->t->alias->root : m->t->root;
    do {
        int   lin = T1.lin;
        bool  tag = false;
        bool  nil = is("nil");
        Type* t   = NULL;
        char* c   = matches(e, &t, &tag);
        m->nil = m->nil || nil;
        some   = some && !nil;
        for (int i=0; t && i<m->n; i++) {
            if (sub(m->cs[i],t)) {
                error(lin, "case %s is never reached", t->tag);
            }
        }
        if (tag) {
            if (m->n == 64) {
                error(lin, "too many cases");
            }
            m->cs[m->n++] = t;
        }
        put(&b, "%s%s", n ? " || " : "", c);
        as = (n==0 || as==t) ? t : NULL;
        n++;
    } while (accept(","));
    if (as) {
        match_type(m, opt ? opt_type(as,false,T0.lin) : as);
    }
    Exp r = { .s=b.s, .type=&TBOOL };
    if (some) {
        r.yes = fact(e.s, mut, NULL);
    } else if (opt && n==1) {           // after the case `nil`
        r.no = fact(e.s, mut, NULL);
    }
    if (root && uncovered(m)==NULL) {
        if (NMATCHES == 256) {
            error(T0.lin, "too many matches");
        }
        MATCHES[NMATCHES++] = *m;
        r.s = NULL;
    }
    return r;
}

// The cases have no `else`, nor the type of the head.
static void match_all (Match* m) {
    Type* t = (m->t->root || m->t->kind==OPT) ? uncovered(m) : NULL;
    if (t) {
        error(T1.lin, "`match` has no case for %s", t->tag);
    }
}

// A type that was extended after the `match`.
static void matches_end (void) {
    for (int i=0; i<NMATCHES; i++) {
        Type* t = uncovered(&MATCHES[i]);
        if (t) {
            FILE_ = MATCHES[i].file;
            error(MATCHES[i].lin, "`match` has no case for %s", t->tag);
        }
    }
}

// ifs { c => a ; c => b ; else => c }      `m` is NULL
static Exp ifs (Type* want, Match* m) {
    int   lin = T1.lin;
    char* c   = NULL;
    if (is("}")) {
        if (m) {
            match_all(m);
        }
        expected("else");
    }
    Exp t    = { .s=NULL };
    int  old = NVARS;
    if (!accept("else")) {
        t = m ? match_case(m) : test();
        c = t.s;
    }
    expect("=>");
    Fact* f0 = FACTS;
    FACTS = facts_add(t.yes, FACTS);
    Exp a = expr(want);
    FACTS = facts_meet(f0, FACTS);
    NVARS = old;
    if (m) {
        match_type(m, m->t);
    }
    if (c == NULL) {
        expect("}");
        return a;
    }
    FACTS = facts_add(t.no, FACTS);
    Exp b = ifs(want, m);
    FACTS = facts_meet(f0, FACTS);
    return choice((Exp){.s=c}, a, b, lin);
}

// The C of an operation with type `t`: a small integer wraps around.
static Exp wrap (char* s, Type* t) {
    if (t==&TINT || t==&TFLOAT || t==&TBOOL) {
        return (Exp) { .s=s, .type=t };
    }
    Buf b = {0};
    put(&b, "(%s) (%s)", t->c, s);
    return (Exp) { .s=b.s, .type=t };
}


// Has an external value in all its subtypes?
static bool has_val (Type* t) {
    bool subs = false;
    for (int i=0; i<NTYPES; i++) {
        if (TYPES[i]->up == t) {
            subs = true;
            if (!has_val(TYPES[i])) {
                return false;
            }
        }
    }
    return subs || t->val;
}

// The value of the tag `t`, which was read, and maybe of a payload after it:
// :Pos [x=10]   :Dir.Up   :clock n   :wheel 10
// With `full`, the payload is any expression: `emit :clock a+b`.
static Exp tagged (Type* t, bool full) {
    int lin = T0.lin;
    if (t->kind == RECORD) {
        if (t->alias && !is_record() && starts()) {     // :move (10, 20)
            Exp e = full ? expr(t->alias) : prim(t->alias);
            if (!sub(t, e.type)) {
                e = as(t->alias, e, lin);
                e.type = t;
            }
            return e;
        }
        if (!is_record()) {
            error(lin, "value of type %s expects `[...]`", t->tag);
        }
        return record(t);
    }
    Exp e = { .s=NULL, .type=t, .new=compound(t) };
    if (t->kind==NEW && starts()) {
        Exp v = full ? expr(NULL) : prim(NULL);
        if (sub(t, v.type)) {
            return v;
        }
        v = rd(v);
        Type* to = t;
        while (to->alias) {
            to = to->alias;
        }
        if (!(to->num && v.type->num && !v.lit)) {
            check(to, v, lin);
        }
        e.s = v.s;
        if (t->root == NULL) {
            Buf b = {0};
            put(&b, "(%s) (%s)", t->c, v.s);
            e.s = b.s;
            return e;
        }
    } else if (t->kind == NEW) {
        error(lin, full ? "event %s expects a value" : "tag %s is not a value : expected one of its type after it", t->tag);
    }
    if (t->root == NULL) {
        error(lin, "tag %s has no value", t->tag);
    }
    no_parent(t, lin);
    Buf b = {0};
    put(&b, "(%s) { .tag=EVT_%s", t->c, under(t->tag+1));
    if (e.s) {
        put(&b, ", .%s=%s", t->pay, e.s);
    }
    put(&b, " }");
    e.s = b.s;
    return e;
}

// :int v   :int (10/3)   :int pin
static Exp convert (Type* t, int lin) {
    Buf b = {0};
    Type* x = (T1.tk == T_TAG) ? type_find(T1.s) : NULL;
    if (x && x->root) {                 // :int :pin.13     a constant
        char* p = P;
        int   l = LIN;
        Tok   t0 = T0, t1 = T1;
        next();
        if (!starts() && !is_record()) {
            if (x->val==NULL || x->parent) {
                error(lin, "invalid conversion : %s to %s", x->tag, t->tag);
            }
            put(&b, "(%s) %s", t->c, x->val);
            return (Exp) { .s=b.s, .type=t };
        }
        P = p; LIN = l; T0 = t0; T1 = t1;
    }
    Exp e = prim(NULL);
    if (e.type->root && has_val(e.type)) {
        put(&b, "(%s) ceu_as_%s((%s).tag)", t->c, under(e.type->root->tag+1), e.s);
        return (Exp) { .s=b.s, .type=t };
    }
    Type* fr = e.type;
    e = rd(e);
    if (!e.type->num) {
        error(lin, "invalid conversion : %s to %s", fr->tag, t->tag);
    }
    if (e.lit) {
        check(t, e, lin);
    }
    put(&b, "(%s) %s", t->c, e.s);
    return (Exp) { .s=b.s, .type=t };
}

// (10, 20)      after the first value
static Exp tuple_value (Exp e, Type* want, int lin) {
    Field fs[32];
    char* ss[32];
    Exp ret = { .new=true };
    int n = 0;
    want = (want && want->tuple) ? want : NULL;
    while (1) {
        if (n == (want ? want->n : 32)) {
            error(lin, "too many fields");
        }
        if (want) {
            e = as(want->fs[n].type, e, lin);
            fs[n] = want->fs[n];
        } else {
            if (e.type->c==NULL || e.type==&TNIL || e.type->kind==POOL) {
                error(lin, "expected a value : have %s", e.type->tag);
            }
            fs[n] = (Field) { .type=e.type, .word=(!compound(e.type) ? 0 : e.new ? 'o' : 'v') };
        }
        keep(e, lin);
        ss[n] = hold(fs[n].word, DEPTH, e, lin);
        ret.hi = (e.hi > ret.hi) ? e.hi : ret.hi;
        n++;
        if (!accept(",")) {
            break;
        }
        e = expr(want && n<want->n ? want->fs[n].type : NULL);
    }
    expect(")");
    ret.type = want ? want : tuple_type(fs, n, lin);
    if (n < ret.type->n) {
        error(lin, "too few fields for %s", ret.type->tag);
    }
    Buf b = {0};
    put(&b, "(%s) {", ret.type->c);
    for (int i=0; i<n; i++) {
        put(&b, "%s %s", i ? "," : "", ss[i]);
    }
    put(&b, " }");
    ret.s = b.s;
    return ret;
}

static Exp prim (Type* want) {
    int lin = T1.lin;
    switch (T1.tk) {
        case T_INT:
        case T_CLOCK:
            next();
            return (Exp) { .s=T0.s, .type=&TINT, .lit=true };
        case T_CHR:
            next();
            return (Exp) { .s=T0.s, .type=type_find(":char") };
        case T_FLOAT:
            next();
            return (Exp) { T0.s, &TFLOAT, .flit=true };
        case T_STR:
            next();
            return (Exp) { .s=T0.s, .type=&TBYTES };
        case T_TAG: {
            next();
            char* tag = T0.s;
            Type* t = type_find(tag);
            if (t && t->kind==CONST) {
                return (Exp) { .s=t->val, .type=t->alias };
            }
            if (t && t->kind==PRIM && t->num && !T1.nl) {
                return convert(t, lin);
            }
            if (t==NULL || t->kind==PRIM || t->kind==OPAQUE) {
                error(lin, "tag %s has no value", tag);
            }
            return tagged(t, false);
        }
        case T_NAT: {
            next();
            char* tag;
            char* s = native_tag(T0.s, &tag);
            Type* t = type_find(tag);
            if (t==NULL || t->c==NULL) {
                error(lin, "expected a native with a type, as `:int ...`");
            }
            Buf b = {0};
            put(&b, "(%s)", native(s));
            return (Exp) { .s=b.s, .type=t };
        }
        default:
            break;
    }
    if (is("[") || is("&")) {
        return record(want);
    } else if (is("true") || is("false")) {
        next();
        return (Exp) { .s=T0.s, .type=&TBOOL };
    } else if (accept("!")) {
        Exp e = cond(prim(NULL), lin);
        Buf b = {0};
        put(&b, simple(e.s) || e.s[0]=='(' ? "!%s" : "!(%s)", e.s);
        return (Exp) { .s=b.s, .type=&TBOOL, .yes=e.no, .no=e.yes };
    } else if (accept("nil")) {
        return (Exp) { .s="nil", .type=&TNIL };
    } else if (accept("copy")) {        // copy(p): a reference in a field is the same
        expect("(");
        Exp e = expr(want);
        expect(")");
        if (compound(e.type) && !e.new) {
            e.new = true;
            e.lo  = 0;
            if (!refers(e.type)) {
                e.hi  = 0;
                e.lim = e.tmp = false;
            }
        }
        return e;
    } else if (TASK && accept("task")) {
        return (Exp) { .s="self", .type=&TASK->ref };
    } else if (accept("-")) {
        Exp e = rd(prim(NULL));
        if (e.type->num!='i' && e.type->num!='f') {
            error(lin, "invalid operation : - %s", e.type->tag);
        }
        e.s = cat(e.s[0]=='-' ? "- " : "-", e.s);
        return (e.lit || e.flit) ? e : wrap(e.s, e.type);
    } else if (accept("(")) {
        Exp e = expr(want && want->tuple ? want->fs[0].type : want);
        if (is(",")) {
            return tuple_value(e, want, lin);
        }
        expect(")");
        if (!e.lit && !compound(e.type) && !is_nil(e) && e.type->kind!=OPT) {
            Buf b = {0};
            put(&b, "(%s)", e.s);
            e.s = b.s;
        }
        return e;
    } else if (accept("if")) {          // if c => a => b
        int   old = NVARS;
        Exp   c   = test();
        Fact* f0  = FACTS;
        expect("=>");
        FACTS = facts_add(c.yes, f0);
        Exp t = expr(want);
        NVARS = old;
        f0 = facts_meet(f0, FACTS);
        expect("=>");
        lin = T1.lin;
        FACTS = facts_add(c.no, f0);
        Exp f = expr(want);
        FACTS = facts_meet(f0, FACTS);
        return choice(c, t, f, lin);
    } else if (accept("ifs")) {         // ifs { c => a ; else => b }
        expect("{");
        return ifs(want, NULL);
    } else if (accept("match")) {       // match s { :Circle => a ; else => b }
        Var*  v   = match_var();
        int   old = NVARS;
        char* set = it_new(expr(NULL), lin);
        Match m   = match(v, lin);
        expect("{");
        Exp e = ifs(want, &m);
        NVARS = old;
        if (set) {
            Buf b = {0};
            bool ref = compound(e.type) && !e.new;
            put(&b, ref ? "(*(%s, %s))" : "(%s, %s)", set, ref ? addr(e.s) : e.s);
            e.s = b.s;
            e.lit = e.flit = false;
        }
        return e;
    } else if (T1.tk == T_ID) {
        bool call;
        return call_or_name(&call);
    }
    expected("an expression");
    return (Exp) {0};
}

// b == nil   n == 10   target != b       where one is a `:T?`
static Exp opt_equal (Exp a, Exp b, bool not, int lin) {
    Buf s = {0};
    if (is_nil(a) || is_nil(b)) {
        Exp e = unsome(is_nil(a) ? b : a);
        if (e.type->kind != OPT) {
            error(lin, "value of type %s is never `nil`", e.type->tag);
        }
        put(&s, not ? "(%s)" : "!(%s)", has(e));
        Exp r = { .s=s.s, .type=&TBOOL };
        *(not ? &r.yes : &r.no) = fact(e.s, e.mut, NULL);
        return r;
    }
    Exp x = (a.type->kind == OPT) ? some(a) : a;
    Exp y = (b.type->kind == OPT) ? some(b) : b;
    bool two = (a.type->kind==OPT && b.type->kind==OPT);
    char* eq;
    if (compound(x.type) || compound(y.type)) {
        if (x.new || y.new || common(x,y)==NULL) {
            error(lin, "invalid operation : %s == %s", a.type->tag, b.type->tag);
        }
        put(&s, "%s%s == %s)", not ? "!(" : "(", addr(x.s), addr(y.s));
        return (Exp) { .s=s.s, .type=&TBOOL };
    }
    eq = equal(x, y, lin);
    if (two) {
        put(&s, "%s(%s) == (%s) && (!(%s) || %s))", not ? "!(" : "(", has(a), has(b), has(a), eq);
        return (Exp) { .s=s.s, .type=&TBOOL };
    }
    Exp o = (a.type->kind == OPT) ? a : b;
    put(&s, "%s%s && %s)", not ? "!(" : "(", has(o), eq);
    Exp r = { .s=s.s, .type=&TBOOL };
    *(not ? &r.no : &r.yes) = fact(o.s, o.mut, NULL);
    return r;
}

// Operators with precedence `lvl` or higher.
static Exp binary (Type* want, int lvl) {
    static const struct { const char* op; int lvl; } OPS[] = {
        {"||",1}, {"&&",2}, {"==",3}, {"!=",3}, {"~~",3}, {"!~",3}, {"<=",4}, {">=",4}, {"<",4},
        {">",4}, {"+",5}, {"-",5}, {"*",6}, {"/",6}, {"//",6}, {"%",6}, {NULL,0}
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
        if (l==3 && op[1]=='~') {       // b ~~ ::alive::
            char* set = NULL;
            int   old = NVARS;
            if (!simple(e.s)) {
                set = it_new(e, lin);
                e   = exp_var(&VARS[NVARS-1], lin);
                NVARS = old;
            }
            Buf b = {0};
            bool  nil = is("nil");
            bool  opt = (nil ? unsome(e) : e).type->kind == OPT;
            Fact* f1  = opt ? fact(unsome(e).s, e.mut, NULL) : NULL;
            char* c = matches(e, NULL, NULL);
            char* not = (*op == '!') ? "!" : "";
            if (set) {
                put(&b, "(%s, %s(%s))", set, not, c);
            } else {
                put(&b, "%s(%s)", not, c);
            }
            e = (Exp) { .s=b.s, .type=&TBOOL };
            if (nil == (*op == '!')) {
                e.yes = f1;
            } else {
                e.no = f1;
            }
            continue;
        }
        if (l <= 2) {                   // what the first tells holds in the second
            bool  and = (l == 2);
            e = cond(e, lin);
            Fact* f0 = FACTS;
            FACTS = facts_add(and ? e.yes : e.no, FACTS);
            Exp f = cond(binary(NULL,l+1), lin);
            FACTS = facts_meet(f0, FACTS);
            Buf b = {0};
            put(&b, "%s %s %s", e.s, op, f.s);
            Exp x = { .s=b.s, .type=&TBOOL };
            if (and) {
                x.yes = facts_add(e.yes, f.yes);
            } else {
                x.no  = facts_add(e.no, f.no);
            }
            e = x;
            continue;
        }
        Exp   f   = binary(NULL, l+1);
        if (l==3 && (is_nil(e) || is_nil(f) || e.type->kind==OPT || f.type->kind==OPT)) {
            e = opt_equal(e, f, *op=='!', lin);
            continue;
        }
        may_be_nil(e.type, lin);
        may_be_nil(f.type, lin);
        f = rd(f);
        e = rd(e);
        Type* t   = common(e, f);
        bool  tag = (e.type->root && e.type->root==f.type->root && !compound(e.type));
        if (l==3 && tag) {              // :Dir.Up == d
            e.s = member(e.s, "tag");
            f.s = member(f.s, "tag");
            e.type = f.type = t = &TINT;
        }
        if (l==3 && t && compound(t)) {     // the same memory
            if (e.new || f.new) {
                error(lin, "a new value has no identity : use `~~`");
            }
            e.s = addr(e.s);
            f.s = addr(f.s);
        }
        bool  ok  = (t != NULL) && (
            (!strcmp(op,"%") || !strcmp(op,"//")) ? (t->num=='i' || t->num=='u') :
            t->num || (l==3 && (t==&TBOOL || compound(t) || t->kind==OPAQUE || t->kind==TASKREF))
        );
        if (!ok) {
            error(lin, "invalid operation : %s %s %s", e.type->tag, op, f.type->tag);
        }
        check(t, e, lin);
        check(t, f, lin);
        Buf s = {0};
        if (!strcmp(op,"/") && t->num!='f') {       // 7 / 2   is 3.5
            t = &TFLOAT;
            put(&s, "(%s) (%s) / %s", t->c, operand(e), operand(f));
        } else {                                    // 7 // 2  is 3
            put(&s, "%s %s %s", operand(e), strcmp(op,"//") ? op : "/", operand(f));
        }
        e = wrap(s.s, (l <= 4) ? &TBOOL : t);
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
static char* LOOP_ON = NULL;    // inside a `loop on`, or a `loop` in a pool
static int  EVTS = 0;
static bool NEVER = false;      // the last statement never terminates

typedef struct Loop {           // the innermost loop
    bool brk;                   // has a `break`
    bool held;                  // which may skip the end of tasks
    int  exits;                 // number of `break`
    Fact* facts;                // what is known in the last one
    struct Start* out;          // the `par` outside it
} Loop;
static Loop* LOOP = NULL;

typedef struct Block {          // the innermost block
    int  id;                    // CEU_END_id: the trail after its last one
    int  cur;                   // trail of its current statement
    bool go;                    // a `goto` jumps to it
    bool main;                  // of the task, or of the program
    int  n;                     // number of its current statement
    int  dcl;                   //           of its last declaration
    struct Start* start;        // the `par` outside it
} Block;
static Block* BLOCK = NULL;

typedef struct {                // ::x::
    char*  id;
    char*  c;                   // in C
    bool   done;                // is before the current statement
    int    from;                // first statement with a `goto` to it, or 0
    Block* block;
} Label;
static Label LABELS[256];       // the visible ones
static int NLABELS = 0;
static int LABEL0  = 0;         // the first one of the task

typedef struct Start {          // the innermost `par`, or `spawn { ... }`
    char* v;                    // variable: true while it starts its branches
    bool  brk;                  // a `break` leaves it
    bool  ret;                  // a `return` leaves it
    Label* gos[32];             // each `goto` that leaves it
    int   ngos;
    char* abort;                // aborts its trails
    struct Start* up;
} Start;
static Start* START = NULL;

static bool TAIL = false;       // the next statement gives the value of the function or task
static bool VALUE = false;      // the next block does
static bool SPAWN = false;      // inside a `spawn { ... }`
static bool RETURN = false;     // the task has a `return`
static bool AWAIT_TASK = false; // the program has an `await T()`

static int   NPARS = 0;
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
    if (FUNC) {
        put(&b, "trl");
    } else if (TASK == NULL) {
        put(&b, "%d", trl);
    } else if (trl == 0) {
        put(&b, "self->trl");
    } else {
        put(&b, "self->trl+%d", trl);
    }
    return b.s;
}

// :pin  :pin.2  :mouse.button.dn
static Type* event (void) {
    char* tag = expect_tk(T_TAG, "an event");
    Type* t = type_find(tag);
    if (t==NULL || !t->evt) {
        error(T0.lin, "event %s is not declared", tag);
    }
    t->used = true;
    return t;
}

// &[n=2]  -->  !(evt->n == 2 && ...)      NULL: no pattern
static char* await_pattern (Type* evt) {
    if (!is_record()) {
        return NULL;
    }
    Buf e = {0}, b = {0};
    put(&e, "(*(%s*)ceu_val)", evt->c);
    put(&b, "!(%s)", pattern((Exp) { .s=e.s, .type=evt }));
    return b.s;
}

// Stops the trails, and the tasks in them.
static void stop (int trl, int n) {
    if (n == 0) {
        return;
    }
    out("ceu_stop(%s, %d, %s);", trail(trl), n, TASK ? "self" : "NULL");
}

static void no_func (const char* s) {
    if (FUNC) {
        error(T0.lin, "unexpected `%s` inside `func`", s);
    }
}

// The public value of a task is set before anything outside may read it.
static void pub_set (const char* s) {
    if (TASK && TASK->pub && !PUB) {
        error(T0.lin, "`pub` must be set before `%s`", s);
    }
}

// Statements that yield control, and may abort the code that runs them.
static void control (const char* s) {
    if (FUNC && !FUNC->control) {
        error(T0.lin, "`%s` in a function requires `func :control`", s);
    }
    pub_set(s);
    if (!STEP) {
        EMIT = EMITS = true;
    }
}

static void no_loop_on (const char* s) {
    no_func(s);
    pub_set(s);
    if (LOOP_ON) {
        error(T0.lin, "unexpected `%s` inside `%s`", s, LOOP_ON);
    }
}

static Task* task_get (const char* id);

static Type* task_ref (const char* tag) {
    Task* t = task_get(tag + 1);
    REFS = REFS || t;
    return t ? &t->ref : NULL;
}

static Task* task_get (const char* id) {
    for (int i=0; i<NTASKS; i++) {
        if (!strcmp(TASKS[i].f.id, id)) {
            return &TASKS[i];
        }
    }
    return NULL;
}

// The code that runs may be aborted by what it starts, if this has an `emit`:
// `busy` marks a trail that only it uses, and `back` tests the mark.
//
// A `func :control` receives the trail of the call, which has the mark.
static void busy (int trl) {
    if (!FUNC) {
        out("ceu_trails[%s].evt = EVT_BUSY;", trail(trl));
    }
}

// return   return (long) {0}
static char* leave_func (void) {
    Type* t = FUNC ? FUNC->ret : &TNIL;
    if (t == &TNIL) {
        return "return";
    }
    return cat(cat(cat("return (",t->c), (compound(t) && FUNC->word!='o') ? "*" : ""), ") {0}");
}

static void back (int trl) {
    if (STEP) {
        return;
    } else if (FUNC) {
        out("if (ceu_trails[trl].evt != EVT_BUSY) %s;", leave_func());
    } else {
        out("if (!ceu_back(%s)) return;", trail(trl));
    }
}

// Generates the call of a `func :control`, if `e` is one. Returns the trails.
static int called (int trl, Exp* e, int lin) {
    if (CALL == NULL) {
        return 0;
    }
    if (e->s != CALL) {
        error(lin, "a call of a `func :control` must be a whole statement or value");
    }
    if (STEP) {
        error(lin, "a call of a `func :control` in a step is not implemented");
    }
    control("func :control");
    CALL = NULL;
    busy(trl);
    if (e->type == &TNIL) {
        out("%s;", e->s);
    } else {
        bool ref = compound(e->type) && !e->new;
        Var* v = var_mem("ret", false, e->type, ref, lin);
        NVARS--;
        out("%s = %s;", ref ? v->ref : v->c, ref ? addr(e->s) : e->s);
        e->s = v->c;
    }
    back(trl);
    yield();
    return 1;
}

static char* instance (int trl, Task* t);

// await 1s   await :key &[n=2]   await T(10)
// The value, if `e` is not NULL: of the event, or the one that the task returns.
static int stmt_await (int trl, Exp* e) {
    no_loop_on("await");
    if (e) {
        *e = (Exp) { .s=NULL, .type=&TNIL };
    }
    if (T1.tk == T_TAG) {
        if (!strcmp(T1.s, ":never")) {
            next();
            out("return;");
            NEVER = true;
            return 0;
        }
        Type* evt = event();
        char* pat = await_pattern(evt);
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
        if (e && evt->c) {
            Type* t = evt;
            Buf b = {0};
            put(&b, "(*(%s*)ceu_val)", t->c);
            *e = (Exp) { .s=b.s, .type=t, .lim=compound(t), .hi=DEPTH };
        }
    } else if (T1.tk==T_ID && var_get(T1.s)==NULL && task_get(T1.s)) {
        // The trail after the ones of the task awaits its end, which comes
        // earlier in the same reaction.
        Task* t = task_get(expect_id());
        EMIT = EMIT || t->emits;
        if (t->emits) {
            busy(trl + t->trails);
        }
        char* v = instance(trl, t);
        if (t->emits) {
            back(trl + t->trails);
        }
        int lbl = NLBLS++;
        AWAIT_TASK = true;
        out("while (%s.trl < CEU_DEAD) {", v);
        out("    ceu_await(%s, EVT_TASK, %d); return; case %d:;", trail(trl+t->trails), lbl, lbl);
        out("}");
        NEVER = (t->f.ret == NULL);
        if (e && t->f.ret) {
            *e = (Exp) { .s=cat(v,".ret"), .type=t->f.ret, .new=compound(t->f.ret), .hi=refers(t->f.ret)*DEPTH };
        }
        return t->trails + 1;
    } else {
        CLOCK = true;
        char* us = expr_as(&TINT).s;
        int lbl = NLBLS++;
        out("ceu_await_clock(%s, %s, %d); return; case %d:;", trail(trl), us, lbl, lbl);
    }
    return 1;
}

// The value of a `val`, `set`, or `return`, which may be an `await`.
static int stmt_spawn (int trl, Exp* e);

static int value (int trl, Type* to, Exp* e) {
    int lin = T1.lin;
    int n   = 0;
    if (accept("await")) {
        n = stmt_await(trl, e);
        yield();
        if (e->type == &TNIL) {
            error(lin, "`await` has no value");
        }
    } else if (accept("spawn")) {
        n = stmt_spawn(trl, e);
        yield();
    } else {
        TRL = trl;
        *e = expr(to);
        n  = called(trl, e, lin);
    }
    if (to) {
        *e = as(to, *e, lin);
    }
    return n;
}

// The body of a loop. A `break` skips the end of the body, which stops its
// tasks, so they stop after the loop.
static int body (int trl, int v0) {
    Loop  loop = { .out=START };
    Loop* old  = LOOP;
    LOOP = &loop;
    int epochs = EPOCHS;
    int uses   = USES;
    facts_forget();
    Fact* f0 = FACTS;
    int n = block(trl);
    for (int i=0; i<v0; i++) {          // used again after the loop yields
        Var* v = &VARS[i];
        if (EPOCHS!=epochs && v->lim && v->use>uses) {
            v->epoch = -1;
            var_use(v, v->lin);
        }
    }
    LOOP = old;
    FACTS = (loop.exits == 1) ? facts_add(loop.facts,f0) : f0;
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
        return body(trl, NVARS);
    }

    int   old = NVARS;
    char* id  = is("on") ? NULL : expect_id();

    if (id && accept("in") && T1.tk==T_ID) {    // loop b in birds { ... }
        char* p = expect_id();
        Var*  x = var_get(p);
        if (x==NULL || x->type->kind!=POOL) {
            error(lin, "pool '%s' is not declared", p);
        }
        no_func("loop in");
        pub_set("loop in");
        REFS = true;
        char* vs = x->c;
        Type* t  = x->type;
        char* b  = var_new(id, false, &t->task->ref, lin)->c;
        if (t->size) {
            out("for (%s = %s; %s < %s+%d; %s++) {", b, vs, b, vs, t->size, b);
        } else {
            out("for (%s = ceu_item(%s); %s; %s = ceu_item(((Ceu_Slot*)%s-1)->next)) {", b, vs, b, b, b);
        }
        out("    if (%s->trl >= CEU_DEAD) continue;", b);
        char* on = LOOP_ON;
        LOOP_ON = "loop in";
        int n = body(trl, old);
        FACTS = NULL;
        LOOP_ON = on;
        NEVER = false;
        NVARS = old;
        return n;
    }

    if (id && !strcmp(T0.s,"in")) {     // loop i in (1, 6) { ... }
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
        Fact* f0 = (facts_forget(), FACTS);
        int n = body(trl, old);
        FACTS = facts_meet(f0, FACTS);
        NEVER = false;
        NVARS = old;
        return n;
    }

    no_loop_on("loop on");              // loop v on :evt { ... }   loop on 1s { ... }
    expect("on");
    if (T1.tk == T_TAG) {
        Type* evt = event();
        char* pat = await_pattern(evt);
        int   lbl = NLBLS++;
        out("while (1) {");
        TAB++;
        out("ceu_await(%s, EVT_%s, %d); return; case %d:;", trail(trl), under(evt->tag+1), lbl, lbl);
        if (pat) {
            out("if (%s) continue;", pat);
        }
        if (id) {
            Type* t = evt;
            if (t->c == NULL) {
                error(lin, "event %s has no value", evt->tag);
            }
            yield();
            Var* v = var_mem(id, false, t, compound(t), lin);
            v->lim   = compound(t);
            v->epoch = EPOCH;
            v->lo    = 0;
            out("%s = %s(%s*)ceu_val;", v->ref ? v->ref : v->c, v->ref ? "" : "*", t->c);
        }
    } else {
        if (id) {
            error(lin, "a timer has no value");
        }
        out("while (1) {");
        TAB++;
        stmt_await(trl, NULL);
    }
    TAB--;
    if (id == NULL) {
        yield();
    }
    LOOP_ON = "loop on";
    int n = body(trl, old);
    LOOP_ON = NULL;
    NVARS = old;
    return n ? n : 1;
}

// Leaves the loop, or the task, from inside `s` and the ones outside it. While
// one still starts its branches, it is the `par` that leaves (its variable is
// 2 for a `break`, and 3 for a `return`).
static char* leave (Start* s, bool ret) {
    Buf b = {0};
    for (; s != (ret ? NULL : LOOP->out); s=s->up) {
        if (s->v == NULL) {
            s->v = var_new("start", false, &TFLAG, T0.lin)->c;
            NVARS--;
        }
        if (ret) {
            s->ret = true;
        } else {
            s->brk = true;
            LOOP->held = true;
        }
        put(&b, "if (%s) { %s = %d; %s return; } ", s->v, s->v, ret ? 3 : 2, s->abort);
    }
    put(&b, ret ? "goto ret;" : "break;");
    return b.s;
}

// Jumps to a label after the current statement, whose trails stop.
static char* leave_goto (Start* s, Label* l) {
    Buf b = {0};
    for (; s!=l->block->start; s=s->up) {
        if (s->v == NULL) {
            s->v = var_new("start", false, &TFLAG, T0.lin)->c;
            NVARS--;
        }
        int i = 0;
        while (i<s->ngos && s->gos[i]!=l) i++;
        if (i == 32) {
            error(T0.lin, "too many labels");
        }
        s->gos[i] = l;
        s->ngos  += (i == s->ngos);
        put(&b, "if (%s) { %s = %d; %s return; } ", s->v, s->v, 4+i, s->abort);
    }
    int trl = l->block->cur;
    l->block->go = true;
    put(&b, "ceu_stop(%s, CEU_END_%d-%d, %s); goto %s;", trail(trl), l->block->id, trl, TASK ? "self" : "NULL", l->c);
    return b.s;
}

// goto ::x::
static void stmt_goto (void) {
    char* id = expect_tk(T_LBL, "a label");
    no_func("goto");
    for (int i=NLABELS-1; i>=LABEL0; i--) {
        if (!strcmp(LABELS[i].id, id)) {
            if (LABELS[i].done) {
                error(T0.lin, "`goto` only jumps forward : %s", id);
            }
            if (LABELS[i].from == 0) {
                LABELS[i].from = LABELS[i].block->n;
            }
            out("%s", leave_goto(START, &LABELS[i]));
            NEVER = true;
            return;
        }
    }
    if (strcmp(id,"::done::")) {
        error(T0.lin, "label %s is not in the main block of the task", id);
    }
    if (TASK==NULL || TASK->f.ret!=&TNIL) {
        error(T0.lin, "`goto ::done::` must be in a task of type :nil");
    }
    out("%s", leave(START, true));
    RETURN = NEVER = true;
}

// The labels of the block that starts, which a `goto` before them may use.
static void labels (Block* b) {
    struct { char* p; int lin; Tok t0, t1; } old = { P, LIN, T0, T1 };
    if (strstr(P,"::")==NULL && T1.tk!=T_LBL) {
        return;
    }
    for (int n=0; T1.tk!=T_EOF && !(n==0 && is("}")); next()) {
        n += (is("{") - is("}"));
        if (n==0 && T1.tk==T_LBL && (T1.nl || T0.s==NULL || !strcmp(T0.s,"{"))) {
            if (NLABELS == 256) {
                error(T1.lin, "too many labels");
            }
            for (int i=LABEL0; i<NLABELS; i++) {
                if (!strcmp(LABELS[i].id, T1.s)) {
                    error(T1.lin, "label %s is already declared", T1.s);
                }
            }
            static int k = 0;
            Buf c = {0};
            put(&c, "%.*s_%d", (int)strlen(T1.s)-4, T1.s+2, ++k);
            LABELS[NLABELS++] = (Label) { .id=T1.s, .c=c.s, .block=b };
            if (TASK) {
                for (int i=0; i<TASK->npoints; i++) {
                    if (!strcmp(TASK->points[i], T1.s)) {
                        error(T1.lin, "label %s is already declared", T1.s);
                    }
                }
                if (TASK->npoints == 32) {
                    error(T1.lin, "too many labels");
                }
                TASK->points[TASK->npoints++] = T1.s;
            }
        }
    }
    P = old.p; LIN = old.lin; T0 = old.t0; T1 = old.t1;
}

// ::x::
static void stmt_label (void) {
    Label* l = NULL;
    for (int i=LABEL0; i<NLABELS; i++) {
        if (!strcmp(LABELS[i].id, T0.s)) {
            l = &LABELS[i];
        }
    }
    if (l==NULL || l->block!=BLOCK || !BLOCK->main) {
        error(T0.lin, "label %s must be in the main block of a task", T0.s);
    }
    if (!strcmp(l->id,"::done::") && !(TASK && DEPTH==2 && is("}"))) {
        error(T0.lin, "`::done::` must be the end of a task");
    }
    if (l->from && BLOCK->dcl>l->from) {
        error(T0.lin, "a declaration between `goto` and %s", l->id);
    }
    l->done = true;
    FACTS = NULL;
    out("%s:;", l->c);
    if (TASK && strcmp(l->id,"::done::")) {
        out("self->at = %d;", point(TASK,l->id));
    }
    yield();
}

// until (c)   while (c)   break
static void stmt_break (void) {
    char* s = T0.s;
    if (LOOP == NULL) {
        error(T0.lin, "`%s` must be in a loop", s);
    }
    LOOP->brk = true;
    LOOP->exits++;
    if (!strcmp(s, "break")) {
        LOOP->facts = NULL;
        out("%s", leave(START, false));
        NEVER = true;
    } else {
        int   lin = T1.lin;
        bool  not = strcmp(s, "until");
        Exp   c   = cond(expr(NULL), lin);
        LOOP->facts = facts_add(not ? c.no : c.yes, FACTS);
        FACTS       = facts_add(not ? c.yes : c.no, FACTS);
        out(not ? "if (!(%s)) { %s }" : "if (%s) { %s }", c.s, leave(START, false));
    }
}

// The value of the function or task.
static void finish (char* e) {
    if (FUNC) {
        if (e) {
            out("return %s;", e);
        } else {
            out("return;");
        }
    } else {
        if (e) {
            out("self->ret = %s;", e);
        }
        out("%s", leave(START, true));
        RETURN = true;
    }
    NEVER = true;
}

// What is in the blocks of the function (1 has the parameters) is lost.
static char* result (Func* f, Exp e, int lin) {
    keep(e, lin);
    return hold(FUNC ? f->word : 'o', 1, e, lin);
}

// return   return 10
static int stmt_return (int trl) {
    Func* f = FUNC ? FUNC : TASK ? &TASK->f : NULL;
    if (f == NULL) {
        error(T0.lin, "`return` must be in a function or in a task");
    }
    if (SPAWN) {
        error(T0.lin, "unexpected `return` inside `spawn { ... }`");
    }
    if (f->ret == NULL) {
        error(T0.lin, "unexpected `return` : expected type :never");
    }
    if (f->ret == &TNIL) {
        finish(NULL);
        return 0;
    }
    Exp e;
    int lin = T1.lin;
    int n = value(trl, f->ret, &e);
    finish(result(f, e, lin));
    return n;
}

static int stmt_one (int trl);

// { ... }   or a single statement
static int branch (int trl, bool tail) {
    NEVER = false;
    if (is("{")) {
        VALUE = tail;
        return block(trl);
    }
    int old = NVARS;
    TAB++;
    HOLD = 0;
    TAIL = tail;
    int n = stmt_one(trl);
    if (HOLD && !NEVER) {
        stop(trl, HOLD);
    }
    if (HOLD && LOOP) {
        LOOP->held = true;
    }
    HOLD = 0;
    TAB--;
    NVARS = old;
    return n;
}

// if c { ... } else { ... }    if c => s => s
static int stmt_if (int trl, bool tail) {
    int   old = NVARS;
    Exp   c   = test();
    Fact* f0  = FACTS;
    FACTS = facts_add(c.yes, f0);
    out("if (%s) {", c.s);
    bool arrow = accept("=>");
    if (!arrow && !is("{")) {
        expected("{");
    }
    int  e0 = EPOCH;
    int  n  = branch(trl, tail);
    int  e1 = NEVER ? e0 : EPOCH;
    EPOCH = e0;
    bool never = NEVER;
    NEVER = false;
    NVARS = old;
    Fact* f1 = FACTS;
    FACTS = facts_add(c.no, f0);
    if (accept(arrow ? "=>" : "else")) {
        if (!arrow && !is("{")) {
            expected("{");
        }
        out("} else {");
        int m = branch(trl, tail);
        n = (m > n) ? m : n;
    }
    EPOCH = NEVER ? e1 : (e1 != e0) ? ++EPOCHS : EPOCH;
    FACTS = never ? FACTS : NEVER ? f1 : facts_meet(f1, FACTS);
    NEVER = never && NEVER;
    out("}");
    return n;
}

// ifs { c => s ; c => { ... } ; else => s }
// match s { :Circle => s ; :Rect => { ... } ; else => s }
static int stmt_ifs (int trl, bool tail, Match* m) {
    int  n = 0;
    int  k = 0;
    bool never = true;
    bool els   = false;
    int  e0 = EPOCH;
    int  e1 = EPOCH;
    Fact *f0=FACTS, *f1=NULL;   // before the next case, and after the ones that end
    bool any = false;
    expect("{");
    while (!els && !is("}")) {
        int   old = NVARS;
        Exp   t = {0};
        if (!accept("else")) {
            t = m ? match_case(m) : test();
        }
        char* c = t.s;
        FACTS = facts_add(t.yes, f0);
        els = (c == NULL);
        if (els) {
            out(k ? "} else {" : "{");
        } else {
            out("%sif (%s) {", k ? "} else " : "", c);
        }
        expect("=>");
        EPOCH = e0;
        int i = branch(trl, tail);
        NVARS = old;
        f1    = NEVER ? f1 : any ? facts_meet(f1, FACTS) : FACTS;
        any   = any || !NEVER;
        f0    = facts_add(t.no, f0);
        e1 = NEVER ? e1 : (EPOCH != e0) ? EPOCH : e1;
        never = never && NEVER;
        n = (i > n) ? i : n;
        k++;
        if (m) {
            match_type(m, m->t);
        }
    }
    if (m && !els) {
        match_all(m);
    }
    expect("}");
    if (k > 0) {
        out("}");
    }
    EPOCH = e1;
    FACTS = els ? f1 : any ? facts_meet(f1,f0) : f0;
    NEVER = els && never;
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
static void left (Start* s) {       // a branch left it while it started
    if (s->brk) {
        out("if (%s == 2) { %s = 0; %s }", s->v, s->v, leave(START, false));
    }
    if (s->ret) {
        out("if (%s == 3) { %s = 0; %s }", s->v, s->v, leave(START, true));
    }
    for (int i=0; i<s->ngos; i++) {
        out("if (%s == %d) { %s = 0; %s }", s->v, 4+i, s->v, leave_goto(START, s->gos[i]));
    }
}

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
    yield();
    Start start = { .v=(any ? v : NULL), .up=START };
    START = &start;
    Buf pars = {0}, abort = {0};
    put(&pars, "CEU_PAR_%d", ++NPARS);
    put(&abort, "CEU_ABORT(%s, %s, %s);", trail(trl), pars.s, TASK ? "self" : "NULL");
    start.abort = abort.s;
    Fact* f0 = FACTS;
    bool emit = EMIT;
    EMIT = false;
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
        FACTS = f0;
        CODE = (Buf) {0};
        if (par==WATCHING && k==0) {
            TAB++;
            NEVER = false;
            n += stmt_await(trl, NULL);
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
            out("if (%s) { %s = 0; %s return; }", v, v, start.abort);
            out("goto %s;", end);
        } else {
            out("if (--%s > 0) return;", v);
            out("goto %s;", end);
        }
        put(&brs, "%s", CODE.s);
    } while (more);
    START = start.up;
    FACTS = f0;
    CODE  = up;
    if (start.v) {
        put(&STRUCTS, "enum { %s = %d };\n", pars.s, n);
    }
    if (par == PAR_ALL) {
        out("%s = %d;", v, k);
    }
    if (start.v) {
        out("%s = 1;", start.v);
    }
    for (int i=0; i<k; i++) {
        if (EMIT) {
            busy(trl + n);
        }
        char* cond = cat("", "");
        if (start.v && i>0) {
            Buf c = {0};
            put(&c, (start.brk || start.ret || start.ngos) ? "if (%s == 1) " : "if (%s) ", start.v);
            cond = c.s;
        }
        if (TASK) {
            out("%sceu_go_%s(self, %d);", cond, TASK->f.id, lbls[i]);
        } else {
            out("%sceu_go(%d);", cond, lbls[i]);
        }
        if (EMIT) {
            back(trl + n);
        }
    }
    left(&start);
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
    yield();
    n += EMIT;
    EMIT = EMIT || emit;
    return n;
}

// Each `:T??` in the memory of a variable has a trail, which the end of the task
// uses to set it to `nil`.
static int DCL_TRL = 0;

static int weak (char* s, Type* t, int trl) {
    if (weaks(t) == 0) {
        return 0;
    }
    if (FUNC) {
        error(T0.lin, "a variable of type `:T??` in a function is not implemented");
    }
    if (t->root) {
        error(T0.lin, "`:T??` in a type with subtypes is not implemented");
    }
    if (t->kind == OPT) {
        WEAK = true;
        out("ceu_weak(%s, &%s);", trail(trl), s);
        return 1;
    }
    int n = 0;
    for (int i=0; i<t->n; i++) {
        if (t->fs[i].word==0 || t->fs[i].word=='o') {
            n += weak(member(s,t->fs[i].c), t->fs[i].type, trl+n);
        }
    }
    return n;
}

// Returns the trails that it keeps.
static int dcl (char* kind, char* id, Type* t, Exp e, int lin) {
    bool own = !strcmp(kind, "own");
    bool in  = (TAB!=3 || TASK || FUNC);
    if (e.type->kind == POOL) {
        error(lin, "a reference to a pool is not implemented");
    }
    if (t==NULL && e.type->kind==OPT && e.type->weak) {     // in hand
        e.type = opt_type(e.type->alias, false, lin);
        e.lim  = true;
    }
    if (e.type == &TNIL) {
        error(lin, "variable '%s' has no value", id);
    }
    bool rec = compound(e.type);
    if (own && in && !rec) {            // to release it, as an image
        error(lin, "`own` of type %s in an inner block is not implemented", e.type->tag);
    }
    if (rec && !strcmp(kind,"where")) {
        own = e.new;
    }
    bool var = !strcmp(kind, "var");
    char* c  = hold(own ? 'o' : 'v', DEPTH, e, lin);
    if (own || var) {
        keep(e, lin);
    }
    Var* v = var_mem(id, var || (own && rec), t ? t : e.type, rec && !own, lin);
    v->own = own;
    if (rec && !own) {
        v->lo    = var ? 0 : e.lo;
        v->hi    = var ? DEPTH : e.hi;
        v->lim   = e.lim;
        v->epoch = EPOCH;
    }
    if (in_hand(v->type)) {
        v->lim   = true;
        v->epoch = EPOCH;
    }
    out("%s = %s;", v->ref ? v->ref : v->c, c);
    if (rec && !own) {
        return 0;
    }
    return weak(v->c, v->type, DCL_TRL);
}

// Opens a tuple, whose fields are read from a copy, if it is a new value, or
// if `all` its fields are basic. Returns if it must be closed.
static bool tuple_open (Exp* e, int n, int lin) {
    while (!e->type->tuple && reads(e));
    if (!e->type->tuple) {
        error(lin, "expected a tuple : have %s", e->type->tag);
    }
    if (e->type->n != n) {
        error(lin, "expected %d names for %s", e->type->n, e->type->tag);
    }
    bool all = true;
    for (int i=0; i<n; i++) {
        all = all && !compound(e->type->fs[i].type);
    }
    if (e->new || all) {
        out("{");
        TAB++;
        out("%s tmp = %s;", e->type->c, e->s);
        e->s = "tmp";
        return true;
    }
    return false;
}

static void tuple_close (bool open) {
    if (open) {
        TAB--;
        out("}");
    }
}

// val (x, _) = f()     (own p, val n) = f()
static int stmt_open (int trl, char* kind) {
    int   lin = T0.lin;
    char* ids[32];
    char* ks[32];
    int   n = 0;
    do {
        if (n == 32) {
            error(lin, "too many names");
        }
        ks[n] = kind;
        if (is("own") || is("val") || is("var")) {
            if (kind) {
                error(T1.lin, "a word outside the names, or one in each, but not both");
            }
            next();
            ks[n] = T0.s;
        }
        ids[n] = expect_id();
        if (strcmp(ids[n],"_") ? ks[n]==NULL : ks[n]!=kind) {
            error(T0.lin, ks[n] ? "`_` has no word" : "expected `own`, `val`, or `var` : have %s", ids[n]);
        }
        n++;
    } while (accept(","));
    expect(")");
    expect("=");
    Exp e;
    int tab  = TAB;
    int k    = value(trl, NULL, &e);
    bool open = tuple_open(&e, n, lin);
    for (int i=0; i<n; i++) {
        if (strcmp(ids[i], "_")) {
            Exp f = exp_field(e, &e.type->fs[i]);
            bool own = (ks[i]==kind && !strcmp(ks[i],"own") && !compound(f.type));
            int now = TAB;
            TAB = tab;                  // is not in an inner block
            dcl(own ? "val" : ks[i], ids[i], NULL, f, lin);
            TAB = now;
        }
    }
    tuple_close(open);
    return k;
}

static int stmt_dcl (int trl) {
    char* kind = T0.s;
    int   lin  = T0.lin;
    if (accept("(")) {
        return stmt_open(trl, kind);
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
        return 0;
    }
    Type* t = (T1.tk==T_TAG || is("(")) ? type() : NULL;
    Exp e;
    int n = 0;
    int h = HOLD;
    if (t && t->kind==OPT && !is("=")) {    // var n :int?
        e = as(t, (Exp) { .s="nil", .type=&TNIL }, lin);
    } else {
        expect("=");
        n = value(trl, t, &e);
    }
    h = HOLD - h;
    DCL_TRL = trl + h;
    int k = dcl(kind, id, t, e, lin);
    if (k && !strcmp(kind,"where")) {
        error(lin, "a `:T??` in a `where` is not implemented");
    }
    HOLD += k;
    return (h+k > n) ? h+k : n;
}

// set x = 10   set p.x += 10   set pub = [x=10]
typedef struct {
    char* id;           // `_` has no place
    Exp   to;
    char  w;
    int   level;        // of its memory
    bool  pub;          // is the whole `pub`
} Place;

static void set_forget (Type* t) {
    if (t->kind==OPT || compound(t)) {
        facts_forget();
    }
}

static Place place (void) {
    int   lin = T1.lin;
    char* id  = expect_id();
    if (!strcmp(id, "_")) {
        return (Place) { .id=id };
    }
    Var*  v   = var_get(id);
    if (v == NULL) {
        error(lin, "variable '%s' is not declared", id);
    }
    bool  pub = !strcmp(v->c, "self->pub");
    if (pub && !PUB && is(".")) {
        error(lin, "`pub` is not set");
    }
    char  w    = v->own ? 'o' : v->ref ? 'r' : 0;
    bool  mut  = v->mut;
    char* name = id;
    Exp   to   = exp_var(v, lin);
    int   level = v->own ? v->lo : v->hi;
    if (v->type->kind==TASKREF && is(".")) {
        error(lin, "the fields of a task are immutable from outside");
    }
    while (is(".") || (is("!") && !T1.nl)) {
        if (accept("!") || (to.type->kind==OPT && known(FACTS,to.s))) {
            if (to.type->kind != OPT) {
                error(T0.lin, "value of type %s is never `nil`", to.type->tag);
            }
            to = some(to);
            continue;
        }
        next();
        name = field_id();
        Field* f = field(to.type, name, T0.lin);
        level = to.lo;
        to    = exp_field(to, f);
        w     = f->word;
        mut   = (w != 'v');
        pub   = false;
    }
    if (!mut) {
        error(lin, "%s '%s' is immutable", name==id ? "variable" : "field", name);
    }
    return (Place) { id, to, w, level, pub };
}

// set (x, y) = (y, x)
static int set_open (int trl) {
    int   lin = T0.lin;
    Place ps[32];
    Field fs[32];
    int   n = 0;
    bool  want = true;
    do {
        if (n == 32) {
            error(lin, "too many names");
        }
        ps[n] = place();
        want  = want && ps[n].to.type;
        fs[n] = (Field) { .type=ps[n].to.type, .word=ps[n].w };
        n++;
    } while (accept(","));
    expect(")");
    expect("=");
    Exp e;
    int k = value(trl, (want && is("(")) ? tuple_type(fs,n,lin) : NULL, &e);
    bool open = tuple_open(&e, n, lin);
    for (int i=0; i<n; i++) {
        Place* p = &ps[i];
        if (p->to.type) {
            Exp f = as(p->to.type, exp_field(e,&e.type->fs[i]), lin);
            keep(f, lin);
            char* c = hold(p->w, p->level, f, lin);
            out("%s = %s;", (compound(p->to.type) && p->w=='r') ? addr(p->to.s) : p->to.s, c);
        }
        PUB = PUB || (p->pub && TAB==3+open);
    }
    for (int i=0; i<n; i++) {
        if (ps[i].to.type) {
            set_forget(ps[i].to.type);
        }
    }
    tuple_close(open);
    return k;
}

static int stmt_set (int trl) {
    if (accept("(")) {
        return set_open(trl);
    }
    int   lin = T1.lin;
    Place p   = place();
    if (p.to.type == NULL) {
        error(lin, "`_` has no value");
    }
    Exp   to    = p.to;
    char  w     = p.w;
    int   level = p.level;
    bool  pub   = p.pub;
    Type* t     = to.type;
    if (!(is("=") || is("+=") || is("-=") || is("*=") || is("/=") || is("//="))) {
        expected("=");
    }
    next();
    char* op = T0.s;
    if (strcmp(op,"=") && (!t->num || t->root)) {
        error(lin, "invalid operation : %s %s", t->tag, op);
    }
    if (pub && !PUB && strcmp(op,"=")) {
        error(lin, "`pub` is not set");
    }
    if (!strcmp(op,"/=") && t->num!='f') {
        error(lin, "expected type %s : have :float", t->tag);
    }
    if (!strcmp(op,"//=")) {
        if (t->num == 'f') {
            error(lin, "invalid operation : %s //=", t->tag);
        }
        op = "/=";
    }
    Exp e;
    int n = value(trl, t, &e);
    keep(e, lin);
    char* c = hold(w, level, e, lin);
    set_forget(t);
    out("%s %s %s;", (compound(t) && w=='r') ? addr(to.s) : to.s, op, c);
    if (pub && TAB==3) {                // not inside an `if` or a `loop`
        PUB = true;
    }
    return n;
}

// emit :key [n=1]   emit @b :collided   emit @task :collided
static int stmt_emit (int trl) {
    control("emit");
    char* to = NULL;
    Type* ref = NULL;
    if (accept("@")) {
        int lin = T1.lin;
        bool call;
        Exp e = is("task") ? prim(NULL) : call_or_name(&call);
        if (e.type->kind != TASKREF) {
            error(lin, "expected a task : have %s", e.type->tag);
        }
        to  = e.s;
        ref = e.type;
        if (STEP) {
            error(lin, "`emit` to a task in a step is not implemented");
        }
    }
    char* tag = expect_tk(T_TAG, "an event");
    int   lin = T0.lin;
    Type* evt = type_find(tag);
    if (evt==NULL || !evt->evt) {
        error(lin, "event %s is not declared", tag);
    }
    Buf dst = {0};
    if (to) {
        put(&dst, "%s->trl, CEU_N_%s", to, ref->task->f.id);
    } else {
        put(&dst, "0, CEU_ALL");
    }
    char* val = "NULL";
    char* num = cat("EVT_", under(tag+1));
    bool  tmp = false;
    if (evt->c) {
        Exp e;
        if (evt->kind==NEW || evt->alias || is_record() || (evt->root && evt->kind==EMPTY && !starts())) {
            e = tagged(evt, true);
        } else if (T1.nl) {
            error(lin, "event %s expects a value", tag);
        } else {
            e = expr_as(evt);
        }
        tmp = !compound(evt) || e.new;
        val = tmp ? "&val" : addr(e.s);     // no copy: the event refers to it
        if (tmp) {
            out("{");
            TAB++;
            out("%s val = %s;", evt->c, e.s);
        }
        if (evt->root && !e.new) {          // the value may be of a subtype
            num = member(tmp ? "val" : e.s, "tag");
        }
    }
    if (STEP) {
        out("ceu_emit(%s, %s);", num, val);
    } else {
        out("if (!ceu_emit_at(%s, %s, %s, %s)) %s;", trail(trl), num, val, dst.s, leave_func());
        if (FUNC) {
            out("ceu_trails[trl].evt = EVT_BUSY;");
        }
    }
    if (tmp) {
        TAB--;
        out("}");
    }
    return 1;
}

static void outermost (const char* s) {
    if (TAB!=3 || TASK || FUNC) {
        error(T0.lin, "`%s` must be in the outermost block", s);
    }
}

static void type_add (Type* t, int lin) {
    if (NTYPES == 256) {
        error(lin, "too many types");
    }
    TYPES[NTYPES++] = t;
}

static int type_index (Type* t) {
    int i = 0;
    while (i<NTYPES && TYPES[i]!=t) i++;
    return i;
}

static void type_mark (Type* t) {       // see `head`
    put(&HEAD, "\1%d\n", type_index(t));
}

// x :int   own p :Pos   y :int = 0 ]
static void type_fields (Type* t) {
    while (!is("]")) {
        if (t->n == 32) {
            error(T1.lin, "too many fields");
        }
        char  w   = word();
        int   lin = T1.lin;
        char* id  = expect_id();
        for (int i=0; i<t->n; i++) {
            if (!strcmp(t->fs[i].id, id)) {
                error(lin, "field '%s' is already declared", id);
            }
        }
        Type* f = type();
        check_word(w, f, "field", lin);
        check_last(f, "field", lin);
        if (w && !compound(f)) {
            error(lin, "field of type %s has no word", f->tag);
        }
        if (t->up && type_index(f)<NTYPES && type_index(f)>type_index(t->root)) {
            error(lin, "type %s must be declared before %s", f->tag, t->root->tag);
        }
        char* def = NULL;
        if (accept("=")) {              // a constant: sees no variable
            if ((w=='v' || w=='r') && !is("nil")) {
                error(lin, "a reference has no default, but `nil`");
            }
            int nv = NVARS, nf = NFUNCS;
            NVARS = NFUNCS = 0;
            def = hold(w, 0, expr_as(f), lin);
            NVARS = nv; NFUNCS = nf;
        }
        t->fs[t->n++] = (Field) { id, f, w, def, cat(t->path,id) };
        if (!is("]")) {
            expect(",");
        }
    }
    expect("]");
}

static bool is_int (char* s) {
    return s[strspn(s,"-0123456789")] == '\0';
}

static void type_body (Type* t, int lin);

// The subtype `tag` of `up`. Without a body of its own, it has the one of `up`.
static void type_sub (Type* up, char* tag, int lin) {
    if (type_find(tag)) {
        error(lin, "type %s is already declared", tag);
    }
    Type* t = calloc(1, sizeof(Type));
    *t = *up;
    t->tag  = tag;
    t->up   = up;
    t->val  = NULL;
    t->used = t->parent = false;
    t->n0   = t->n;
    t->path = cat(cat(cat(up->path,"_"), strrchr(tag,'.')+1), ".");
    type_add(t, lin);
    type_body(t, lin);
}

// = [x :int] as 10 { :Circle = [r :int] ; :Rect = [w :int] }
static void type_body (Type* t, int lin) {
    bool inner = (t->root != NULL);
    if (!T1.nl && accept("=")) {
        if (inner && t->up->kind==NEW) {
            error(lin, "%s already has a value of type %s", t->up->tag, t->up->alias->tag);
        }
        if (accept("[")) {
            if (inner && !t->root->comp && t->root->size) {
                error(lin, "type %s has no record", t->root->tag);
            }
            t->kind = RECORD;
            if (inner) {
                t->root->comp = true;
            }
            type_fields(t);
        } else if (T1.tk == T_NAT) {
            if (inner) {
                error(lin, "a type of C in a subtype is not implemented");
            }
            next();
            t->kind = OPAQUE;
            t->evt  = false;
            t->val  = T0.s;
        } else {
            Type* a = type();
            if (a->kind==OPT || a->kind==TASKREF) {
                error(lin, "a type made of %s is not implemented", a->tag);
            }
            if (inner && t->up->kind==RECORD) {
                error(lin, "%s is a record, so %s must be a record", t->up->tag, t->tag);
            }
            if (compound(a) && (inner || a->root)) {
                error(lin, "a type made of %s is not implemented", a->tag);
            }
            t->kind  = compound(a) ? RECORD : NEW;
            t->alias = a;
            t->pay   = cat(t->path, "v");
            if (compound(a)) {
                memcpy(t->fs, a->fs, sizeof(a->fs));
                t->n = a->n;
            } else {
                t->num = a->root ? 0 : a->num;
                t->min = a->min;
                t->max = a->max;
            }
        }
    }
    bool subs = false;
    if (!T1.nl && accept("as")) {
        Exp e = expr(NULL);
        subs  = !T1.nl && is("{");
        t->val = e.s;
        if (!inner && !subs) {          // type :output as `:int OUTPUT`
            if (t->kind != EMPTY) {
                error(lin, "type %s with a value and `as` is not implemented", t->tag);
            }
            t->kind  = CONST;
            t->alias = e.type;
            t->c     = NULL;
            t->evt   = false;
            return;
        }
        check(&TINT, e, lin);
    }
    if (T1.nl || !is("{")) {
        return;
    }
    if (t->kind == OPAQUE) {
        error(lin, "a type of C has no subtypes");
    }
    next();
    t->parent = true;
    if (!inner) {
        if (t->kind==RECORD && t->alias) {
            error(lin, "a type made of %s has no subtypes", t->alias->tag);
        }
        t->root = t;
        t->comp = (t->kind == RECORD);
        t->c    = cat("Ceu_", under(t->tag+1));
        t->num  = 0;
    }
    char* val = NULL;                   // of the previous one
    while (!accept("}")) {
        int l = T1.lin;
        int i = NTYPES;
        type_sub(t, cat(cat(t->tag,"."), expect_tk(T_TAG,"a tag")+1), l);
        if (TYPES[i]->val==NULL && val) {
            Buf b = {0};
            if (is_int(val)) {
                put(&b, "%ld", strtol(val,NULL,10)+1);
            } else {
                put(&b, "(%s)+1", val);
            }
            TYPES[i]->val = b.s;
        }
        val = TYPES[i]->val;
    }
    if (!inner) {
        t->size = 1;                    // closed
    }
}

// type :pin = [n :int, v :bool]    a record
// type :pin = :bool { ... }        with subtypes
// type :clock = :int               a new type, made of another
// type :Layer = `Pico_Layer*`      a type of C, opaque
// type :draw                       an event with no value
// type :output as `:int OUTPUT`    a tag with a value
// type :Shape.Tri = [n :int]       another subtype
static void stmt_type (void) {
    outermost("type");
    int   lin = T0.lin;
    char* tag = expect_tk(T_TAG, "a tag");
    if (type_find(tag) || !strcmp(tag,":never")) {
        error(lin, "type %s is already declared", tag);
    }
    char* dot = strrchr(tag, '.');
    Type* up  = dot ? type_find(slice(tag,dot)) : NULL;
    if (up) {
        if (up->root == NULL) {
            error(lin, "type %s has no subtypes : expected `type %s ... { }`", up->tag, up->tag);
        }
        type_sub(up, tag, lin);
        return;
    }
    Type* t = calloc(1, sizeof(Type));
    *t = (Type) { .tag=tag, .kind=EMPTY, .evt=true, .path="" };
    type_add(t, lin);
    type_body(t, lin);
    if (t->kind!=EMPTY && t->kind!=CONST) {
        t->c = cat("Ceu_", under(tag+1));
    }
    line(&HEAD, lin);
    type_mark(t);
}

// (y :float, speed :float)
static void params (Func* f) {
    expect("(");
    while (!is(")")) {
        if (f->n == 16) {
            error(T1.lin, "too many parameters");
        }
        f->words[f->n] = word();
        f->ids[f->n]   = expect_id();
        f->pars[f->n] = type();
        if (weaks(f->pars[f->n])) {
            error(T0.lin, "a parameter of type `:T??` is not implemented");
        }
        check_word(f->words[f->n], f->pars[f->n], "parameter", T0.lin);
        f->n++;
        if (!is(")")) {
            expect(",");
        }
    }
    expect(")");
    expect("->");
}

static bool par_ref (Func* f, int i) {
    return compound(f->pars[i]) && f->words[i]!='o';
}

// The memory of a parameter is not in the function, which does not know where.
static void par_var (Func* f, int i, Var* v) {
    v->own = (f->words[i] == 'o');
    v->mut = (f->words[i]=='r' || v->own);
    v->lo  = v->own ? 1 : 0;
    v->hi  = 1;
    if (in_hand(v->type)) {
        v->lim   = true;
        v->epoch = EPOCH;
    }
}

static void func_head (Buf* b, Func* f, int lin) {
    bool ref = compound(f->ret) && f->word!='o';
    bool trl = f->control && !STEP;
    put(b, "static %s%s %s (%s", f->ret->c, ref ? "*" : "", f->c,
        trl ? (f->n ? "int trl, " : "int trl") : f->n ? "" : "void");
    for (int i=0; i<f->n; i++) {
        bool  ref = par_ref(f, i);
        char* id  = f->ids[i];
        put(b, "%s%s%s %s", i ? ", " : "", f->pars[i]->c, ref ? "*" : "", id);
        Var* v = var_add(id, ref ? cat(cat("(*",id),")") : id, false, f->pars[i], lin);
        v->ref = ref ? id : NULL;
        par_var(f, i, v);
    }
}

// func arduino.digital.read (n :int) -> :bool { `digitalRead($n)` }
// func twice (n :int) -> :int { 2*n }
static void stmt_func (void) {
    outermost("func");
    int   lin = T0.lin;
    bool  ctl = (T1.tk==T_TAG && !strcmp(T1.s,":control"));
    if (ctl) {
        next();
    }
    char* id  = expect_id();
    while (accept(".")) {
        id = cat(cat(id,"."), expect_tk(T_ID,"a name"));
    }
    if (!strncmp(id,"env.",4)) {        // env.sleep  -->  env1.sleep
        if (ENV == 0) {
            error(lin, "'%s' must be in an environment", id);
        }
        STEP = !strncmp(id, "env.step.", 9);
        Buf b = {0};
        put(&b, "env%d%s", ENV, id+3);
        id = b.s;
    }
    if (func_get(id) || var_get(id)) {
        error(lin, "'%s' is already declared", id);
    }
    if (NFUNCS == 256) {
        error(lin, "too many functions");
    }
    Func* f   = &FUNCS[NFUNCS++];
    int   old = NVARS;
    *f = (Func) { .id=id, .c=cat("f_",under(id)), .control=ctl };
    Fact* facts = FACTS;
    FACTS = NULL;
    params(f);
    f->word = word();
    f->ret  = type();
    if (f->ret->tuple) {                // always a new value
        if (f->word) {
            error(T0.lin, "return of a tuple has no word");
        }
        f->word = 'o';
    }
    check_word(f->word, f->ret, "return", T0.lin);
    struct { char* p; int lin; Tok t0, t1; } at = { P, LIN, T0, T1 };
    bool body = accept("{") && T1.tk==T_NAT;
    if (body) {
        next();
        body = is("}");                 // only a native
    }
    if (body) {
        char* s = T0.s;
        if (*s != ':') {
            line(&HEAD, lin);
            func_head(&HEAD, f, lin);
            char* c = native(s);
            put(&HEAD, ") { %s%s; }\n", f->ret==&TNIL ? "" : "return ",
                (compound(f->ret) && f->word!='o') ? cat(cat("&(",c),")") : c);
            expect("}");
            NVARS = old;
            STEP  = false;
            FACTS = facts;
            f->native = true;
            return;
        }
        error(T0.lin, "unexpected type in the native of a function");
    }
    P = at.p; LIN = at.lin; T0 = at.t0; T1 = at.t1;

    Buf dcls = DCLS, code = CODE, head = {0};
    int tab  = TAB;
    DCLS = CODE = (Buf) {0};
    bool emit = EMIT;
    FUNC  = f;
    TAB   = 0;
    DEPTH = 1;
    func_head(&head, f, lin);
    NEVER = false;
    VALUE = (f->ret != &TNIL);
    block(0);
    if (f->ret!=&TNIL && !NEVER) {
        error(lin, "function '%s' terminates with no value : expected type %s", id, f->ret->tag);
    }
    line(&BODIES, lin);
    put(&BODIES, "%s) {\n%s%s}\n\n", head.s, DCLS.s ? DCLS.s : "", CODE.s ? CODE.s : "");
    DCLS = dcls; CODE = code; NVARS = old; TAB = tab; FUNC = NULL; DEPTH = 0; STEP = false;
    FACTS = facts;
    EMIT = emit;
    NEVER = false;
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
    for (int i=0; i<f->n; i++) {
        if (in_hand(f->pars[i])) {
            error(lin, "a reference to a task as a parameter of a task is not implemented");
        }
    }
    Buf ref = {0};
    put(&ref, "struct Ceu_task_%s*", id);
    t->ref = (Type) { .tag=cat(":",id), .c=ref.s, .kind=TASKREF, .task=t };
    char* p  = P;
    int   l  = LIN;
    Tok   t0 = T0, t1 = T1;
    for (int n=0; ; ) {                 // skips a type
        n += is("(") - is(")");
        next();
        if (n==0 || T1.tk==T_EOF) break;
    }
    if (is("->")) {                     // -> :Rect -> :nil
        P = p; LIN = l; T0 = t0; T1 = t1;
        t->pub = type();
        check_last(t->pub, "public value", T0.lin);
        if (weaks(t->pub)) {
            error(T0.lin, "a public value with `:T??` is not implemented");
        }
        t->pub = (t->pub == &TNIL) ? NULL : t->pub;
        expect("->");
    } else {
        P = p; LIN = l; T0 = t0; T1 = t1;
    }
    bool never = !strcmp(T1.s, ":never");
    if (never) {
        next();
    } else {
        f->ret = type();
    }
    bool has = (!never && f->ret!=&TNIL);       // returns a value

    Buf dcls = DCLS, code = CODE, sets = {0};
    int old = NVARS, tab = TAB, lbl = NLBLS++;
    DCLS = CODE = (Buf) {0};
    TASK = t;
    TAB  = 2;
    DEPTH = 1;
    for (int i=0; i<f->n; i++) {
        Var* v = var_mem(f->ids[i], false, f->pars[i], par_ref(f,i), lin);
        par_var(f, i, v);
        put(&sets, "    %s = %s;\n", v->ref ? v->ref : v->c, f->ids[i]);
    }
    if (t->pub) {
        var_add("pub", "self->pub", true, t->pub, lin)->own = true;
    }
    NEVER  = false;
    RETURN = false;
    PUB    = false;
    EMIT   = false;
    Fact* facts = FACTS;
    FACTS  = NULL;
    VALUE  = has;
    int   lbl0 = LABEL0;
    LABEL0 = NLABELS;
    t->trails = block(0);
    LABEL0 = lbl0;
    FACTS  = facts;
    t->emits  = EMIT;
    if (has && !NEVER) {
        error(lin, "task '%s' terminates with no value : expected type %s", id, f->ret->tag);
    }
    if (RETURN || (!never && !NEVER)) {
        TAB = 3;
        if (RETURN) {
            put(&CODE, "        ret:;\n");
            stop(0, t->trails);
        }
        if (t->npoints) {
            out("self->at = %d;", DONE);
        }
        out("ceu_end(self->trl+%d);", t->trails);
        out(t->trails ? "ceu_dead(self);" : "self->trl = CEU_FREE;");
    }
    t->lbls   = NLBLS;
    if (never && !NEVER) {
        error(lin, "task '%s' terminates : expected type :nil", id);
    }

    put(&STRUCTS, "typedef struct Ceu_task_%s {\n    Ceu_Trl trl;\n", id);
    if (t->npoints) {
        put(&STRUCTS, "    uint8_t at;\n");
        put(&sets, "    self->at = 0;\n");
    }
    if (t->pub) {
        put(&STRUCTS, "    %s pub;\n", t->pub->c);
    }
    if (has) {
        put(&STRUCTS, "    %s ret;\n", f->ret->c);
    }
    put(&STRUCTS, "%s} Ceu_task_%s;\n", DCLS.s ? DCLS.s : "", id);
    put(&STRUCTS, "enum { CEU_N_%s = %d };\n", id, t->trails);
    put(&BODIES, "static void ceu_go_%s (Ceu_task_%s* self, int lbl) {\n", id, id);
    put(&BODIES, "    switch (lbl) {\n        case %d:\n            ;\n%s    }\n}\n\n", lbl, CODE.s ? CODE.s : "");
    put(&BODIES, "static void ceu_spawn_%s (Ceu_task_%s* self, int trl", id, id);
    for (int i=0; i<f->n; i++) {
        put(&BODIES, ", %s%s %s", f->pars[i]->c, par_ref(f,i) ? "*" : "", f->ids[i]);
    }
    put(&BODIES, ") {\n    self->trl = trl;\n%s", sets.s ? sets.s : "");
    put(&BODIES, "    ceu_stop(trl, %d, self);\n    ceu_go_%s(self, %d);\n}\n\n", t->trails, id, lbl);

    DCLS = dcls; CODE = code; NVARS = old; TAB = tab; TASK = NULL; DEPTH = 0;
    NEVER = false;
    EMIT  = false;
    NTASKS++;
}

// pool birds :Bird[5]      a vector of instances, and their trails
// pool birds :Bird[]       a list in the heap, and a trail that stands for it
static int stmt_pool (int trl) {
    no_func("pool");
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

// (0.33, 0.15)
static Buf task_args (Task* t, int level) {
    int lin = T0.lin;
    Buf b = {0};
    put(&b, "%s", "");
    expect("(");
    int n = 0;
    while (!is(")")) {
        Buf a = {0};
        arg(&a, &t->f, n++, level);
        put(&b, ", %s", a.s + (n>1 ? 2 : 0));
        if (!is(")")) {
            expect(",");
        }
    }
    expect(")");
    if (n < t->f.n) {
        error(lin, "too few arguments to '%s'", t->f.id);
    }
    return b;
}

// Reserves an instance, and starts it.
static char* instance (int trl, Task* t) {
    int lin = T0.lin;
    Buf b = task_args(t, DEPTH);
    Buf c = {0};
    put(&c, "%s_%d", t->f.id, ++NDCLS);
    line(&DCLS, lin);
    put(&DCLS, "%sCeu_task_%s %s;\n", TASK ? "    " : "static ", t->f.id, c.s);
    char* v = TASK ? cat("self->",c.s) : c.s;
    out("ceu_spawn_%s(&%s, %s%s);", t->f.id, v, trail(trl), b.s);
    return v;
}

// spawn { ... }        a branch in parallel with what follows, up to the end of
// the block
static int spawn_block (int trl) {
    no_func("spawn` with no pool, as `spawn @ts T()");
    pub_set("spawn");
    yield();
    Start start = { .up=START };
    START = &start;
    Buf par = {0}, abort = {0};
    put(&par, "CEU_PAR_%d", ++NPARS);
    put(&abort, "CEU_ABORT(%s, %s, %s);", trail(trl), par.s, TASK ? "self" : "NULL");
    start.abort = abort.s;
    bool  emit = EMIT;
    Loop* loop = LOOP;
    char* on   = LOOP_ON;
    Buf   up   = CODE;
    int   lbl  = NLBLS++;
    bool  old  = SPAWN;
    EMIT = false;
    LOOP = NULL;
    LOOP_ON = NULL;
    SPAWN = true;
    CODE = (Buf) {0};
    Fact* f0 = FACTS;
    int n = block(trl);
    FACTS = f0;
    Buf code = CODE;
    CODE = up;
    SPAWN = old;
    LOOP = loop;
    LOOP_ON = on;
    START = start.up;
    if (start.v) {
        put(&STRUCTS, "enum { %s = %d };\n", par.s, n);
        out("%s = 1;", start.v);
    }
    if (EMIT) {
        busy(trl + n);
    }
    if (TASK) {
        out("ceu_go_%s(self, %d);", TASK->f.id, lbl);
    } else {
        out("ceu_go(%d);", lbl);
    }
    if (EMIT) {
        back(trl + n);
    }
    left(&start);
    if (start.v) {
        out("%s = 0;", start.v);
    }
    out("if (0) {");                    // only from its `case`
    put(&CODE, "%*scase %d:\n%s", (TAB-1)*4, "", lbl, code.s ? code.s : "");
    out("    return;");
    out("}");
    NEVER = false;
    HOLD  = n;
    n += EMIT;
    EMIT = EMIT || emit;
    return n;
}

// spawn Bird(0.33, 0.15)           the memory is static, or in the parent task
// spawn @birds Bird(0.33, 0.15)    does nothing if the pool is full
static int stmt_spawn (int trl, Exp* e) {
    if (is("{")) {
        if (e) {
            error(T0.lin, "`spawn { ... }` has no value");
        }
        return spawn_block(trl);
    }
    if (FUNC && !FUNC->control) {
        control("spawn");
    }
    int   lin  = T0.lin;
    Type* pool = NULL;
    char* v    = NULL;
    int   level = 0;        // of the block of the pool
    if (accept("@")) {
        char* p = expect_id();
        Var*  x = var_get(p);
        if (x==NULL || x->type->kind!=POOL) {
            error(lin, "pool '%s' is not declared", p);
        }
        pool  = x->type;
        v     = x->c;
        level = x->lo;
    }
    char* id = expect_id();
    Task* t  = task_get(id);
    if (t == NULL) {
        error(lin, "task '%s' is not declared", id);
    }
    if (pool && pool->task!=t) {
        error(lin, "expected task '%s' : have '%s'", pool->task->f.id, id);
    }
    if (t->emits) {
        control("spawn");
    }
    if (pool == NULL) {
        no_func("spawn` with no pool, as `spawn @ts T()");
        if (t->emits) {
            busy(trl + t->trails);
        }
        char* x = instance(trl, t);
        if (e) {
            REFS = true;
            *e = (Exp) { .s=cat(cat("(&",x),")"), .type=&t->ref, .lim=true };
        }
        if (t->emits) {
            back(trl + t->trails);
        }
        HOLD = t->trails;
        return t->trails + t->emits;
    }
    Buf b = task_args(t, level);
    char* ref = "";
    if (e) {
        REFS = true;
        *e  = (Exp) { .type=opt_type(&t->ref,false,lin), .lim=true };
        e->s = var_new("ref", false, e->type, lin)->c;
        NVARS--;
        out("%s = NULL;", e->s);
        ref = cat(e->s, " = ");
    }
    if (t->emits) {
        busy(trl);
    }
    if (pool->size) {
        out("for (int i=0; i<%d; i++) {", pool->size);
        out("    if (%s[i].trl == CEU_FREE) {", v);
        if (e) {
            out("        %s&%s[i];", ref, v);
        }
        out("        ceu_spawn_%s(&%s[i], %s+i*%d%s);", id, v, pool->trl, t->trails, b.s);
        out("        break;");
        out("    }");
        out("}");
    } else {
        out("{");
        out("    Ceu_Slot* slot = ceu_slot(&%s, sizeof(Ceu_task_%s), %d);", v, id, t->trails);
        if (e) {
            out("    if (slot) %s(Ceu_task_%s*)(slot+1);", ref, id);
        }
        out("    if (slot) ceu_spawn_%s((Ceu_task_%s*)(slot+1), slot->trl%s);", id, id, b.s);
        out("}");
    }
    if (t->emits) {
        back(trl);
    }
    return t->emits;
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
    bool tail = TAIL;
    TAIL = false;
    line(&CODE, T1.lin);
    NEVER = false;
    TRL   = trl;
    if (CALL) {
        error(T1.lin, "a call of a `func :control` must be a whole statement or value");
    }
    if (accept("await")) {
        int n = stmt_await(trl, NULL);
        yield();
        return n;
    } else if (accept("loop")) {
        return stmt_loop(trl);
    } else if (accept("if")) {
        return stmt_if(trl, tail);
    } else if (accept("ifs")) {
        return stmt_ifs(trl, tail, NULL);
    } else if (accept("match")) {
        int   lin = T0.lin;
        int   old = NVARS;
        Var*  v   = match_var();
        Exp   e;
        int   n   = value(trl, NULL, &e);
        char* set = it_new(e, lin);
        if (set) {
            out("%s;", set);
        }
        Match m = match(v, lin);
        int   k = stmt_ifs(trl, tail, &m);
        NVARS = old;
        return (k > n) ? k : n;
    } else if (accept("return")) {
        return stmt_return(trl);
    } else if (accept("par")) {
        return stmt_par(trl, PAR);
    } else if (accept("watching")) {
        return stmt_par(trl, WATCHING);
    } else if (accept("until") || accept("while") || accept("break")) {
        stmt_break();
    } else if (accept("goto")) {
        stmt_goto();
    } else if (T1.tk == T_LBL) {
        next();
        stmt_label();
    } else if (accept("val") || accept("var") || accept("own")) {
        return stmt_dcl(trl);
    } else if (!tail && accept("(")) {
        return stmt_open(trl, NULL);
    } else if (accept("set")) {
        return stmt_set(trl);
    } else if (accept("emit")) {
        int n = stmt_emit(trl);
        yield();
        return n;
    } else if (accept("type")) {
        stmt_type();
    } else if (accept("func")) {
        stmt_func();
    } else if (T1.tk==T_NAT && !tail) {
        next();
        stmt_native();
    } else if (accept("task")) {
        stmt_task();
    } else if (accept("pool")) {
        int n = stmt_pool(trl);
        HOLD = n;
        return n;
    } else if (accept("spawn")) {
        int n = stmt_spawn(trl, NULL);
        yield();
        return n;
    } else if (tail) {
        int   lin = T1.lin;
        Func* f   = FUNC ? FUNC : &TASK->f;
        Exp   e   = expr_as(f->ret);
        int   n   = called(trl, &e, lin);
        finish(result(f, e, lin));
        return n;
    } else if (T1.tk == T_ID) {
        int   lin = T1.lin;
        bool  call;
        Exp   e   = call_or_name(&call);
        if (!call) {
            error(lin, "expected a statement");
        }
        int n = called(trl, &e, lin);
        if (n == 0) {
            out("%s;", e.s);
        }
        return n;
    } else {
        expected("a statement");
    }
    return 0;
}

// s where { y = a ; z = b }        declares the names before the statement
static int stmt (int trl, bool value) {
    struct { char* p; int lin; Tok t0, t1; } old = { P, LIN, T0, T1 }, end;
    int depth = 0;
    do {                                // searches for the `where`
        if (is("{") || is("(") || is("[")) depth++;
        if (is("}") || is(")") || is("]")) depth--;
        next();
    } while (T1.tk!=T_EOF && depth>=0 && !(depth==0 && (T1.nl || is("where") || is("}"))));
    bool where = (depth==0 && !T1.nl && is("where"));
    int  v0 = NVARS;
    int  nw = 0;
    if (where) {
        line(&CODE, T1.lin);
        next();
        expect("{");
        while (!is("}")) {
            if (!T1.nl && strcmp(T0.s,"{")) {
                expected("a new line");
            }
            T0.s = "where";
            int n = stmt_dcl(trl);
            nw = (n > nw) ? n : nw;
        }
        expect("}");
    }
    TAIL = value && is("}");
    int v1 = NVARS;
    end.p = P; end.lin = LIN; end.t0 = T0; end.t1 = T1;
    P = old.p; LIN = old.lin; T0 = old.t0; T1 = old.t1;

    HOLD = 0;
    int n = stmt_one(trl);
    if (CALL) {
        error(T0.lin, "a call of a `func :control` must be a whole statement or value");
    }
    if (where) {
        if (!is("where")) {
            expected("where");
        }
        P = end.p; LIN = end.lin; T0 = end.t0; T1 = end.t1;
        memmove(&VARS[v0], &VARS[v1], (NVARS-v1)*sizeof(Var));
        NVARS -= v1-v0;
    }
    return (n > nw) ? n : nw;
}

// The tasks of a block keep their trails up to its end, which stops them.
static int stmts (int trl) {
    bool value = VALUE;
    VALUE = false;
    int max = 0;
    int cur = trl;
    static int nblocks = 0;
    Block  blk = { .id=++nblocks, .cur=trl, .start=START, .main=(DEPTH == (TASK ? 2 : 0)) };
    Block* out = BLOCK;
    int    lbl = NLABELS;
    BLOCK = &blk;
    if (blk.main) {
        labels(&blk);
    }
    while (T1.tk!=T_EOF && !is("}")) {
        if (!T1.nl && strcmp(T0.s,"{")) {
            expected("a new line");
        }
        HOLD = 0;
        blk.n++;
        if (is("val") || is("var") || is("own") || is("pool")) {
            blk.dcl = blk.n;
        }
        int n = stmt(cur, value);
        int hold = HOLD;
        HOLD = 0;
        if (cur-trl+n > max) {
            max = cur-trl+n;
        }
        cur += hold;
        blk.cur = cur;
    }
    if (blk.go) {
        put(&STRUCTS, "enum { CEU_END_%d = %d };\n", blk.id, trl+max);
    }
    BLOCK   = out;
    NLABELS = lbl;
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
    DEPTH++;
    int n = stmts(trl);
    DEPTH--;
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

static int subs (Type* t) {
    int n = 0;
    for (int i=0; i<NTYPES; i++) {
        n += (TYPES[i]!=t && sub(t,TYPES[i]));
    }
    return n;
}

// The number of each type, followed by the ones of its subtypes.
static void number (FILE* o, Type* t) {
    if (EVTS == 256-8-17) {
        fprintf(stderr, "ceu : too many types\n");
        exit(1);
    }
    char* c = under(t->tag + 1);
    fprintf(o, "enum { EVT_%s = EVT_ENV+%d };\n", c, EVTS++);
    if (t->root) {
        fprintf(o, "enum { CEU_SUBS_%s = %d };\n", c, subs(t));
    }
    for (int i=0; i<NTYPES; i++) {
        if (TYPES[i]->up == t) {
            number(o, TYPES[i]);
        }
    }
}

// What the type adds to the `struct` of its root.
static void layout (Buf* b, Type* t) {
    for (int i=t->n0; i<t->n; i++) {
        Field* f = &t->fs[i];
        put(b, " %s%s %s%s;", f->type->c, (f->word && f->word!='o') ? "*" : "", t->tuple ? "_" : "", f->id);
    }
    if (t->pay && (t->up==NULL || t->up->pay==NULL)) {
        put(b, " %s v;", t->alias->c);
    }
    Buf u = {0};
    for (int i=0; i<NTYPES; i++) {
        if (TYPES[i]->up == t) {
            Buf x = {0};
            layout(&x, TYPES[i]);
            if (x.n) {
                put(&u, " struct {%s } _%s;", x.s, strrchr(TYPES[i]->tag,'.')+1);
            }
        }
    }
    if (u.n) {
        put(b, " union {%s };", u.s);
    }
}

// The external values: tags in sequence, with values in sequence, are one test.
typedef struct { Type *a, *b; bool gap; } Run;

// The last one has no test: the other tags have no value.
static void run_end (FILE* o, Run* r, bool last) {
    if (r->a) {
        char* a = under(r->a->tag + 1);
        char* b = under(r->b->tag + 1);
        if (r->a == r->b) {
            if (!last) fprintf(o, "    if (tag == EVT_%s)", a);
            fprintf(o, "    return %s;\n", r->a->val);
        } else {
            if (!last) fprintf(o, "    if (tag>=EVT_%s && tag<=EVT_%s)", a, b);
            fprintf(o, "    return tag - EVT_%s + %s;\n", a, r->a->val);
        }
    }
    *r = (Run) {0};
}

// Is there any? In the order of the tags.
static bool vals (FILE* o, Type* t, Run* r) {
    bool any = (t->val != NULL);
    if (o) {
        if (!(r->b && !r->gap && t->val && is_int(r->b->val) && is_int(t->val) && atol(t->val)==atol(r->b->val)+1)) {
            if (t->val) {
                run_end(o, r, false);
                r->a = t;
            }
        }
        if (t->val) {
            r->b = t;
        }
        r->gap = (t->val == NULL);
    }
    for (int i=0; i<NTYPES; i++) {
        if (TYPES[i]->up == t) {
            any = vals(o, TYPES[i], r) || any;
        }
    }
    return any;
}

// The content of two values of the type, or of what the subtype adds.
static void type_eq (FILE* o, Type* t) {
    for (int i=t->n0; i<t->n; i++) {
        Field* f = &t->fs[i];
        if (f->word=='o' || (f->word==0 && f->type->root)) {
            Type* x = f->type->root ? f->type->root : f->type;
            fprintf(o, "    if (!ceu_eq_%s(&a->%s, &b->%s)) return false;\n", x->c+4, f->c, f->c);
        } else if (f->type->kind==OPT && f->type->has) {
            fprintf(o, "    if (a->%s.has!=b->%s.has || (a->%s.has && a->%s.v!=b->%s.v)) return false;\n", f->c, f->c, f->c, f->c, f->c);
        } else if (f->type == &TBYTES) {
            fprintf(o, "    if (strcmp(a->%s, b->%s)) return false;\n", f->c, f->c);
        } else {
            fprintf(o, "    if (a->%s != b->%s) return false;\n", f->c, f->c);
        }
    }
    if (t->pay && (t->up==NULL || t->up->pay==NULL)) {
        fprintf(o, "    if (a->%s != b->%s) return false;\n", t->pay, t->pay);
    }
    for (int i=0; i<NTYPES; i++) {
        if (TYPES[i]->up == t) {
            char* c = under(TYPES[i]->tag + 1);
            fprintf(o, "    if (CEU_IS(a->tag, %s)) {\n", c);
            type_eq(o, TYPES[i]);
            fprintf(o, "    }\n");
        }
    }
}

static void type_c (FILE* o, Type* t) {
    if (t->root) {
        Buf b = {0};
        put(&b, "%s", "");
        layout(&b, t);
        fprintf(o, "typedef struct { uint8_t tag;%s } %s;\n", b.s, t->c);
        if (vals(NULL, t, NULL)) {
            fprintf(o, "static inline long ceu_as_%s (uint8_t tag) {\n", under(t->tag+1));
            Run run = {0};
            vals(o, t, &run);
            run_end(o, &run, true);
            fprintf(o, "}\n");
        }
    } else if (t->kind == OPT) {
        if (t->has) {
            fprintf(o, "typedef struct { bool has; %s v; } %s;\n", t->alias->c, t->c);
        }
    } else if (t->kind == OPAQUE) {
        fprintf(o, "typedef %s %s;\n", t->val, t->c);
    } else if (t->alias && t->kind!=CONST) {
        fprintf(o, "typedef %s %s;\n", t->alias->c, t->c);
    } else if (t->kind == RECORD) {
        Buf b = {0};
        put(&b, "%s", "");
        layout(&b, t);
        fprintf(o, "typedef struct {%s } %s;\n", b.s, t->c);
    }
}

// A type is only complete at the end, so HEAD has its index, after a `\1`.
static void head (FILE* o) {
    for (char* p=HEAD.s; p && *p; p++) {
        if (*p == '\1') {
            Type* t = TYPES[strtol(p+1,&p,10)];
            type_c(o, t);
            if (t->eq) {
                fprintf(o, "static bool ceu_eq_%s (%s* a, %s* b) {\n", t->c+4, t->c, t->c);
                if (t->root) {
                    fprintf(o, "    if (a->tag != b->tag) return false;\n");
                }
                type_eq(o, t);
                fprintf(o, "    return true;\n}\n");
            }
        } else {
            fputc(*p, o);
        }
    }
}

// What the program awaits, so that the environment only generates these events:
//  - CEU_AWAIT_pin_2
//  - CEU_AWAITS_pin(F), a list F(EVT_pin_2,2) ...      if `:pin` has subtypes
// To await `:pin` is to await all its subtypes.
static void awaits (FILE* o) {
    bool sup = false;
    for (int i=0; i<NTYPES; i++) {
        Type* t = TYPES[i];
        if (t->used) {
            fprintf(o, "#define CEU_AWAIT_%s\n", under(t->tag+1));
            sup = sup || subs(t);
        }
        if (t->root == t) {
            fprintf(o, "#define CEU_AWAITS_%s(F)", under(t->tag+1));
            for (int j=0; j<NTYPES; j++) {
                bool used = false;
                for (Type* x=TYPES[j]; x; x=x->up) {
                    used = used || x->used;
                }
                if (used && TYPES[j]->root==t && TYPES[j]->val) {
                    fprintf(o, " F(EVT_%s,%s)", under(TYPES[j]->tag+1), TYPES[j]->val);
                }
            }
            fprintf(o, "\n");
        }
    }
    if (sup) {
        fprintf(o, "#define CEU_SUPER\n");
    }
}

// The number of subtypes of an event that the program awaits.
static void super (FILE* o) {
    bool any = false;
    for (int i=0; i<NTYPES; i++) {
        Type* t = TYPES[i];
        if (t->used && subs(t)) {
            if (!any) {
                fprintf(o, "static int ceu_subs (int evt) {\n");
            }
            any = true;
            char* c = under(t->tag + 1);
            fprintf(o, "    if (evt == EVT_%s) return CEU_SUBS_%s;\n", c, c);
        }
    }
    if (any) {
        fprintf(o, "    return 0;\n}\n\n");
    }
}

// The functions that the loop calls, in the environment `i`, or NULL.
static Func* env_func (int i, const char* id, Type* ret, bool dt) {
    Buf b = {0};
    put(&b, "env%d.%s", i, id);
    Func* f = func_get(b.s);
    if (f == NULL) {
        return NULL;
    }
    bool quit = !strncmp(id, "step", 4) && f->ret==&TBOOL;
    if (f->n!=dt || (dt && f->pars[0]!=&TINT) || (f->ret!=ret && !quit)) {
        fprintf(stderr, "ceu : invalid type of 'env.%s' : expected (%s) -> %s\n",
                id, dt ? ":int" : "", !strncmp(id,"step",4) ? ":nil or :bool" : ret->tag);
        exit(1);
    }
    return f;
}

static void step (FILE* o, int nenvs, const char* id) {
    for (int i=1; i<=nenvs; i++) {
        Func* f = env_func(i, id, &TNIL, false);
        if (f) {
            fprintf(o, f->ret==&TBOOL ? "        if (%s()) break;\n" : "        %s();\n", f->c);
        }
    }
}

// The main loop. The first environment sleeps, and the others never wait.
static void loop (FILE* o, int nenvs) {
    Func* sleep = env_func(1, "sleep", &TINT, true);
    if (sleep == NULL) {
        fprintf(stderr, "ceu : the environment has no 'env.sleep'\n");
        exit(1);
    }
    fprintf(o, "\nint main (void) {\n    ceu_go(0);\n    while (1) {\n");
    fprintf(o, "        long dt = ceu_next();\n");
    if (nenvs > 1) {
        fprintf(o, "        if (dt<0 || dt>1000) dt = 1000;\n");
    }
    fprintf(o, "        dt = %s(dt);\n", sleep->c);
    step(o, nenvs, "step.pre");
    if (CLOCK) {
        fprintf(o, "        ceu_clock(dt);\n");
    }
    if (type_find(":clock")->used) {
        fprintf(o, "        ceu_emit(EVT_clock, &dt);\n");
    }
    step(o, nenvs, "step.pos");
    fprintf(o, "    }\n");
    for (int i=nenvs; i>=1; i--) {
        Func* f = env_func(i, "finalize", &TNIL, false);
        if (f) {
            fprintf(o, "    %s();\n", f->c);
        }
    }
    fprintf(o, "    return 0;\n}\n");
}

static void generate (FILE* o, int nenvs) {
    if (NLBLS > 256) {
        fprintf(stderr, "ceu : too many awaits\n");
        exit(1);
    }
    if (TRAILS > 253) {
        fprintf(stderr, "ceu : too many trails\n");
        exit(1);
    }
    static const struct { bool* on; const char* def; } DEFS[] = {
        {&CLOCK,"CLOCK"}, {&HEAP,"HEAP"}, {&EMITS,"EMIT"}, {&REFS,"REFS"}, {&WEAK,"WEAK"}, {&AWAIT_TASK,"AWAIT_TASK"}
    };
    for (size_t i=0; i<sizeof(DEFS)/sizeof(DEFS[0]); i++) {
        if (*DEFS[i].on) {
            fprintf(o, "#define CEU_%s\n", DEFS[i].def);
        }
    }
    if (NTASKS > 0) {
        fprintf(o, "#define CEU_TASKS\n");
    }
    fprintf(o, "#define CEU_TRAILS %d\n", TRAILS);
    awaits(o);
    fprintf(o, "#include \"ceu.h\"\n\n");
    for (int i=0; i<NTYPES; i++) {
        if (TYPES[i]->evt && TYPES[i]->up==NULL) {
            number(o, TYPES[i]);
        }
    }
    head(o);
    fprintf(o, "\n");
    fprintf(o, "%s\n", STRUCTS.s ? STRUCTS.s : "");
    fprintf(o, "%s\n", DCLS.s ? DCLS.s : "");
    fprintf(o, "%s", BODIES.s ? BODIES.s : "");
    if (NTASKS > 0) {
        fprintf(o, "static void ceu_go_task (void* self, int lbl) {\n");
        for (int i=0; i<NTASKS; i++) {
            fprintf(o, "    if (lbl < %d) { ceu_go_%s(self, lbl); return; }\n", TASKS[i].lbls, TASKS[i].f.id);
        }
        fprintf(o, "}\n\n");
    }
    super(o);
    fprintf(o, "static void ceu_go (int lbl) {\n    switch (lbl) {\n        case 0:\n            ;\n");
    fprintf(o, "%s    }\n}\n", CODE.s ? CODE.s : "");
    loop(o, nenvs);
}

///////////////////////////////////////////////////////////////////////////////
// BUILD: env.cfg, a table with what the C compiler needs, as in Atmos
///////////////////////////////////////////////////////////////////////////////

static Buf CC_FLAGS, CC_SRCS, LD_FLAGS;     // of the command
static char* CC_BIN = "cc";

static void quote (Buf* b, const char* opt, const char* s, int lin) {
    if (strchr(s, '\'')) {
        error(lin, "invalid path or flag : %s", s);
    }
    put(b, " '%s%s'", opt, s);
}

// A value of env.cfg. The paths are relative to its directory.
static void cfg_value (const char* key, const char* dir) {
    char* s = expect_tk(T_STR, "a string");
    int   lin = T0.lin;
    s = slice(s+1, s+strlen(s)-1);
    char* path = (s[0] == '/') ? s : cat(cat(dir,"/"), s);
    if (!strcmp(key, "pkg")) {
        Buf q = {0};
        quote(&q, "", s, lin);
        put(&CC_FLAGS, " $(pkg-config --cflags%s)", q.s);
        put(&LD_FLAGS, " $(pkg-config --libs%s)", q.s);
    } else if (!strcmp(key, "cc.bin")) {
        CC_BIN = s;
    } else if (!strcmp(key, "cc.inc")) {
        quote(&CC_FLAGS, "-I", path, lin);
    } else if (!strcmp(key, "cc.flags")) {
        quote(&CC_FLAGS, "", s, lin);
    } else if (!strcmp(key, "cc.src")) {
        glob_t g;
        if (glob(path, 0, NULL, &g) != 0) {
            error(lin, "no such file : %s", path);
        }
        for (size_t i=0; i<g.gl_pathc; i++) {
            quote(&CC_SRCS, "", g.gl_pathv[i], lin);
        }
        globfree(&g);
    } else if (!strcmp(key, "ld.lib")) {
        quote(&LD_FLAGS, "", path, lin);
    } else if (!strcmp(key, "ld.flags")) {
        quote(&LD_FLAGS, "", s, lin);
    } else {
        error(lin, "invalid field : %s", key);
    }
}

// [ k="v", k=["v1","v2"], k=[k=...] ]
static void cfg_table (const char* key, const char* dir) {
    expect("[");
    while (!is("]")) {
        if (T1.tk == T_STR) {
            cfg_value(key, dir);
        } else {
            char* k = expect_tk(T_ID, "a field");
            k = *key ? cat(cat(key,"."), k) : k;
            expect("=");
            if (is("[")) {
                cfg_table(k, dir);
            } else {
                cfg_value(k, dir);
            }
        }
        if (!is("]")) {
            expect(",");
        }
    }
    expect("]");
}

static void cfg (const char* dir) {
    quote(&CC_FLAGS, "-I", dir, 0);
    char* path = cat(dir, "/env.cfg");
    FILE* f = fopen(path, "r");
    if (f == NULL) {
        return;
    }
    fclose(f);
    FILE_ = path;
    P     = read_all(path);
    LIN   = 1;
    T0 = T1 = (Tok) {0};
    next();
    cfg_table("", dir);
    if (T1.tk != T_EOF) {
        expected("end of file");
    }
}

int main (int argc, char** argv) {
    char* envs[8];
    int   n    = 0;
    char* prog = NULL;
    bool  c    = false;
    bool  ok   = true;
    for (int i=1; i<argc; i++) {
        if (!strncmp(argv[i],"--env=",6) && n<8) {
            char* d = cat(argv[i]+6, "");
            size_t z = strlen(d);
            while (z>1 && d[z-1]=='/') d[--z] = '\0';
            envs[n++] = d;
        } else if (!strcmp(argv[i], "--emit=c")) {
            c = true;
        } else if (!strcmp(argv[i], "--no-line")) {
            LINE = false;
        } else if (argv[i][0]=='-' || prog) {
            ok = false;
        } else {
            prog = argv[i];
        }
    }
    if (!ok || n==0 || prog==NULL) {
        fprintf(stderr, "usage: ceu --env=<dir> [--env=<dir>] [--emit=c] [--no-line] prog.ceu\n"
                        "  builds build/prog, or prints its C (--no-line: with no `#line`)\n");
        return 1;
    }

    static Type clock = { .tag=":clock", .c="Ceu_clock", .kind=NEW, .alias=&TINT, .num='i', .min=32, .max=64, .path="", .evt=true };
    put(&HEAD, "typedef long Ceu_clock;\n");
    type_add(&clock, 0);

    for (int i=0; i<n; i++) {
        ENV = i + 1;
        file(cat(envs[i], "/env.ceu"));
    }
    ENV = 0;
    file(prog);
    matches_end();
    if (c) {
        generate(stdout, n);
        return 0;
    }

    char* name = strrchr(prog,'/') ? strrchr(prog,'/')+1 : prog;
    char* dot  = strrchr(name, '.');
    char* out  = cat("build/", slice(name, dot ? dot : name+strlen(name)));
    mkdir("build", 0777);
    FILE* o = fopen(cat(out,".c"), "w");
    if (o == NULL) {
        fprintf(stderr, "ceu : cannot write '%s.c'\n", out);
        return 1;
    }
    generate(o, n);
    fclose(o);
    for (int i=0; i<n; i++) {
        cfg(envs[i]);
    }
    Buf cmd = {0};
    put(&cmd, "%s -I'" CEU_DIR "'%s", CC_BIN, CC_FLAGS.s);
    quote(&cmd, "", cat(out,".c"), 0);
    put(&cmd, "%s -o", CC_SRCS.s ? CC_SRCS.s : "");
    quote(&cmd, "", out, 0);
    put(&cmd, "%s", LD_FLAGS.s ? LD_FLAGS.s : "");
    return system(cmd.s) != 0;
}
