# Ceu

A static mix of [Atmos](https://github.com/ia-atmos/lang) and the original
[Céu](https://github.com/ceu-lang/ceu).
The design is in [`doc/design.md`](doc/design.md).

```
make                            # requires only a C compiler
make test
./ceu prog.ceu > prog.c         # --no-line: no `#line`, easier to read
```

An environment provides the events and the outputs, in a file `env.h`:
[`env-arduino`](https://github.com/ai-ceu/env-arduino) and
[`env-pico`](https://github.com/ai-ceu/env-pico), with the examples.

# Implementation

The first version has only trails, with no tasks:

- `par`, `loop`, `loop v on :evt &[...]`
- `await 1s`, `await :evt &[...]`, `await :never`
- `val`, `var`, `pin` (only in the outermost block), `set`
- expressions, with the precedences and the arithmetic of C; `if c => a => b`
- calls, pipes `<-` and `<--`, and records as arguments
- `import math`

`src/ceu.c` generates C in one pass, as direct as possible:

- The program is one function with one `switch`. Each `await` stores in its
  trail where to resume, and returns; its `case` is inside the loops of the
  program.
- A trail is an event, a label, and a timer, in a static vector. Timers are
  compiled only if the program uses them.
- Each variable is `static`. When its type is not evident, it is left to gcc,
  with `__typeof__`. So, an error of type comes from gcc, in the line of the
  `.ceu`.

`src/ceu.h` is the runtime: an event marks the trails that await it, and then
runs them in order.

Arduino Uno, `-Os`, in bytes of ROM / RAM:

|           | C by hand | Ceu       | Céu, Oct 2013 |
|-----------|-----------|-----------|---------------|
| blink-01  | 1058 / 9  | 1266 / 19 | 1598 / 34     |
| blink-02  | 1104 / 30 | 1534 / 31 | 1954 / 48     |
| button-01 | 942 / 9   | 1422 / 26 | 1290 / 24     |
