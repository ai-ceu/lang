# Ceu: design decisions

Ceu is a new language, a static mix of [Atmos][atmos] and the
[original Céu][ceu].
The design is driven by examples: each fragment of an example is rewritten (or
kept) in the new language, and each choice records where it comes from.

Sources:

- *Atmos*: [`ia-atmos/lang`][atmos] (dynamic, compiles to C)
- *Céu*: [`ceu-lang/ceu`][ceu] (the original, static, v0.30)
- *dceu*: [`fsantanna/dceu`][dceu] (dynamic Céu)
- *new*: in none of them

Status of a decision: **decided**, **provisional** (taken, but to be reviewed
with more examples), **goal** (wanted, not specified yet), or **open**.

[atmos]: https://github.com/ia-atmos/lang
[ceu]:   https://github.com/ceu-lang/ceu
[dceu]:  https://github.com/fsantanna/dceu

# Example 1: birds 01

[`exs/birds/birds-01.ceu`][birds-01] in `ai-ceu/env-pico`, which started as a
copy of the Atmos program.

[birds-01]: https://github.com/ai-ceu/env-pico/blob/main/exs/birds/birds-01.ceu

## Result

Only three lines of the Atmos program change:

```
task Bird (y :float, speed :float) -> :never {
    var xx  = 0.0
    ...
}
...
await :never
```

The rest reads the same, and differs in what the compiler checks and in how
memory is allocated.

## Decisions

| #  | Subject              | Decision                                                                 | Source                                   | Status      |
|----|----------------------|--------------------------------------------------------------------------|------------------------------------------|-------------|
| 1  | Blocks               | `{ ... }`                                                                | Atmos                                    | decided     |
| 2  | Comments             | `;; ...`                                                                 | Atmos                                    | decided     |
| 3  | Declarations         | `val` (immutable), `var` (mutable), `own` (owner; it was `pin`, see 92)  | Atmos                                    | decided     |
| 4  | Assignment           | `set x = e`                                                              | Atmos                                    | decided     |
| 5  | End of statement     | line break, no `;`                                                       | Atmos                                    | decided     |
| 6  | Libraries            | `import math`, then `math.sin(x)`                                        | Atmos                                    | decided     |
| 7  | Environment calls    | a call, `pico.open &[...]`, not one output event per setting             | Atmos                                    | decided     |
| 8  | `[field=...]`        | a record of a fixed type, checked at compile time                        | Atmos (notation), Céu (`data`)           | decided, to be detailed (14) |
| 9  | Owned resources      | `own x = ...`, released at the end of the block                          | Atmos                                    | decided     |
| 10 | Escape of an `own`   | a compile error, not a runtime error                                     | Céu (scope rule of aliases)              | decided     |
| 11 | Call with a pipe     | `f <- [...]`                                                             | Atmos                                    | decided     |
| 12 | Task declaration     | `task T (...) { ... }`                                                   | Atmos                                    | decided     |
| 13 | Type annotation      | after the name: `y :float`                                               | dceu (position)                          | decided     |
| 14 | Types are tags       | `y :float`, `pos :Pos`; the tag of an event is also the type of its value | dceu (`data :Pos`, `val pos :Pos`)       | provisional |
| 15 | Types of locals      | inferred from the initial value, annotation optional: `var xx = 0.0`     | Atmos (notation), new (inference)        | decided     |
| 16 | Inference            | bidirectional: types go up from the leaves, and an expected type goes down where one exists (as the argument of a call); no unification | new (as Swift, Kotlin, TypeScript) | decided |
| 17 | References           | `var img = dn` may be reassigned; the target must outlive the variable, checked at compile time | Atmos, new (static check) | decided |
| 18 | Event loop           | `loop v on :evt { ... }`                                                 | Atmos                                    | decided     |
| 19 | `await` in `loop on` | a compile error, so that no occurrence is missed                         | Céu (`every`)                            | decided     |
| 20 | Events               | typed, with no `input` declaration: an event is a value of an existing or declared type, and `await :T` matches by type | dceu (`data :Event.Key`) | decided |
| 21 | `if`                 | an expression; both branches have the same type                          | Atmos, new (check)                       | decided     |
| 22 | `par`                | `par { ... } with { ... }`                                               | Atmos and Céu                            | decided     |
| 23 | Temporary records    | on the stack, copied, with no allocation and no reference counting       | Céu (`data` is copied)                   | goal        |
| 24 | Memory of a `spawn`  | reserved in the block of the `spawn`, with a size known at compile time  | Céu                                      | decided     |
| 25 | Dynamic number of tasks | requires a pool: with a limit, fixed memory; with no limit, the heap (restated in example 2, see 32) | Céu (`pool[10]`, `pool[]`) | decided |
| 26 | Constant `&[...]`    | a static region: one `static const` object in the generated C, with no runtime flag; its fields are compile-time constants; immutability is part of the type (a read-only parameter); it may go anywhere, with no escape check | Atmos (notation), new (static) | decided |
| 27 | Return type of a task | always written: `-> :int`, `-> :nil`, or `-> :never`                    | Céu (`-> int`, `-> none`, `-> NEVER`)    | decided     |
| 28 | `:never`             | the type with no values, one tag for both uses: a task that never terminates (`-> :never`) and an await that never awakes (`await :never`, which has type `:never`) | Céu (`NEVER`, `FOREVER`), new (one tag; as `never` in TypeScript, `!` in Rust) | decided |
| 29 | Numeric types        | `int`, `uint`, `float`, `i8`..`i64`, `u8`..`u64`, `f32`, `f64`, `isize`, `usize` | new (as Odin, and `float` as Nim); Céu has `int`, `real`, `s32`, `r64` | decided |
| 30 | Size of `int`, `float` | the default of the build: 64 bits, which a build may set to 32        | Atmos (`atm=[integer=32, float=32]`)     | decided     |
| 31 | `float * int`        | implicit promotion from `int` to `float`, never the opposite; a literal adapts to the expected type | Atmos and Céu (as C) | decided |

# Example 2: birds 02

[`exs/birds/birds-02.ceu`][birds-02], which differs from birds 01 in its end:

```
loop {
    spawn Bird(0.33, 0.15)
    spawn Bird(0.66, 0.30)
    await :mouse.button.dn
}
```

This fragment reads the same as in Atmos.
At each click, the body of the loop terminates, its two tasks are aborted,
and two new ones take the same memory.
The event value is discarded, and a `loop` with no `break` has type `:never`.

[birds-02]: https://github.com/ai-ceu/env-pico/blob/main/exs/birds/birds-02.ceu

## Decisions

| #  | Subject              | Decision                                                                 | Source                                   | Status      |
|----|----------------------|--------------------------------------------------------------------------|------------------------------------------|-------------|
| 32 | `spawn` in the body of a `loop` | allowed with no pool: the body is a block that terminates at each iteration and aborts its tasks, so the memory is fixed; a pool is required only for a task that outlives the iteration (corrects the first wording of 25) | Atmos (scope), Céu (static memory) | decided |
| 33 | Hierarchical tags    | a tag with dots is a subtype: `await :mouse` also awakes with `:mouse.button.dn`, and fields are inherited | Atmos (tags), dceu (nested `data`), Céu (`data A.B`) | decided |
| 34 | `type` (it was `data`, see the section "Types") | as the `data` of dceu, with a type in each field: `type :Event = [ts :int] { :Key = [key :int] ... }`; in C, a struct that starts with the fields of its parent, plus an integer tag; tags are numbered depth-first, so a subtype test is an interval test | dceu (notation), new (types, layout) | decided |
| 35 | Size of a supertype  | a variable of a supertype has the size of its largest subtype; the hierarchy is closed, since the compiler sees the whole program; it is extended in any file with `data :Event.Mine = [...]` | new (as a Rust `enum`, a C `union`), Céu (`data A.B`) | decided |
| 36 | Root of events       | none required: a value of any declared type may be emitted and awaited; `:never` has no values and no number; `:clock` is declared by the language (timers) | new (follows 20) | decided |
| 37 | Tags as integers     | the internal tag is global and never exposed; the external value of an enumeration is declared, `type :Dir.Right as 1`, and is the result of a conversion to `int` | Céu (`as`) | decided |
| 38 | Case of tags         | free; by convention only, records with fields are capitalized (`:Pos`), and events and primitives are not (`:mouse.button.dn`, `:int`) | Atmos | decided |

# Example 3: blink 01

[`exs/blink/blink-01.ceu`][blink-01] in `ai-ceu/env-arduino`, which started as
a copy of the Céu program of [`ceu-lang/ceu-arduino`][ceu-arduino]:

