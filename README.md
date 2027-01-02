# Ceu

A static mix of [Atmos](https://github.com/ia-atmos/lang) and the original
[Céu](https://github.com/ceu-lang/ceu).
The design is in [`doc/design.md`](doc/design.md).

```
make                            # requires only a C compiler
make test
./ceu --env=<dir> prog.ceu             # builds build/prog
./ceu --env=<dir> --emit=c prog.ceu    # prints its C (--no-line: easier to read)
```

An environment is a directory, such as
[`env-arduino`](https://github.com/ai-ceu/env-arduino) and
[`env-pico`](https://github.com/ai-ceu/env-pico), which have the examples:

- `env.ceu`, compiled before the program: the events, the functions, and the
  ones that the main loop calls
- `env.cfg`, with what the C compiler needs: `pkg`, `cc` (`bin`, `inc`, `src`,
  `flags`), and `ld` (`lib`, `flags`)

The runtime has the main loop. Each round calls:

1. `func env.sleep (dt :int) -> :int`, which waits up to `dt` microseconds, the
   time until the next timer (-1: none), or until an input, and returns the time
   that passed
2. `func env.step.pre () -> :nil`, which emits the input,
   with the `emit` of Ceu (`func :control env.step.pre`)
3. the timers, and `:clock`
4. `func env.step.pos () -> :nil`, which draws

A step is optional, and may be `-> :bool`, in which `true` ends the program, which
then calls `env.finalize`. With more than one `--env`, only the first sleeps.
`env.wake` is not implemented.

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
- `match h { :Circle => ... ; 10, 20 => ... ; [x=1] => ... ; else => ... }`:
  a variable as the head has the type of the case inside it
- `spawn { ... }`, labels `::x::`, `goto ::x::`, `goto ::done::`, and `t ~~ ::x::`
- `s where { x = ... }` after a statement
- `await 1s`, `await :evt &[...]`, `await :never`
- `await :evt until it.n > 3`, and `while`, also in `loop on` and `watching`: `it` is the event
- `own p = [...]` has the memory of a record, `val q = p` and `var q = p` refer to it,
  and `copy(p)` is explicit; the same words in a field, a parameter, and a return. A
  reference that leaves the block of its memory, or that is used after the event is
  lost, is an error (`own` of an opaque value, only in the outermost block)
- `~~` and `!~`: subtype, content, text, pattern, and label; `==` of records is identity
- tuples: `-> (:int, :int)`, `val (x, _) = f()`, `(own p, val n) = f()`, `set (x, y) = (y, x)`, `t.0`
- `:T?` for any type, and `var b :Bird??` for a reference to a task that may be kept:
  `nil`, `if n { ... }` (also `n != nil`, `&&`, `until`, `match`), after which `n` is a
  `:T`, and `n!`; `val b = spawn @birds Bird(...)` is a `:Bird?`
- expressions, with the precedences and the arithmetic of C; `if c => a => b`
- types `:int`, `:uint`, `:i8` to `:u64`, `:float`, `:f32`, `:f64`, `:bool`, `:bytes`, and the ones of `type`
- `:char` and `:byte`, which are `:u8`
- `type :Shape = [x :int, y :int = 0] { :Circle = [r :int] ; ... }`: subtypes with fields,
  and defaults; `await :Shape` awakes with any subtype
- `type :pin = :bool { :2 as 2 ; :3 }`: a value that is not a record, and external values
- `type :clock = :int`, a new type: reads as an `:int`, and `:clock n` is the opposite
- conversions, `:int v`, `:int pin`
- `type`, native literals, and `func`, with a body in Ceu or native
- `func :control f (b :Bird) -> ...`, which may have `emit` and `spawn @ts T()`
- calls, pipes `<-` and `<--`, and records where a type is expected
- `import math`

`src/ceu.c` generates C in one pass, as direct as possible:

- The program is one function with one `switch`. Each `await` stores in its
  trail where to resume, and returns; its `case` is inside the loops of the
  program.
- A trail is an event, a label, and a timer, in a static vector. Timers are
  compiled only if the program uses them.
- Each variable is `static`, and each `func` is a `static` function of C.
- A type with subtypes is a `struct` with a tag and a `union`. The tag is the number of
  the event, and a type comes just before its subtypes, so a test is an interval.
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

- A `:T??` has a trail, with the address of the variable, which the end of a task, normal
  or not, uses to set it to `nil`. This is compiled only if the program has one.
- An `emit` runs the reaction inside it, as a call. It may abort the code that
  emits, which tests this and returns. This is compiled only if there is an `emit`.

`src/ceu.h` is the runtime: an event marks the trails that await it, and then
runs them in order.

Arduino Uno, `-Os`, in bytes of ROM / RAM:

|           | C by hand | Ceu       | Céu, Oct 2013 |
|-----------|-----------|-----------|---------------|
| blink-01  | 1058 / 9  | 1174 / 19 | 1618 / 34     |
| blink-02  | 1104 / 30 | 1430 / 31 | 1988 / 48     |
| blink-04  | -         | 1404 / 64 | 3046 / 114    |
| button-01 | 942 / 9   | 1090 / 16 | 1290 / 24     |

blink-04 is blink-02 with a task.
