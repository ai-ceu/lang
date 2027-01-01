// Ceu: compiler to C, in one pass.
//  ceu [--no-line] file.ceu > file.c

#include <ctype.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

typedef enum { T_EOF, T_ID, T_TAG, T_INT, T_FLOAT, T_CLOCK, T_STR, T_CHR, T_SYM } TK;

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
        "<--", "<-", "=>", "==", "!=", "<=", ">=", "&&", "||", "+=", "-=",
        "*=", "/=", "{", "}", "(", ")", "[", "]", ",", ".", "=", "+", "-",
        "*", "/", "%", "<", ">", "!", "&", NULL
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
        "await", "else", "false", "if", "import", "in", "loop", "on", "par",
        "pin", "set", "spawn", "task", "true", "val", "var", "with", NULL
    };
    for (int i=0; KEYS[i]; i++) {
        if (is(KEYS[i])) {
            expected("a name");
        }
    }
    return expect_tk(T_ID, "a name");
}

///////////////////////////////////////////////////////////////////////////////
// VARIABLES
///////////////////////////////////////////////////////////////////////////////

typedef struct { char* id; char* c; bool mut; } Var;

static Var VARS[256];       // the visible ones, the innermost last
static int NVARS = 0;
static int NDCLS = 0;       // all variables, to have unique names in C

static Buf HEAD, DCLS, CODE;
static int NLBLS = 1;       // `case` labels (0 is the start)
static int TRAILS = 1;
static bool CLOCK = false;

static Var* var_get (const char* id) {
    for (int i=NVARS-1; i>=0; i--) {
        if (!strcmp(VARS[i].id, id)) {
            return &VARS[i];
        }
    }
    return NULL;
}

static void line (Buf* b, int lin) {
    if (LINE) {
        put(b, "#line %d \"%s\"\n", lin, FILE_);
    }
}

// Every variable is static: its value survives an `await`.
static Var* var_new (char* id, bool mut, const char* type, int lin) {
    if (NVARS == 256) {
        error(lin, "too many variables");
    }
    Buf c = {0};
    put(&c, "%s_%d", id, ++NDCLS);
    line(&DCLS, lin);
    put(&DCLS, "static %s %s;\n", type, c.s);
    VARS[NVARS] = (Var) { id, c.s, mut };
    return &VARS[NVARS++];
}

///////////////////////////////////////////////////////////////////////////////
// EXPRESSIONS: the C text, and the type when it is a literal
//
// Precedences and arithmetic are the ones of C: an expression is copied.
// A literal inside an operation is `long`, the type `:int` (`int` has 16
// bits in AVR).
///////////////////////////////////////////////////////////////////////////////

typedef struct { char* s; const char* type; } Exp;      // type: NULL if unknown

static Exp expr (void);

// [ '%', x=10, y=20 ]  -->  { '%', .x=10, .y=20 }
static char* record (void) {
    Buf b = {0};
    accept("&");
    expect("[");
    put(&b, "{ ");
    while (!is("]")) {
        if (T1.tk == T_CHR) {
            next();
            put(&b, "%s", T0.s);
        } else {
            put(&b, ".%s=", expect_id());
            expect("=");
            put(&b, "%s", (is("[") || is("&")) ? record() : expr().s);
        }
        if (!is("]")) {
            expect(",");
            if (!is("]")) {
                put(&b, ", ");
            }
        }
    }
    expect("]");
    put(&b, " }");
    return b.s;
}

static char* arg (void) {
    return (is("[") || is("&")) ? record() : expr().s;
}

// f(a,b)   f <- a   f &[...]   f(a) <-- b
static Exp call_or_name (void) {
    int   lin = T1.lin;
    char* id  = expect_id();
    Var*  var = var_get(id);
    Buf   b   = {0};
    put(&b, "%s", var ? var->c : id);
    bool dot = false;
    while (is(".") && !T1.nl) {
        next();
        dot = true;
        put(&b, "%s%s", var ? "." : "_", expect_tk(T_ID,"a name"));
    }
    if (var == NULL && !dot) {
        error(lin, "variable '%s' is not declared", id);
    }

    bool call = false;
    bool args = false;
    if (is("(") && !T1.nl) {
        next();
        call = true;
        put(&b, "(");
        while (!is(")")) {
            put(&b, "%s%s", args ? ", " : "", arg());
            args = true;
            if (!is(")")) {
                expect(",");
            }
        }
        expect(")");
        put(&b, ")");
    }
    if (is("<-") || is("<--") || (is("&") && !T1.nl)) {
        if (call) {
            b.s[--b.n] = '\0';      // reopens the call
        } else {
            put(&b, "(");
        }
        call = true;
        if (!accept("<-")) accept("<--");
        put(&b, "%s%s)", args ? ", " : "", arg());
    }
    if (call && var) {
        error(lin, "'%s' is a variable, not a function", id);
    }
    return (Exp) { b.s, NULL };
}