```
arduino.pin.mode(13, :output)

loop {
    arduino.digital.write(13, true)
    await 1s
    arduino.digital.write(13, false)
    await 1s
}
```

The environment `arduino` is available with no `import`, as `pico` in
example 1.

[blink-01]:    https://github.com/ai-ceu/env-arduino/blob/main/exs/blink/blink-01.ceu
[ceu-arduino]: https://github.com/ceu-lang/ceu-arduino

## Decisions

| #  | Subject              | Decision                                                                 | Source                                   | Status      |
|----|----------------------|--------------------------------------------------------------------------|------------------------------------------|-------------|
| 39 | Output               | a call, with no declaration, `arduino.digital.write(13, true)`, not `output` and `emit` (follows 7) | Atmos (call), Arduino (name) | decided |
| 40 | Alias of a module    | `val digital = arduino.digital`: a module is known at compile time, and the `val` only gives it another name, with no cost at run time | Atmos (notation), new (static) | decided |
| 41 | Timer                | `await 1s`; a clock literal is an `int` in microseconds (`1s` is `1000000`) | Atmos and Céu (notation), Atmos (type) | decided |
| 42 | Numbers in an environment | an environment may require the options of 30: `env-arduino` sets `integer=32` for all its programs, and a program that asks for another value is an error | Atmos (`atm` in `env.cfg`) | decided |
| 43 | Mode of a pin        | explicit, once: `arduino.pin.mode(13, :output)`                          | Arduino (`pinMode`)                      | decided     |
| 44 | Level of a pin       | a `bool`, `true` or `false`, not `:high` and `:low`, nor `1` and `0`     | Céu (`high/low` is another name of `bool`; as CircuitPython, TinyGo) | decided |

# Example 4: blink 02

[`exs/blink/blink-02.ceu`][blink-02] in `ai-ceu/env-arduino`: three LEDs that
blink at different rates, each in a branch of a `par`:

```
par {
    loop { ... await 1s ... }
} with {
    loop { ... await 500ms ... }
} with {
    loop { ... await 250ms ... }
}
```

It requires no new decision: the three loops are written in full, as in the
Céu program, with the `par` of 22 and the calls and timers of example 3.

[blink-02]: https://github.com/ai-ceu/env-arduino/blob/main/exs/blink/blink-02.ceu

# Example 5: button 01

[`exs/button/button-01.ceu`][button-01] in `ai-ceu/env-arduino`, from the Céu
program of [`ceu-lang/ceu-arduino`][ceu-arduino]: a LED follows a button.

```
arduino.pin.mode(2,  :input)
arduino.pin.mode(13, :output)

arduino.digital.write(13) <-- arduino.digital.read(2)

loop e on :pin [n=2] {
    arduino.digital.write(13, e.v)
}
```

The initial read is a call (as 39), piped into the write (48), and the loop
is the one of 18.

[button-01]: https://github.com/ai-ceu/env-arduino/blob/main/exs/button/button-01.ceu

## Decisions

| #  | Subject              | Decision                                                                 | Source                                   | Status      |
|----|----------------------|--------------------------------------------------------------------------|------------------------------------------|-------------|
| 45 | Input event          | one event type for any pin, with the value in it, `type :pin = [n :int, v :bool]`, not one event with no value per interrupt (`await INT0`, then a read) | dceu (`data`, follows 20), Atmos (events carry values) | decided |
| 46 | Filter of an event   | a pattern in the `await` or `loop on`, `await :pin [n=2]` (218), and, for what a pattern does not express, a condition after it (215) | Atmos (pattern), not Céu (`until`) | decided |
| 47 | `&` in a pattern     | not written: `[n=2]` (replaced by 218)                                   | Atmos (current manual); not its idioms (`&[n=2]`) | decided |
| 48 | Pipe into a call     | `f(a) <-- g(b)` is `f(a, g(b))`: a pipe into a call inserts the argument as the last one (`<-`, `<--`); extends 11 | Atmos | decided |

# Example 6: blink 04

[`exs/blink/blink-04.ceu`][blink-04] in `ai-ceu/env-arduino`, from the Céu
program of [`ceu-arduino/driver-wclock`][wclock]: blink 02 with a task.

```
task Blink (pin :int, dt :int) -> :never {
    arduino.pin.mode(pin, :output)
    loop {
        arduino.digital.write(pin, true)
        await dt
        arduino.digital.write(pin, false)
        await dt
    }
}

spawn Blink(11, 1s)
spawn Blink(12, 500ms)
spawn Blink(13, 250ms)

await :never
```

The task, the spawns, and `await :never` are the ones of example 1.

[blink-04]: https://github.com/ai-ceu/env-arduino/blob/main/exs/blink/blink-04.ceu
[wclock]:   https://github.com/ceu-arduino/driver-wclock

## Decisions

| #  | Subject              | Decision                                                                 | Source                                   | Status      |
|----|----------------------|--------------------------------------------------------------------------|------------------------------------------|-------------|
| 49 | Time as a value      | a time is passed as a time, `dt :int` with `Blink(11, 1s)` and `await dt`, not as a count converted at the await (`await (ms)ms`); follows 41 | Atmos (a clock is a number), not Céu | decided |

# Example 7: birds 03

[`exs/birds/birds-03.ceu`][birds-03], which differs from birds 02 in its end:

```
pool birds :Bird[]
loop i in (1, 6) {
    spawn @birds Bird(0.20*i - 0.10, 0.02*i + 0.15)
}

await :never
```

From Atmos, the declaration of the pool changes (`pin birds = tasks()`), and
the `await :never` (28).
In the arguments, `i` is an `int`, promoted to `float` (31).
The pool has no limit here, and birds 04 introduces one.

[birds-03]: https://github.com/ai-ceu/env-pico/blob/main/exs/birds/birds-03.ceu

## Decisions

| #  | Subject              | Decision                                                                 | Source                                   | Status      |
|----|----------------------|--------------------------------------------------------------------------|------------------------------------------|-------------|
| 50 | Declaration with a type | `var x :int = 10`: the type is a tag (confirms 13 and 14 for all declarations) | dceu | provisional (as 14) |
| 51 | Type of a vector     | a suffix on the tag of the element: `:int[10]` has fixed memory, `:int[]` is in the heap | Céu (dimension of `var[10] int vs`), C (position) | decided |
| 52 | Elements of a pool   | tasks of a single type, declared in the pool, so that each slot has a known size | Céu (`pool[] Bird`) | decided |
| 53 | Declaration of a pool | its own keyword, with the suffix of a vector and no constructor: `pool birds :Bird[5]` (fixed memory), `pool birds :Bird[]` (heap). A pool is always an `own`: it is not copied, moved, or reassigned. `val bs = birds` is a reference to it (17). As a type, `:Bird[5]` is not ambiguous: a task is not a value, and there is no vector of tasks | Céu (`pool`), new (notation) | decided |
| 54 | Dictionaries         | postponed until an example needs one: records are declared with `type` and sequences are vectors | - | postponed |
| 55 | `spawn` into a pool  | `spawn @birds Bird(y, speed)`                                            | Atmos                                    | decided     |
| 56 | `spawn` into a full pool | creates nothing and evaluates to `nil`, which the program may ignore | Atmos (`nil`), Céu (`var&?`) | decided |
| 57 | `nil`                | replaced by 182: only a `:T?` may be `nil`. Before: a reference may be `nil` with no mark in its type, and an access to `nil` is an error at run time. The error must always be a null access, as in Java, never a wild pointer: a reference to data never dangles (17), and a reference to a task of a pool must be set to `nil` when the task terminates (open 2) | Atmos | replaced (182) |
| 58 | Check of `nil`       | an option of the build: with checks, an access to `nil` is reported in any target; with no checks, it costs nothing, and is undefined in a microcontroller, where address 0 does not fault. The default is with no checks | Atmos (`pin=:unchecked`) | decided |
| 59 | Numeric loop         | `loop i in (1, 6) { ... }`, with the end excluded (1 to 5)              | Atmos                                    | decided     |

# Example 8: birds 04

[`exs/birds/birds-04.ceu`][birds-04], which differs from birds 03 in its pool,
now with a limit, and in its end:

```
task Bird (y :float, speed :float) -> :never {
    ...
}

pool birds :Bird[5]

math.randomseed()
loop on 500ms {
    spawn @birds Bird(y,s) where {
        y = math.random()
        s = 0.15 + math.random()/10
    }
}
```

From Atmos, the declaration of the pool changes (`pin birds = tasks(5)`), and
its position: in Atmos it comes before the task.
A `Bird` never terminates, so from the sixth `spawn` on, the pool is full and
nothing happens (56), with fixed memory for 5 tasks (53).

[birds-04]: https://github.com/ai-ceu/env-pico/blob/main/exs/birds/birds-04.ceu

