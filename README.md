# Ceu

A static mix of [Atmos](https://github.com/ia-atmos/lang) and the original
[Céu](https://github.com/ceu-lang/ceu).
The design is in [`doc/design.md`](doc/design.md).

```
make                            # requires only a C compiler
make test
./ceu env.ceu prog.ceu > prog.c     # --no-line: no `#line`, easier to read
```

An environment provides the events and the functions, in a file `env.ceu`:
[`env-arduino`](https://github.com/ai-ceu/env-arduino) and
[`env-pico`](https://github.com/ai-ceu/env-pico), with the examples.

# Implementation

What is implemented:

- `task T (...) -> :int`, `spawn T(...)`, and `val x = await T(...)`
- `pool ts :T[5]` (fixed memory), `pool ts :T[]` (heap), and `spawn @ts T(...)`
- `task T (...) -> :Pos -> :nil`, with a public value: `set pub = [...]`, `pub.x`, and
  `t.pub.x` outside; `loop t in ts`
- `emit :evt [...]`, `emit @t :evt`, and `emit @task :evt`
- `par`, `par :any`, `par :all`, `watching :evt { ... }`
- `loop`, `loop v on :evt &[...]`, `loop on 1s`, `loop i in (1, 6)`
- `until`, `while`, `break`, also from inside a `par`
- `if c { ... } else { ... }`, `ifs { c => ... ; else => ... }`
- `s where { x = ... }` after a statement
- `await 1s`, `await :evt &[...]`, `await :never`
- `val`, `var`, `own`, `set`: a new record requires `own` (an opaque value, only in the
  outermost block); a `val` of a record is still a copy, and not a reference
- expressions, with the precedences and the arithmetic of C; `if c => a => b`
- types `:int`, `:uint`, `:i8` to `:u64`, `:float`, `:f32`, `:f64`, `:bool`, `:bytes`, and the ones of `type`
- subtypes with a value, `type :pin = [v :bool] { :2 as 2 ; ... }`: `:pin.2` as a
  value, and `await :pin.2` or `await :pin`
- conversions, `:int v`, `:int pin`
- `type`, native literals, and `func`, with a body in Ceu or native
- calls, pipes `<-` and `<--`, and records where a type is expected
- `import math`

`src/ceu.c` generates C in one pass, as direct as possible:

- The program is one function with one `switch`. Each `await` stores in its
  trail where to resume, and returns; its `case` is inside the loops of the
  program.
- A trail is an event, a label, and a timer, in a static vector. Timers are
  compiled only if the program uses them.
- Each variable is `static`, and each `func` is a `static` function of C.
- Types are checked by the compiler. An error inside a native literal comes
  from gcc, in the line of the `.ceu`.

- A task is a `struct` with its parameters and variables, and a function as the
  one of the program. Each `spawn` reserves one `struct`, `static` or inside
  the one of the parent task. The end of a block stops the trails of its tasks.
- A pool with a limit is a vector of these structs, and reserves their trails.
  A pool with no limit is a list in the heap, and the vector of trails grows;
  this code is compiled only if the program has such a pool.

The generated C tells the environment which events the program awaits
(`CEU_AWAIT_pin_2`, and the list `CEU_AWAITS_pin(F)`), so that it only generates
these.

- An `emit` runs the reaction inside it, as a call. It may abort the code that
  emits, which tests this and returns. This is compiled only if there is an `emit`.

`src/ceu.h` is the runtime: an event marks the trails that await it, and then
runs them in order.

Arduino Uno, `-Os`, in bytes of ROM / RAM:

|           | C by hand | Ceu       | Céu, Oct 2013 |
|-----------|-----------|-----------|---------------|
| blink-01  | 1058 / 9  | 1254 / 19 | 1618 / 34     |
| blink-02  | 1104 / 30 | 1530 / 31 | 1988 / 48     |
| blink-04  | -         | 1474 / 58 | 3046 / 114    |
| button-01 | 942 / 9   | 1122 / 16 | 1290 / 24     |

blink-04 is blink-02 with a task.