static Exp prim (void) {
    switch (T1.tk) {
        case T_INT:
        case T_CLOCK:
            next();
            return (Exp) { T0.s, "long" };
        case T_FLOAT:
            next();
            return (Exp) { T0.s, "double" };
        case T_STR:
            next();
            return (Exp) { T0.s, "const char*" };
        case T_TAG:
            next();
            for (char* p=T0.s; *p; p++) if (*p == '.') *p = '_';
            return (Exp) { cat("TAG_",T0.s+1), "int" };
        default:
            break;
    }
    if (is("true") || is("false")) {
        next();
        return (Exp) { T0.s, "bool" };
    } else if (is("-") || is("!")) {
        next();
        char* op = T0.s;
        Exp e = prim();
        return (Exp) { cat(op,e.s), e.type };
    } else if (accept("(")) {
        Exp e = expr();
        expect(")");
        if (e.type == NULL) {
            Buf b = {0};
            put(&b, "(%s)", e.s);
            e.s = b.s;
        }
        return e;
    } else if (accept("if")) {          // if c => a => b
        Buf b = {0};
        put(&b, "(%s", expr().s);
        expect("=>");
        Exp t = expr();
        put(&b, " ? %s", t.s);
        expect("=>");
        Exp f = expr();
        put(&b, " : %s)", f.s);
        return (Exp) { b.s, (t.type && f.type && !strcmp(t.type,f.type)) ? t.type : NULL };
    } else if (T1.tk == T_ID) {
        return call_or_name();
    }
    expected("an expression");
    return (Exp) {0};
}

static char* operand (Exp e) {
    bool isint = e.type && !strcmp(e.type,"long");
    return isint ? cat(e.s,"L") : e.s;
}

static Exp expr (void) {
    static const char* OPS[] = {
        "==", "!=", "<=", ">=", "&&", "||", "+", "-", "*", "/", "%", "<", ">", NULL
    };
    Exp e = prim();
    while (!T1.nl) {
        bool op = false;
        for (int i=0; OPS[i]; i++) {
            op = op || is(OPS[i]);
        }
        if (!op) {
            break;
        }
        next();
        char* o = T0.s;
        Buf b = {0};
        put(&b, "%s %s ", operand(e), o);
        put(&b, "%s", operand(prim()));
        e = (Exp) { b.s, NULL };
    }
    return e;
}

///////////////////////////////////////////////////////////////////////////////
// STATEMENTS: generate CODE, and return the number of trails they use
///////////////////////////////////////////////////////////////////////////////

static int  TAB  = 3;
static bool LOOP_ON = false;    // inside a `loop on`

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

// :pin  :mouse.button.dn
static char* event (void) {
    char* s = expect_tk(T_TAG, "an event") + 1;
    for (char* p=s; *p; p++) if (*p == '.') *p = '_';
    return s;
}

// &[n=2]  -->  evt->n != 2 || ...      NULL: no pattern
static char* pattern (const char* evt) {
    if (T1.nl || !(is("&") || is("["))) {
        return NULL;
    }
    Buf b = {0};
    accept("&");
    expect("[");
    do {
        char* id = expect_id();
        expect("=");
        put(&b, "%s((Ceu_%s*)ceu_val)->%s != %s", b.n ? " || " : "", evt, id, prim().s);
    } while (accept(","));
    expect("]");
    return b.s;
}

static void no_loop_on (const char* s) {
    if (LOOP_ON) {
        error(T0.lin, "unexpected `%s` inside `loop on`", s);
    }
}

static void stmt_await (int trl) {
    no_loop_on("await");
    if (T1.tk == T_TAG) {
        char* evt = event();
        if (!strcmp(evt, "never")) {
            out("return;");
            return;
        }
        char* pat = pattern(evt);
        int lbl = NLBLS++;
        if (pat) {
            out("do {");
            TAB++;
        }
        out("ceu_await(%d, EVT_%s, %d); return; case %d:;", trl, evt, lbl, lbl);
        if (pat) {
            TAB--;
            out("} while (%s);", pat);
        }
    } else {
        CLOCK = true;
        char* us = expr().s;
        int lbl = NLBLS++;
        out("ceu_await_clock(%d, %s, %d); return; case %d:;", trl, us, lbl, lbl);
    }
}

static int stmt_loop (int trl) {
    int lin = T0.lin;
    if (is("{")) {                      // loop { ... }
        out("while (1) {");
        int n = block(trl);
        out("}");
        return n;
    }

    no_loop_on("loop on");              // loop v on :evt { ... }
    char* id = is("on") ? NULL : expect_id();
    expect("on");
    char* evt = event();
    char* pat = pattern(evt);
    int   lbl = NLBLS++;
    int   old = NVARS;
    out("while (1) {");
    TAB++;
    out("ceu_await(%d, EVT_%s, %d); return; case %d:;", trl, evt, lbl, lbl);
    if (pat) {
        out("if (%s) continue;", pat);
    }
    if (id) {
        char* tp = cat("Ceu_", evt);
        Var*  v  = var_new(id, false, tp, lin);
        out("%s = *(%s*)ceu_val;", v->c, tp);
    }
    TAB--;
    LOOP_ON = true;
    block(trl);
    LOOP_ON = false;
    out("}");
    NVARS = old;
    return 1;
}