## Decisions

| #  | Subject              | Decision                                                                 | Source                                   | Status      |
|----|----------------------|--------------------------------------------------------------------------|------------------------------------------|-------------|
| 60 | Declaration before use | also for a `task` and a `type`: `pool birds :Bird[5]` comes after `task Bird`, since it needs the size of the task, which only its body gives (a prototype with no body would not be enough) | Atmos and Céu | decided |
| 61 | Timer in an event loop | `loop on 500ms { ... }` (follows 18 and 41)                            | Atmos (Céu has `every 500ms`)            | decided     |
| 62 | `where`              | kept: `e where { x = ... }` declares local names after the expression that uses them | Atmos | decided |

# Example 9: birds 05

[`exs/birds/birds-05.ceu`][birds-05], which differs from birds 04 in the task,
which now terminates when the bird leaves the screen:

```
task Bird (y :float, speed :float) -> :nil {
    ...
    par :any {
        loop us on :clock {
            ...
            until (xx > 1)
        }
    } with {
        loop on :draw { ... }
    }
}
```

From Atmos, only the header of the task changes.
When a `Bird` terminates, its slot in `pool birds :Bird[5]` is free again,
and the next `spawn` creates a new one.

[birds-05]: https://github.com/ai-ceu/env-pico/blob/main/exs/birds/birds-05.ceu

## Decisions

| #  | Subject              | Decision                                                                 | Source                                   | Status      |
|----|----------------------|--------------------------------------------------------------------------|------------------------------------------|-------------|
| 63 | Parallel that rejoins | `par :any { ... } with { ... }` terminates with its first branch and aborts the others; `par :all` awaits all of them; a plain `par` never rejoins (22) | Atmos (Céu has `par/or`, `par/and`) | decided |
| 64 | Leaving a loop       | `until (c)` in the body, and also `while` and `break`                    | Atmos (Céu has only `break`)             | decided     |
| 65 | Task that terminates | its return type is written `-> :nil` when it gives no value (27), and the value of its body is discarded; its slot in a pool is free again | Céu (`-> none`) | decided |

# Example 10: birds 06

[`exs/birds/birds-06.ceu`][birds-06], which differs from birds 05 in its end:
the pool moves into a block that a click aborts.

```
math.randomseed()
loop {
    watching :mouse.button.dn {
        pool birds :Bird[5]
        loop on 500ms {
            spawn @birds Bird(y,s) where {
                y = math.random()
                s = 0.15 + math.random()/10
            }
        }
    }
}
```

From Atmos, only the declaration of the pool changes
(`pin birds = tasks(5)`).

[birds-06]: https://github.com/ai-ceu/env-pico/blob/main/exs/birds/birds-06.ceu

## Decisions

| #  | Subject              | Decision                                                                 | Source                                   | Status      |
|----|----------------------|--------------------------------------------------------------------------|------------------------------------------|-------------|
| 66 | `watching`           | `watching P { ... }` executes the block, and aborts it when the pattern `P` is satisfied | Atmos and Céu | decided |
| 67 | Pool in an inner block | the memory of its slots is in that block (24, 53); when the block is aborted, the pool and its tasks go with it, and the next iteration takes the same memory | Atmos (scope), Céu (static memory) | decided |

# Example 11: birds 07

[`exs/birds/birds-07.ceu`][birds-07], in which the birds collide: a bird
publishes its rectangle, and a loop tests each pair of the pool.

```
own dim = pico.get.image(up, ['%', h=0.15])

type :collided

task Bird (y :float, speed :float) -> :Rect -> :nil {
    set pub = ['%', x=0, y=y, w=dim.w, h=dim.h]
    var img = dn
    par :any {
        await :collided
    } with {
        loop us on :clock {
            set pub.x += speed*us/1000000
            ...
            until (pub.x > 1)
        }
    } with {
        loop on :draw {
            pico.output.draw.layer(img, pub)
        }
    }
}

pool birds :Bird[5]

par {
    ...
} with {
    loop on :clock {
        loop b1 in birds {
            loop b2 in birds {
                if (b1!=b2) && pico.vs.rect.rect(b1.pub,b2.pub) {
                    emit @b1 :collided
                    emit @b2 :collided
                    break
                }
            }
        }
    }
}
```

From Atmos, the changes are the header of the task with the type of its
public value, which is the rectangle itself and not a field `pub.rect`, the
declaration of `:collided`, and `own dim`.
The word `type` is the new name of `data` (127).

[birds-07]: https://github.com/ai-ceu/env-pico/blob/main/exs/birds/birds-07.ceu

## Decisions

| #   | Subject              | Decision                                                                 | Source                                   | Status      |
|-----|----------------------|--------------------------------------------------------------------------|------------------------------------------|-------------|
| 110 | Public value of a task | one value, whose type is in the header, with no name: `task T (...) -> :X -> :Y`, in which `:X` is the public type and `:Y` the return; `-> :Y` alone is `-> :nil -> :Y`; with many fields, `:X` is a declared type (closes open 4) | Céu (in the header), Atmos and dceu (one `pub`) | decided |
| 111 | `pub`                | the public value: `pub` and `pub.x` inside the task, `t.pub` and `t.pub.x` outside, and not `t.x` as in Atmos, where a task is indexed as a table and there is no whole public value | dceu (`t.pub`), Atmos (`pub`) | decided |
| 112 | First value of `pub` | assigned whole, `set pub = [...]`, before the first `await` of the task, which the compiler requires, so that nothing outside reads it before | Atmos (`set pub = [...]`), Céu (rule) | decided |
| 113 | The task itself      | the word `task` inside its body (`emit @task :X`), and not `pub`, `self`, `this`, or `me`; not used in birds 07 | new (Atmos has `pub` for both) | decided |
| 114 | Event to a task      | a global tag aimed at a task, `emit @b1 :collided`, awaited as any event, `await :collided`; not an event that is a field of the task | Atmos (Céu has `emit b1.collided`) | decided |
| 115 | Event with no value  | must be declared, `type :collided` (72)                                  | new                                      | decided |
| 116 | Iteration of a pool  | `loop b1 in birds { ... }`, in which `b1` is a reference to each live task, with no type written; `b1 != b2` compares the identity | Atmos and Céu | decided |
| 117 | Task that terminates in a pool | its slot is only released at the end of the reaction: until then a reference to it is valid memory, a `spawn` does not take the slot, and an iteration skips it; one more state in the mark of the slot and one pass over the pool, with no check in an access (see open 2) | new | decided |
| 118 | `break` in nested loops | leaves only the innermost loop                                        | Atmos                                    | decided |
| 119 | Value of a function in a declaration | `own dim = pico.get.image(...)`, with `-> own :Dim`: the new value is built in the memory of `dim` (96, 99) | new (after 92 to 100) | decided |
| 123 | `emit` inside a reaction | runs at once, as a call: a trail that the outer event has already awakened, but that has not run, does not see the inner one; if the `emit` aborts the code that executes it, this code does not go on | Atmos (at once), new | provisional |
| 124 | `emit` to a task | reaches the task, and the tasks and pools inside it; to a task that has terminated, it does nothing | Atmos, new | provisional |
| 125 | `emit` with a value | `emit :key [n=1]`, and a global `emit :key` with no target | Atmos | provisional |
| 126 | References to tasks | only the variable of `loop b in birds`, whose body has no `await`, and `task`; a variable with such a reference waits for open 2 | new | provisional |

# Example 12: birds 08

[`exs/birds/birds-08.ceu`][birds-08], in which a bird that collides falls,
and no longer collides.

```
task Bird (y :float, speed :float) -> :Rect -> :nil {
    set pub = ['%', x=0, y=y, w=dim.w, h=dim.h]
    var img = dn

    spawn {
        loop on :draw {
            pico.output.draw.layer(img, pub)
        }
    }

    ::alive::

    par {
        await :collided
        goto ::dead::                   ;; falls
    } with {
        loop us on :clock {
            ...
            until (pub.x > 1)
        }
        goto ::done::                   ;; leaves the screen
    }

    ::dead::

    set img = dn
    loop us on :clock {
        set pub.y += us/1000000
        until (pub.y > 0.9)
    }

    ::done::
}
```

and, in the test of each pair:

```
val ok = (b1 != b2) && (b1 ~~ ::alive::) && (b2 ~~ ::alive::)
if ok && pico.vs.rect.rect(b1.pub,b2.pub) {
```

The new parts (`spawn { }`, the labels, `goto`) are the text of Atmos, and
the test of a label is the `??` of Atmos, written `~~` (185),
with no change.

[birds-08]: https://github.com/ai-ceu/env-pico/blob/main/exs/birds/birds-08.ceu

## Decisions

| #   | Subject              | Decision                                                                 | Source                                   | Status      |
|-----|----------------------|--------------------------------------------------------------------------|------------------------------------------|-------------|
| 169 | Anonymous `spawn`    | `spawn { ... }` runs a block in parallel with what follows, with fixed memory in the enclosing block, and ends with it | Atmos (Céu has `spawn do ... end`) | decided |
| 170 | Labels and `goto`    | `::x::` names a point of a task, and `goto ::x::` jumps to it, only inside the same task; a jump aborts the blocks that it leaves, as the `par` of birds 08 | Atmos (Céu has no `goto`) | decided |
| 171 | `::done::`           | reserved: the end of the task, so that `goto ::done::` terminates it    | Atmos                                    | decided |
| 172 | Test of a label      | `t ~~ ::x::` (185, 188) holds while the task `t` is at the label `::x::`; the task keeps its current label in one byte, written when it crosses a label, and only a task with labels has this byte | Atmos | decided |
| 173 | Variable of `loop b in birds` | valid until the end of the body of the loop, also after an `emit`, since the slot of a task that terminates is not taken again in the reaction (117); an exception to 151, which holds for the other references | new | decided |
| 180 | Target of a `goto` | replaced by 198 | new | replaced |
| 181 | `return` and `break` in `spawn { ... }` | cannot leave it; only a `goto` does | new | provisional |
| 196 | `goto` is not computed, for now | the target of a `goto` is a fixed label, `goto ::x::`, and a label is not a value and has no type in the language: it is written only in a `goto` and at the right of `~~` (188), and checked at compile time against the task; inside the compiler, a label is a number of its task (172); a start at a label chosen by the caller is an `if` with a `goto`. To change soon: the computed `goto` of Atmos, `goto d.at`, in which a label is a value with a type of its own, so as to save a task and resume it | C, Lua (fixed target); Atmos (computed, `:tag.goto`) is the plan | decided, for now |
| 197 | Function for the test of a label | none, for now: the test is only the operator, `b1 ~~ ::alive::` (188); a function as the `data.at` of Atmos comes with the computed `goto` (196), in which `data.at(t)` gives the label of the task | Statecharts (`in(S)`, one predicate); not Atmos (`data.at`) | decided, for now |
| 198 | Labels and `goto`, the minimum | as restrictive as the examples allow, to be relaxed as new examples ask (birds 08 is the only one): (1) a label is only in the main block of a task, or of the program, and never in an inner block; (2) a `goto` only jumps forward, to a label of that block, out of the blocks that it is in, which are aborted (170); (3) no declaration is between the `goto` and the label; (4) `::done::` is only the last statement of a task (171); (5) a label is tested only with `~~` (188), and only in a task. Not allowed: a `goto` backward, a label in an inner block, a computed `goto` (196), and a function for the test (197). Replaces 180 | new (more restricted than Atmos, Lua and C) | decided |

# Arduino: pins as tags

After 88, 89, and 177, the examples of `env-arduino` name a pin by its tag.
The tag alone is the event, `:pin.2`, and `:int :pin.13` is its number, a
constant at compile time, which the functions take.
Blink 01 and blink 02 only change `13` for `:int :pin.13`; button 01 and
blink 04 become:

```
arduino.pin.mode(:int :pin.2,  :input)
arduino.pin.mode(:int :pin.13, :output)

arduino.digital.write(:int :pin.13) <-- arduino.digital.read(:int :pin.2)

loop e on :pin.2 {
    arduino.digital.write(:int :pin.13, e)
}
```

```
task Blink (pin :int, dt :int) -> :never {
    arduino.pin.mode(pin, :output)
    ...
}

spawn Blink(:int :pin.11, 1s)
```

This replaces the numbers of 39 and 43, and the pattern of 46 and 47 in
button 01.

## Decisions

| #  | Subject              | Decision                                                                 | Source                                   | Status      |
|----|----------------------|--------------------------------------------------------------------------|------------------------------------------|-------------|
| 107 | Mode of a pin, with a tag | still explicit (43), `arduino.pin.mode(:int :pin.13, :output)`, and not inferred from the writes and awaits of the program | Arduino (`pinMode`) | decided |
| 108 | Pin as a parameter   | its number, `task Blink (pin :int, dt :int)` and `spawn Blink(:int :pin.11, 1s)`, since a tag with a payload alone is not a value (177); first decided as the tag, `pin :pin` and `Blink(:pin.11, 1s)` | Céu (a number), 177 | decided |
| 109 | Number of a pin      | declared by the environment, one list per board, in the type: `type :pin = :bool { :13 as 13 ... }` (146), and read with `:int :pin.13` (177); a pin that the board does not have is a compile error | Céu (`as`, 37) | decided |
| 121 | Number of a pin at run time | an `int`, as any number (108, 177), and no longer a value of `:pin`; which pin changed, for who awaits the parent `:pin`, is not defined yet (the pattern `[n=2]` of 88 has no field `n` in 109) | new | open |

# Environments

An environment is a file `env.ceu`, compiled before the program:

```
`:prelude #include <Arduino.h>`

type :output as `:int OUTPUT`
type :pin = [n :int, v :bool]