// Each branch is a `case`, in its own trail. The first one uses the trail
// of the `par`, which never resumes.
static int stmt_par (int trl) {
    no_loop_on("par");
    Buf up = CODE;
    Buf brs = {0};
    Buf gos = {0};
    int n = 0;
    do {
        int lbl = NLBLS++;
        put(&gos, "%*sceu_go(%d);\n", TAB*4, "", lbl);
        CODE = (Buf) {0};
        n += block(trl + n);
        put(&brs, "%*scase %d:\n%s%*sreturn;\n", (TAB-1)*4, "", lbl,
            CODE.s ? CODE.s : "", TAB*4, "");
    } while (accept("with"));
    CODE = up;
    put(&CODE, "%s%*sreturn;\n%s", gos.s, TAB*4, "", brs.s);
    return n;
}

static void stmt_dcl (void) {
    char* kind = T0.s;
    int   lin  = T0.lin;
    if (!strcmp(kind,"pin") && TAB!=3) {
        error(lin, "`pin` in an inner block is not implemented");
    }
    char* id = expect_id();
    const char* type = NULL;
    if (T1.tk == T_TAG) {
        static const char* TYPES[][2] = {
            {":int","long"}, {":float","double"}, {":bool","bool"}, {NULL,NULL}
        };
        next();
        for (int i=0; TYPES[i][0]; i++) {
            if (!strcmp(T0.s, TYPES[i][0])) {
                type = TYPES[i][1];
            }
        }
        if (type == NULL) {
            error(lin, "type %s is not implemented", T0.s);
        }
    }
    expect("=");
    Exp e = expr();
    if (type == NULL) {
        type = e.type;
    }
    if (type == NULL) {                 // gcc infers it
        Buf b = {0};
        put(&b, "__typeof__(%s)", e.s);
        type = b.s;
    }
    Var* v = var_new(id, !strcmp(kind,"var"), type, lin);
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
    out("%s %s %s;", v->c, op, expr().s);
}

static int stmt (int trl) {
    line(&CODE, T1.lin);
    if (accept("await")) {
        stmt_await(trl);
    } else if (accept("loop")) {
        return stmt_loop(trl);
    } else if (accept("par")) {
        return stmt_par(trl);
    } else if (accept("val") || accept("var") || accept("pin")) {
        stmt_dcl();
    } else if (accept("set")) {
        stmt_set();
    } else if (is("task") || is("spawn")) {
        error(T1.lin, "`%s` is not implemented", T1.s);
    } else if (T1.tk==T_ID && !is("if")) {
        int   lin = T1.lin;
        char* s   = call_or_name().s;
        if (s[strlen(s)-1] != ')') {
            error(lin, "expected a statement");
        }
        out("%s;", s);
    } else {
        expected("a statement");
    }
    return 1;
}

static int stmts (int trl) {
    int max = 1;
    while (T1.tk!=T_EOF && !is("}")) {
        if (!T1.nl && strcmp(T0.s,"{")) {
            expected("a new line");
        }
        int n = stmt(trl);
        if (n > max) {
            max = n;
        }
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

int main (int argc, char** argv) {
    for (int i=1; i<argc; i++) {
        if (!strcmp(argv[i], "--no-line")) {
            LINE = false;
        } else if (FILE_==NULL && argv[i][0]!='-') {
            FILE_ = argv[i];
        } else {
            FILE_ = NULL;
            break;
        }
    }
    if (FILE_ == NULL) {
        fprintf(stderr, "usage: ceu [--no-line] file.ceu > file.c\n");
        return 1;
    }

    P = read_all(FILE_);
    next();
    while (accept("import")) {
        put(&HEAD, "#include \"ceu_%s.h\"\n", expect_id());
    }
    TRAILS = stmts(0);
    if (T1.tk != T_EOF) {
        expected("a statement");
    }
    if (NLBLS > 256) {
        error(LIN, "too many awaits");
    }

    if (CLOCK) {
        printf("#define CEU_CLOCK\n");
    }
    printf("#define CEU_TRAILS %d\n", TRAILS);
    printf("#include \"ceu.h\"\n#include \"env.h\"\n%s\n", HEAD.s ? HEAD.s : "");
    printf("%s\n", DCLS.s ? DCLS.s : "");
    printf("static void ceu_go (int lbl) {\n    switch (lbl) {\n        case 0:\n            ;\n");
    printf("%s    }\n}\n", CODE.s ? CODE.s : "");
    return 0;
}