func arduino.digital.read (n :int) -> :bool {
    `digitalRead($n)`
}
```

The compiler knows no environment.
The provisional decisions are the simplest ones that the implementation
required, and are to be reviewed when an example discusses them.

## Decisions

| #  | Subject              | Decision                                                                 | Source                                   | Status      |
|----|----------------------|--------------------------------------------------------------------------|------------------------------------------|-------------|
| 68 | Functions of an environment | declared in Ceu, with types, and a native body that calls C: ``func f (n :int) -> :bool { `g($n)` }`` | Atmos (native literal), Céu (typed declaration) | decided |
| 69 | Type of a text       | `:bytes`; for now only a literal, `const char*` in C; its relation with vectors is still to be designed | Atmos | decided (name) |
| 70 | Value of C           | an opaque type with a name: ``type :Layer = `Pico_Layer*` ``             | new (notation), Céu (`native _Pico_Layer`) | decided |
| 71 | Another name for a type | `type :clock = :int`, as the type of an event whose value is not a record | new | provisional |
| 72 | Event with no value  | `type :draw`                                                             | new                                      | provisional |
| 73 | Tag with a value of C | ``type :output as `:int OUTPUT` ``, and `:output` in an expression is that `int` | new (after 37) | provisional |
| 74 | Record               | takes the type that the context expects (16); values with no name come first, in the order of the fields; an omitted field takes its default (160) | Atmos (notation), C (initialization) | provisional |
| 75 | Modes `'!'` and `'%'` | a field `mode :char`, the first of the record (see open 3); a character is a `:char` (163) | Atmos (type of a character) | provisional |
| 76 | Native in an expression | with its type, `` `:float M_PI` ``; with no tag, it is a statement; `:prelude` is for declarations of C, in the place where it is written | Atmos (which has `:prelude.h` and `:prelude.c`) | provisional |
| 77 | Constant of a module | ``val math.pi = `:float M_PI` ``, with no memory                         | new                                      | provisional |
| 78 | `pin` as a name      | `pin` is no longer a keyword (92), so that `task Blink (pin :int, ...)` of blink 04 is valid | new | decided |
| 79 | Full pool            | the arguments of a `spawn` are not evaluated when the pool is full (details 56) | new | provisional |
| 80 | Order in a pool      | an instance takes the first free slot, and events traverse the slots in order, so a new task may react before an older one; the tasks of a pool in the heap react after all others | Céu (slots) | provisional |
| 81 | `break` and `par`    | `until`, `while`, and `break` may leave a `par` or a `watching` inside the loop, which aborts all of its branches | Atmos and Céu | decided |
| 82 | `if` as a statement  | `if c { ... } else { ... }`, with a `bool` condition; no `else if`, as in Atmos, which has `ifs` for it (not implemented) | Atmos, new (check) | provisional |
| 83 | `ifs`                | `ifs { c => ... ; else => ... }`; as an expression, `else` is required    | Atmos                                    | provisional |
| 84 | Value of a function  | `return e`, or the last expression of the body, also inside `if` and `ifs`; a function does not await | Atmos | provisional |
| 85 | Value of a task      | `await T(...)` starts a task and gives its value, `-> :int`; only as a statement, or as the whole value of a `val`, `set`, or `return`; `val e = await :key` gives the event | Atmos and Céu | provisional |
| 86 | Conversion of numbers | implicit only when the value always fits (`u8` to `int`) or from an integer to a float (31); a literal adapts to the other type, and must fit; an operation between small integers keeps the type and wraps around | new (as Zig) | provisional |
| 87 | Owner of the main loop | the runtime, not the environment, which gives `sleep`, `step`, and `finalize` (101) | Atmos (`sleep`, `step`, `finalize` of `env.atm`) | decided |
| 88 | Inputs that generate events | by the existence of tags: `await :pin.2` is one event per pin, and the compiler tells the environment which events are awaited, so that it only reads (or takes interrupts of) those; `await :pin [n=2]` remains, for a pin chosen at run time, and only then the environment watches all input pins | Céu (`input PIN_02`), Atmos (one event and a pattern) | decided |
| 89 | Output with a tag    | a call with the number of the pin, given by its tag, `arduino.digital.write(:int :pin.13, v)` (177; first `:pin.13` alone), not an output event (7); the number is a constant at compile time | Atmos (call), Céu (static `OUT_13`) | decided |
| 90 | Choice of an environment | `ceu --env=dir prog.ceu`: the directory has `env.ceu`, compiled before the program, and `env.cfg`, which says what the build needs; the compiler calls the C compiler | Atmos (`--env`, `env.atm`, `env.cfg`) | decided |
| 91 | Division             | `/` is always a float (`7 / 2` is `3.5`), and `//` is the division of integers, which truncates towards zero (`-7 // 2` is `-3`) | Atmos (not C and Céu, where `/` of integers is an integer) | decided |
| 105 | Explicit conversion | the type before the value, `:int v`, `:int (10/3)`, as tight as a unary operator: `:int v + 1` is `(:int v) + 1`; a float is truncated towards zero; the same notation gives the type of a record, `:Pos [x=10]` | Atmos (`:Pos [...]`), new (numbers) | decided |
| 101 | Functions that the loop calls | `sleep`, `step`, and `finalize` are functions of Ceu in `env.ceu`, with a native body (68); a larger C goes to a file that `env.cfg` names | Atmos (functions of Atmos that call C; `cc.src` of `env.cfg`) | decided |
| 102 | Names of the functions of the loop | fixed names in `env.ceu`, `func env.sleep (dt :int) { ... }`, `env.step`, `env.finalize`, called directly, with no pointer; not a record as the last value of the file | new (static); Atmos has a table | decided |
| 104 | Who measures the time | the environment: `env.sleep(dt)` returns the time that passed (`micros()` on Arduino), and the runtime emits it; the runtime has no clock of its own | Atmos (`sleep` that returns the elapsed time) | decided |
| 106 | Steps of the loop | two, each optional, with the time between them: `env.sleep`, `env.step.pre` (the input), the time, `env.step.pos` (`:draw` in pico) | Atmos (`step.pre` and `step.pos`) | decided |
| 122 | Several environments | `--env` may repeat: the first is the primary, the only one with `env.sleep`, and the others are secondaries, whose steps never wait; the loop calls them in order, by direct calls. A primary may give `env.wake`, a C function that ends its sleep; with none, the runtime bounds its sleep while there are secondaries. Which one applies depends on each environment: the interface allows both | Atmos (primary and secondaries, `wake`, the bound) | decided |
| 141 | Result of `ceu` | `build/prog`, with no execution, since the target may be a board; `--emit=c` only prints the C; `env.cfg` has the fields of Atmos `pkg`, `cc`, and `ld` | Atmos (which executes) | provisional |
| 142 | End of the loop | a step that returns `true`; a program in which nothing awaits does not end the loop by itself | Atmos (`true`), new | provisional |
| 143 | `:clock` in the loop | emitted by the runtime after the timers, in every environment, with the time that `env.sleep` returned | Atmos (the time), new (order) | provisional |
| 144 | Emit of an environment | inside `env.step.pre` and `env.step.pos`, with the `emit` of Ceu, `emit :key.dn [key=k]`, so that the compiler checks the type of the event; not `ceu_emit` in a native body | Atmos (`emit` in a `step` written in Atmos) | decided |
| 148 | Events of a frame | in an environment with frames (pico), in this order: the input and then `:frame [n :int, us :int]` in `env.step.pre`, the time (`:clock`) by the runtime, and `:draw` in `env.step.pos`; the names of the events are those of Atmos | Atmos (one vocabulary, and the order inside a frame) | decided |
| 168 | Steps and `emit` | a step that emits is a `func :control` (153); it emits to all, and not to a task, and does not call another `func :control`; the pins of Arduino are still emitted in C, from the list of the pins that the program awaits (88), which Ceu has no way to traverse | new | provisional |
| 219 | Key events | `:key.dn` and `:key.up` are `[char :int?, key :Key?, keypad :bool, raw :int, ctrl :bool, shift :bool, alt :bool, caps :bool]`: `char` is the byte of a printable key, and `key` a tag of the hierarchy `:Key` (`:Key.Enter`, `:Key.Arrow.Left`, `:Key.Ctrl.Left`); each is `nil` when the key has none (182), and a key with a char and no tag has a `nil` key, since a field has a single type; the modifiers are fields, not bits | Atmos (fields and names; there `key` is also the char) | decided |
| 220 | Mouse events | `:mouse.motion`, `:mouse.button.dn`, and `:mouse.button.up` are a position of pico plus the buttons, `[mode, x, y, anchor :Anchor, left :bool, right :bool, middle :bool]`, so that an event is an argument of the functions of pico; `:Anchor` is a union, by the hierarchy of tags (128): `type :Anchor { :C ; :NW ; ... ; :XY = [x :float, y :float] }` | Atmos (fields; there an anchor is a tag or a table) | decided |
| 221 | A closed window | the step emits `:quit`, and then returns `true`, which ends the loop (142); the program does not decide | Atmos | decided |

# Memory

The values of Ceu are of three classes:

1. basic values (`10`, `true`, a tag), which are always copied;
2. compound values of fixed size, the *flat data*: a `type` with no
   recursion, as a point, a rectangle, or the value of an event;
3. compound values in the heap, as a vector with no limit or a recursive
   `type`, which are still to be designed.

The decisions below are for the flat data.
A compound value is only used by reference, as in Atmos and Java, and a
declaration says where its memory is:

```
type :Point = [x :int, y :int]
type :Rect  = [own tl :Point, own br :Point]    ;; embedded: 4 ints
type :Line  = [val a :Point, val b :Point]      ;; referenced: 2 pointers

own p = [x=10, y=20]        ;; the memory is here, in the block
val q = p                   ;; a reference to `p`, with no copy
set q.x = 99                ;; `p.x` is 99
own r = copy(p)             ;; a copy is explicit

func mk (x :int)     -> own :Point { ... }      ;; a new value
func id (val p :Point) -> val :Point { ... }    ;; a reference
```

The difference from pointers is that only what holds a value is marked (a
declaration, a field, a parameter, a return): there is one type, `:Point`,
and every use reads the same, with no `&`, `*`, or `->`.

## Decisions

| #  | Subject              | Decision                                                                 | Source                                   | Status      |
|----|----------------------|--------------------------------------------------------------------------|------------------------------------------|-------------|
| 92 | `own`                | the new name of `pin` (3, 9, 10, 53): in Ceu it is the memory itself, not a mark on a value of the heap, and `pin` is also a common name in a microcontroller (78) | new (Atmos has `pin`) | decided |
| 93 | Only references      | every name of a compound value is a reference: `own` is the place of the memory, `val` and `var` refer to it, an access is always `t.v`, and the type is the same for all of them | Atmos (as Java) | decided |
| 94 | `var` and `own`      | a `var` may refer to another value (`set q = p2`, 17); there is no `own var`, since a place does not change its address | Atmos (`var`), new (no `pin var`) | decided |
| 95 | Copy                 | never implicit: a reference may not leave the block of its memory, which is a compile error (10), and a copy is written, `copy(x)` | Atmos (`invalid escape`, `data.copy`) | decided |
| 96 | New value            | a new compound value (a constructor, a `copy`, or the result of `-> own :T`) goes to an `own`, where it is built in place; it is an error in a `val` or `var`, which only refer to what already exists; as an argument of a `val` parameter, it is a temporary that lasts for the call (replaces the anonymous value in the block) | new | decided |
| 97 | Assignment to an `own` | `set p = [x=1, y=2]` writes over the same memory, and every reference to `p` sees the new content; no value leaves the place, so nothing is counted | C (assignment of a struct) | decided |
| 98 | Field of a `type`    | of a compound type, always with a word: `own tl :Point` is embedded, `val tl :Point` is a reference (`var`, one that may refer to another value); a field of a basic type has no word | new (the words of a block) | decided |
| 99 | Return of a function | of a compound type, always with a word: `-> own :Point` gives a new value, which may go to an `own`; `-> val :Point` gives a reference, which needs a `copy` to go to an `own` | new | decided |
| 100 | Parameter           | of a compound type, always with a word: `own p :Point` is memory of the function or task, and only takes a new value or a `copy` (as a task that outlives its caller requires); `val p :Point` is a reference; a parameter of a basic type has no word, and `var` is optional | Atmos (`pin` parameter), new | decided |
| 103 | Level of a returned reference | the result of `-> val :T` counts as a local of the block of the caller, whatever the function refers to: to keep it in an outer place, a `copy` is written | new (not the lifetimes of Rust) | decided |
| 120 | Value of an event | what an `await` or a `loop on` receives is a reference (`val e = await :X`) to the value of the `emit`, which may itself be a reference (`emit :X p`), with no copy and no counting. It is valid until the next statement of the receiver that yields control (`await`, `emit`, `spawn`, or a call of a function that has one), as a reference to a task (151): a nested `emit` may abort the block of the emitter, whose memory is then reused. To keep it, a copy is written, `own k = copy(e)` (95) | Céu (a pointer does not cross a yielding statement) | decided |
| 151 | Reference to a task | `:T` is a reference in hand, as the result of a `spawn` or the variable of `loop b in birds`: it is valid until the next statement that yields control (`await`, `emit`, `spawn`, or a call of a function that has one), and may not be kept across it | Céu (a pointer does not cross a yielding statement) | decided |
| 152 | `:T??` of a task | a reference that may be kept, in a variable, a field, or a vector, also in a block outside the one of the task: it becomes `nil` from outside, when the task terminates, while a `:T?` is only `nil` by an assignment, and a `:T` never is (182 to 184). Each `own` that holds such references has one hidden trail in its block, which awakes when a task of that type terminates, before the other trails, and sets to `nil` the references to it. An access is direct, and `nil` is the error of 57 and 58. No generation number, no counting, and no `set :out` | Céu (`var&?`), Atmos (`set :out`, in its first form) | decided |
| 153 | Function that yields control | marked with a tag after `func`: `func :control kill (b :Bird) -> :nil { emit @b :die }`. A function with an `emit` or a `spawn`, or that calls a marked function, must have the mark, which the compiler checks; a function of native body declares it. A call of a marked function is a statement that yields control (120, 151), which the reader sees in the declaration | new (the tag as `par :any`; Céu has `code/tight` and `code/await`) | decided |
| 154 | Reference into another task | a reference to memory of another task, as `val r = b.pub`, follows the reference to the task (151): it is valid until the next statement that yields control, and may not be kept, since no `nil` protects it | Céu | decided |
| 166 | Call of a `func :control` | is a whole statement, or the whole value of a `val`, `set`, or `return`, as an `await`; if what it starts aborts the caller, neither the function nor the caller goes on (123) | new | provisional |
| 167 | `spawn` in a function | only into a pool, `spawn @birds Bird()`, since the block of the function ends before the task | new | provisional |
| 155 | `copy` | follows the words: it copies what the value owns, and a `val` or `var` field of the copy is the same reference; so it has a fixed cost, and no error for a cycle. It is an operation of the language, `copy(x)`, for any type, and not of a module `data` | new (Atmos has `data.copy`, which is deep) | decided |
| 156 | Word of a type with subtypes | a type whose subtypes have values, as `:pin`, is a basic value: it is copied, and has no word, `task Blink (pin :pin)` (108) | new | provisional |
| 157 | Reference to a temporary | a function that returns `val` and receives a temporary (96) gives a result that may be used, but not kept | new | provisional |
| 158 | `var` and events | a reference to the value of an event goes to a `val`, and not to a `var` or to a field, which may be used later (120, 154) | new | provisional |
| 159 | Store in a field | what a `var` field refers to has to live at least as the record; through a parameter or a `var`, whose record is not known, it has to be of the outermost block | new | provisional |

# Types

A type is declared with `type`, and its name is a tag:

```
type :Pos = [x :int, y :int]        ;; AND: a record

type :Shape = [x :int, y :int] {    ;; OR: the subtypes
    :Circle = [r :int]              ;; x, y, r
    :Rect   = [w :int, h :int]      ;; x, y, w, h
}

type :collided                      ;; no fields: an event with no value
```

The syntax:

```
Type  ::= `type` TAG Body
Body  ::= [`=` Base] [`as` Value] [`{` { Sub } `}`]
Sub   ::= TAG Body                      ;; relative: `:Circle` is `:Shape.Circle`

Base  ::= `[` Field { `,` Field } `]`   ;; record
        | Type'                         ;; made of another type (133)
        | NATIVE                        ;; type of C (70)

Field ::= [`own`|`val`|`var`] ID Type' [`=` CONST]  ;; word: 98, default: 160
Type' ::= TAG [ `[` [N] `]` ]           ;; :int, :int[10], :int[]
        | `(` Type' { `,` Type' } `)`   ;; tuple (134)
Value ::= INTEGER | NATIVE              ;; external value (37, 73, 145)
```

A type is not extended from outside, for now (175).

## Decisions

| #  | Subject              | Decision                                                                 | Source                                   | Status      |
|----|----------------------|--------------------------------------------------------------------------|------------------------------------------|-------------|
| 127 | Word of the declaration | `type`, not `data`: the declaration is not only of records (70 to 72), and a tag is a type (14) | new (as Go, Haskell, TypeScript); Céu and dceu have `data` | decided |
| 128 | AND and OR          | the AND is the record, `[x :int, y :int]`; the OR is the hierarchy of tags, whose subtypes are the alternatives, with no separate constructor of unions; the fields of the parent are inherited (confirms 33 to 35) | dceu, Céu (`data A.B`); not Ce (`<...>`), Rust (`enum`), C (`union`) | decided |
| 129 | Value of a parent   | none: a type declared with `{ ... }` is only the OR of its subtypes, and `:Shape [...]` is a compile error; a program that wants the generic case declares a subtype for it, `:Shape.Other`; since a type is only extended from outside if it has `{ ... }` (175), a type with values never becomes a parent (reverses the first decision, in which every tag could be instantiated, as in dceu) | new (as the `enum` of Rust); Céu has `as nothing` for it | decided |
| 130 | Event with no value | is declared, as any type, `type :collided`: a tag that is not declared is an error (confirms 72) | new (follows 20); not Atmos and dceu, where a tag needs no declaration | decided |
| 131 | Tags and types      | there is no difference: every tag is declared by a `type`, and in an expression, `:collided` is the value of that type, its constructor with no fields. There is no type `:tag` for "any tag": a tag as a value always has its declared type, `pin :pin` | new (Atmos and dceu have tags as primitive values) | provisional |
| 132 | `:` in a type       | `val x :int`, not `val x: int`: the `:` is part of the name of the type, the same in a declaration and in a value, as `await :draw` and `emit :collided`, which are thus distinct from `await dt`, on a variable (49); confirms 13 and 14 | dceu | decided |
| 133 | Type made of another | `type :clock = :int` is a new type, distinct from `:int`, with the same representation, and not another name for it: an event matches by type (20), so `await :clock` does not awake with any `:int`. A `:clock` reads as an `:int` with no conversion (`xx + speed*us`), and only the opposite is explicit (replaces 71) | new (as `type T int` of Go, `newtype` of Haskell; not the `typedef` of C) | decided |
| 139 | Record with no declaration | is not a type: a field with a name requires a `type`, and `[x=1, y=2]` takes the type that the context expects (74); the anonymous and structural form is the tuple, `(:int, :int)` (134) | Céu and dceu; not Atmos (tables), TypeScript | decided |
| 145 | Automatic external value | a tag with no `as` takes the value of the sibling before it plus 1, so that one `as` in the first is enough: `:Up as 10`, then `:Down` is 11; if no sibling before it has an `as`, it has no external value, and its conversion to `int` is an error (extends 37) | C (`enum`), dceu (`enum` in sequence); Céu has one `as` per tag | decided |
| 146 | Payload in a hierarchy | in a path from a root to a leaf, if a single tag has a payload, it may be of any type, `:wheel = :int`, and the tags below inherit it, `type :pin = :bool { :2 as 2 }`; if two or more have one, all must be records, whose fields are added: `type :Event = [ts :int] { :Key = [key :int] }` | new; dceu (records) | decided |
| 147 | Type of a field      | each field has its own type, `[x :int, y :int]`: there is no `x, y :int` that shares one | new | decided |
| 160 | Omitted field | a field may declare a default, a constant, `type :Pos = [x :int, y :int = 0]`, which `:Pos [x=1]` takes for `y`; to omit a field with no default is a compile error, and never a silent zero (replaces that part of 74, and resolves open 1) | Céu (`data` with defaults); not C (zero), dceu (all written) | decided |
| 161 | Value of a type | `:Pos [x=1, y=2]`, with the tag before the record; the tag is omitted when the context gives the type (16), as a declaration with a type, `own q :Pos = [x=1, y=2]`, or an argument; with subtypes, the tag is written where it chooses one, `emit :Event.Key [key=10]` (confirms that part of 74) | dceu (notation); not Rust (`Pos { x: 1 }`, always) | decided |
| 162 | Values with no name | in `[...]`, the values with no name come first, in the order of the fields, and the others have names: `:Pos [1, 2]`, `['%', x=0, y=0.5]` (confirms that part of 74) | dceu (`:Pos [1,2]`), Atmos | decided |
| 163 | Type of a character | `:char` and `:byte` are two names of the same type, `:u8`, with no conversion between them: `:char` for a text, `:char[]`, and `:byte` for raw data, `buf :byte[64]`; `'%'` is a `:char`, not an `int` (replaces that part of 75, and the `:bytes` of 69) | C (`char`, `uint8_t`), Go (`byte` is `uint8`), Céu (`byte`) | decided |
| 164 | Test of a subtype | `match s { :Circle => ... ; :Rect => ... ; else => ... }`, with a head and a tag in each case, as in Atmos (the `ifs` of 83 has no head, only conditions); inside a case, the value has that subtype, so that `s.r` is checked at compile time; the operator `is` may also exist, for a single test | Atmos (`match`, `is`), dceu | decided |
| 165 | Cases of a `match` | over a type, they must cover all of its subtypes: a missing case with no `else` is a compile error, so that a new subtype points to every `match` that forgot it; a parent has no value of its own (129), so the cases of its subtypes are complete, and a case for the parent itself covers all, as an `else` | new (as the `match` of Rust); not Atmos (`nil`) | decided |
| 174 | Head of a `match` | a variable, `match s { ... }`, which has the type of the case inside it, or any expression (200); a tag may omit the one of the head, `:Circle` or `:Shape.Circle`; the cases are those of 195 | new | provisional |
| 175 | Extension of a type from outside | none, for now: a subtype is only declared inside the `{ ... }` of its parent, so that a hierarchy is read in one place, and a type with values never becomes a parent (129); a name with dots at the top, as `type :mouse.button.dn`, is written nested; whether a type may be extended from another file (35) is open (open 14) | new, for now; dceu and Céu (`data A.B`) extend | decided, for now |
| 176 | Kind of a hierarchy | if any type of a hierarchy is a record, its values are compound, with `own` and `val`; otherwise they are basic, as `:pin` and `:Dir`, and, with no payload, may be compared, `d == :Dir.Up` | new (as the `enum` of C) | decided |
| 177 | Tag with a payload, alone | is not a value: `:pin.13`, of `type :pin = :bool { ... }`, is a compile error where a value is expected, and no payload is a silent zero (160); the conversion of 105 takes a tag, and `:int :pin.13` is its external value (37), a constant at compile time, so that a function takes the number, `func arduino.digital.write (pin :int, v :bool)` and `arduino.digital.write(:int :pin.13, true)`; the examples and decisions of the pins (89, 109, 121) are to be adjusted | new; as Rust and Swift, where a variant with a payload alone is a constructor, not a value | decided |
| 178 | Literal and a new type | a literal adapts to `:clock`, `val t :clock = 10` and `set t += 1`, and any other `:int` is explicit, `:clock n` | Go (constants) | decided |
| 179 | External value, where | only a type with no subtypes has one: an `as` in a type declared with `{ ... }` is a compile error, since a parent has no value of its own (129) and there is nothing to convert; `:int x` of a type with no external value is also a compile error (145) | new | decided |
| 182 | `nil` in the type | a `:T` is never `nil`, and only a `:T?` may be: `val b :Bird? = spawn @birds Bird(...)` (56); for any type, also a basic one; a `nil` where a `:T` is expected is a compile error (replaces 57, resolves open 6) | Céu (`?`); as Kotlin and Swift; not Atmos (no mark) | decided |
| 183 | Kept reference to a task | has a mark of its own, distinct from `:T?`: a `:T?` only changes by an assignment, for any type, and has no hidden trail; the kept reference becomes `nil` from outside, with the hidden trail of 152, whose cost the mark shows | Céu (`&?` and `?`) | decided |
| 184 | `??` in a type | the mark of 183: `var target :Bird??`, also as an element, `:Bird??[5]`; the operators `??` and `!?` of Atmos are assumed to leave the language, so as not to be confused with `?` and `!` (the test of a label, 172, is to be redone) | new (Céu has `&?`) | decided |
| 199 | Use of a `:T?` | after a test, the value counts as a `:T`, with a plain access: `if b { emit @b :collided }`; the test is an `if` or any other comparison (`b != nil`, `&&`, `until`, `match`); `b!` only asserts with no test, and is the error of 58 if `nil` | new (as Kotlin and Swift); not Céu (`b!` in every access) | decided |
| 205 | Use of a `:T??` | a test gives a `:T` in hand (151): `if target { emit @target :collided }`; it is valid until the next statement that yields control, after which an access is a compile error, and the test is written again; a `watching` is not required | new (follows 151); not Céu (`watching` on a `var&?`) | decided |
| 206 | `?` in a basic type | for any type: a number or a `:bool`, as `:int?`, has one more byte, which says if there is a value; a tag (`:Key?`) and a reference (`:Bird?`) have no cost, since `nil` is a spare value | Céu (`var int?`); as Swift | decided |
| 207 | First value of a `:T?` | a declaration with no value starts as `nil`, with nothing written: `var target :Bird??`, `var n :int?` | Céu (`var int? v`) | decided |
| 208 | How long a test of a `:T?` holds | until something may change the value: for a `val`, in all the block; for a `var` or a field, until the next assignment to a `:T?` or to a record, call of a function with a body in Ceu, loop, or statement that yields control; after `if n == nil { return }`, `n` is a `:T` | Kotlin | provisional |
| 209 | `:bool?` as a condition | `if b` is an error, since it may test the value or the `nil`: `b != nil` | new (as Swift) | provisional |
| 210 | `:T?` in an `==` | `n == 10` is false if `n` is `nil`, and so it is also a test (199) | Kotlin, Swift | provisional |
| 211 | Trails of a `:T??` | one for each `:T??` in the memory of a variable, and not one for the whole `own` (152); they also become `nil` when the task is aborted | new | provisional |
| 212 | Limits of `:T?` and `:T??`, for now | no `own` of a `:T?` of a record; no `:T??` in a parameter, in a tuple, in `pub`, or in a variable of a function | new | provisional |

# Tuples

A tuple is an anonymous value of a few fields, with no names:

```
func f () -> (:int, :int) { return (10, 20) }

val (x, _) = f()            ;; opens the tuple, and discards a field
own t = (10, 20)            ;; the memory of the tuple, as of any compound
```

## Decisions

| #  | Subject              | Decision                                                                 | Source                                   | Status      |
|----|----------------------|--------------------------------------------------------------------------|------------------------------------------|-------------|
| 134 | Multiple values     | a tuple, an ordinary compound value, which may also be the value of an event; not multiple returns, which exist only in the return | Céu (`event (int,int)`); not Go, Odin, and Atmos | decided |
| 135 | Notation            | parentheses, in the type `(:int, :int)` and in the value `(10, 20)`; `[...]` is not used, since it is a record or a vector; `(x)` is only grouping, so there is no tuple of one field | Céu (`(int,int)`), Atmos (`(a, b)`) | decided |
| 136 | Return of a tuple   | always a new value, with no word: `-> (:int, :int)` (an exception to 99) | new | decided |
| 137 | Field of a tuple    | of a compound type, with a word, as in a `type` (98): `(own :Point, :int)` embeds, `(val :Bird, :int)` refers | new (follows 98) | decided |
| 138 | Access to a tuple  | `val (x, y) = t` opens it, where `_` discards a field; `t.0`, `t.1` is the access by position, from 0, as in a vector, and only with a literal number, since each field has its own type | Céu (`(v1,_) = await e`), Atmos (`_`), Rust and Swift (`t.0`) | decided |
| 140 | Words when opening | one word outside, for all fields, `val (x, y) = f()`, or one word in each field, `(own p, val n) = f()`; not both; `_` has no word | new | decided |
| 149 | Assignment with a tuple | `set (x, y) = f()`, to variables that exist; the right side is evaluated before, so that `set (x, y) = (y, x)` swaps them | Céu (`(v1,v2) = await e`), Atmos | decided |
| 150 | Equality of types of tuples | structural: two tuples with the same types of fields, in the same order, have the same type, with no tag and no subtypes; `:clock` and `:int` are distinct also inside a tuple (133) | new (as Rust and Swift) | provisional |
| 214 | `own` outside the names of a tuple | `own (p, n) = f()` also accepts a field of a basic type, which is then a `val` | new (after 140) | provisional |

# Comparisons

The `??` of Atmos tests a type, a tag, or a structural subtype, in this
order, at run time. In Ceu, the types are known, and the test is chosen at
compile time by the right side:

```
b1 ~~ ::alive::             ;; the task is at the label
s  ~~ :Circle               ;; subtype, which reads the tag of `s`
x  ~~ 10                    ;; the same as `x == 10`
t  ~~ "abc"                 ;; the same bytes
p  ~~ q                     ;; content
p  ~~ [x=1]                 ;; pattern: `p.x == 1`
e  ~~ :Key [key=10]         ;; subtype and fields
```

## Decisions

| #   | Subject              | Decision                                                                 | Source                                   | Status      |
|-----|----------------------|--------------------------------------------------------------------------|------------------------------------------|-------------|
| 185 | `~~` and `!~`        | the operators of matching, in the place of the `??` and `!?` of Atmos, which would be confused with the marks `?` and `??` of a type (182 to 184); `a !~ b` is the negation of `a ~~ b`; equality is `==` and `!=` | new (as `=~` and `!~` of Perl and Ruby); Atmos (`??`, `!?`) | decided |
| 186 | Test of a basic type | does not exist: `x ~~ :int` is a compile error, since the type of `x` is known, and there is no primitive `type(x)` | Rust, Go, Céu; not Atmos (`is.type`, `type`), Swift (a constant) | decided |
| 187 | Test of a subtype    | `s ~~ :Circle`, which reads the tag of `s`, also for a hierarchy with no fields, `d ~~ :Dir`; there is no primitive `tag(s)`, since there is no value for "any tag" (131); replaces the `is` of 164 | Céu, Kotlin, Swift (only the operator); not Atmos and dceu (`tag`) | decided |
| 188 | Test of a label      | `b1 ~~ ::alive::` (rewrites 172); with no function for the same test, for now (197) | Atmos (`??`, `data.at`) | decided |
| 189 | `~~` with a basic value | `x ~~ 10` is the same as `x == 10`, so that a value as a case of a `match` follows the rule of the other cases | Atmos, Swift (`~=`), Ruby (`===`), Rust | decided |
| 190 | `~~` with a text     | `s ~~ "abc"` holds with the same length and the same bytes, also as a case of a `match` | Atmos, Rust; not C, Céu, Java (a function) | decided |
| 191 | `~~` between compound values | compares the content of the first value, whether it is an `own` or a `val`, and then follows the word of each field: an `own` field by content, recursively, and a `val` field by identity; the `own` fields are embedded, a tree of a fixed size, so that a cycle, which only a `val` field may close, is never followed; there is no `is.deep` | new (as Swift: a struct by content, a reference by `===`); not Atmos (`is.deep` follows all) | decided |
| 192 | `==` between compound values | identity: the same memory, as the tasks of 116 and the `val` fields of 191; for `own p`, `own q` with the same content, and `val r = p`: `p == r`, `p != q`, `p ~~ q` | Atmos, Java, Swift (`===`); not Rust, Go (content), C (none) | decided |
| 193 | Omitted field of a pattern | ignored: a record written at the right of `~~` is a pattern, and `p ~~ [x=1]` is only `p.x == 1`, also when `y` has a default (160) | Atmos, Python; not Rust (`..`) | decided |
| 194 | Pattern with a tag, and nested | `e ~~ :Key [key=10]` holds if `e` is a `:Key`, or a subtype of it, and `e.key == 10`; a record inside a pattern is also a pattern, partial at any level, in an `own` or a `val` field: `e ~~ :Mouse [pos=[x=1]]` | Atmos, Rust, Python, Swift | decided |
| 213 | Value after a tag, in a test | `e ~~ :wheel 10` tests the subtype and its value, when it is not a record | new (as 194) | provisional |
| 195 | Cases of a `match`, any | a case is anything that may be at the right of `~~`, a tag, a value, a text, or a pattern, and `match h { i => ... }` runs the first case with `h ~~ i`; the cover of all cases (165) holds when the cases are tags; a case with a condition, as a guard or a lambda, is not supported for now, and is open | Atmos, Swift (`~=`), Ruby (`===`) | decided |
| 200 | Head of a `match`, with no `it` | the head may be any expression, with no name: `match f() { 10 => ... }`; to access the fields of a case, the value is named before, `val s = f()` and `match s { :Circle => print(s.r) }` (174). There is no implicit `it` in a `match`, an `if`, or any other statement (the first form of this decision, and 203 and 204, were reverted); `it` is only intended where Atmos has it, in a lambda and in the `until` of an `await`, when Ceu has them | Atmos with no lambda, C; not Kotlin (`when (val s = f())`) | decided |
| 201 | Case with alternatives | separated by commas, `:esc, :cont, :no => ...`, which holds if the head matches any of them | Swift, Kotlin; not Rust and Python (`\|`), Atmos (a lambda with `is.in`) | decided |
| 202 | Range as a case | postponed, until Ceu has a notation for a range and an example asks for it; until then, an `ifs` | Atmos with no lambda, C; not Rust (`3..=8`), Swift, Kotlin | decided |
| 218 | Pattern of an `await` | what may be at the right of `~~`, with no `&`: `await :pin [n=2]` and `loop e on :pin [n=2]` awake if `e ~~ :pin [n=2]`; the pattern is a comparison of fields (193, 194), which creates no value (replaces 47) | Atmos (current manual), Erlang (`receive`); not Céu (`until`) | decided |
| 215 | `until` and `while` of an `await` | a pattern takes a condition as its last clause, in an `await` and in a `loop on`: `await :X until it.n > 3` awakes with the first event that the pattern matches and for which the condition holds (`while`: does not hold); inside it, `it` is the event, and so is the name that the statement declares, `val e = await :X until e.n > 3`; the pattern remains, for equality (extends 46). It is the only implicit `it` of the language, for now (200) | Atmos (`until`, `while`, `it`), Céu (`v = await X until v > 3`); as the guards of Swift (`where`) and Erlang (`when`) | decided |
| 216 | Lambdas | postponed, until an example asks for one: Ceu has no function as a value, and a lambda requires the type of a function and what it may capture with no heap; when it exists, `\{ ... }` has the implicit parameter `it`, as in Atmos | Atmos (`\{ it + 1 }`); Céu has none | postponed |
| 217 | `it` is reserved | a keyword: a declaration of `it` is a compile error, and so is its use outside the `until` or `while` of an `await` or `loop on` (215), so that there are never two `it` in scope | Swift (`$0` is not a name); not Atmos and Kotlin (a common name, which the implicit one hides) | decided |

# Open

1. **Optional arguments**: resolved by 160.
2. **Reference to a task of an inner block**: resolved by 152.
3. **Records of a fixed type** (8): how a type is declared, and the meaning of
   the modes `'!'` and `'%'`.
4. **Public fields of a task**: resolved by 110 to 113.
5. **Is `&` needed?** (26, 47). In Atmos, `&[...]` avoids a table in the heap
   at each evaluation. In Ceu, a temporary record is on the stack (23) and a
   pattern becomes a comparison of fields, so that `[n=2]` and `&[n=2]` cost
   the same. In a pattern, it is not written (218); whether the language
   needs it elsewhere is open.
6. **A mark for a type that admits `nil`**: resolved by 182 to 184.
7. **Value of a `watching`** (66, discarded in birds 06). In Atmos, it is a
   boolean plus the values of the block or of the pattern, which depends on
   how Ceu is to have multiple values.
8. **Which inputs generate events**: resolved by 88.
9. **Division of integers**: resolved by 91.
10. **Reference counting** (92 to 100). The flat data need none. Whether
    the values of the heap (class 3) may also have none is open.
11. **Level of a returned reference**: resolved by 103.
12. **Values of the heap**: `new`, a recursive `type`
    (`type :List = [v :int, val next :List]`, as the `pool[] List` of Céu),
    and a vector with no limit under a live reference.
13. **Assignment that changes a subtype** (35, 97): the new content of an
    `own` may be of another subtype, while a reference still expects the
    old one.
14. **Extension of a type from outside** (35, 175): for now there is none.
    If it returns, the candidate rule is that only a type declared with
    `{ ... }`, which may be empty, takes subtypes from another place.
15. **Comparisons, to decide when needed** (185 to 202, 218): a case of a
    `match` with a condition (195; in Atmos, a lambda, used mostly for
    alternatives, 201, and ranges, 202); "one of these" outside a `match`
    (the `is.in` of Atmos; today `||`, or a `match` with alternatives), and
    the membership in a vector; the order of two texts (the `is.order` of
    Atmos).
