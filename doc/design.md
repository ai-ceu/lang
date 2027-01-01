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
| 3  | Declarations         | `val` (immutable), `var` (mutable), `pin` (owner)                        | Atmos                                    | decided     |
| 4  | Assignment           | `set x = e`                                                              | Atmos                                    | decided     |
| 5  | End of statement     | line break, no `;`                                                       | Atmos                                    | decided     |
| 6  | Libraries            | `import math`, then `math.sin(x)`                                        | Atmos                                    | decided     |
| 7  | Environment calls    | a call, `pico.open &[...]`, not one output event per setting             | Atmos                                    | decided     |
| 8  | `[field=...]`        | a record of a fixed type, checked at compile time                        | Atmos (notation), Céu (`data`)           | decided, to be detailed (14) |
| 9  | Owned resources      | `pin x = ...`, released at the end of the block                          | Atmos                                    | decided     |
| 10 | Escape of a `pin`    | a compile error, not a runtime error                                     | Céu (scope rule of aliases)              | decided     |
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
| 25 | `spawn` in a `loop`  | requires a pool: with a limit, fixed memory; with no limit, the heap     | Céu (`pool[10]`, `pool[]`)               | decided     |
| 26 | Constant `&[...]`    | a static region: one `static const` object in the generated C, with no runtime flag; its fields are compile-time constants; immutability is part of the type (a read-only parameter); it may go anywhere, with no escape check | Atmos (notation), new (static) | decided |
| 27 | Return type of a task | always written: `-> :int`, `-> :nil`, or `-> :never`                    | Céu (`-> int`, `-> none`, `-> NEVER`)    | decided     |
| 28 | `:never`             | the type with no values, one tag for both uses: a task that never terminates (`-> :never`) and an await that never awakes (`await :never`, which has type `:never`) | Céu (`NEVER`, `FOREVER`), new (one tag; as `never` in TypeScript, `!` in Rust) | decided |
| 29 | Numeric types        | `int`, `uint`, `float`, `i8`..`i64`, `u8`..`u64`, `f32`, `f64`, `isize`, `usize` | new (as Odin, and `float` as Nim); Céu has `int`, `real`, `s32`, `r64` | decided |
| 30 | Size of `int`, `float` | the default of the build: 64 bits, which a build may set to 32        | Atmos (`atm=[integer=32, float=32]`)     | decided     |
| 31 | `float * int`        | implicit promotion from `int` to `float`, never the opposite; a literal adapts to the expected type | Atmos and Céu (as C) | decided |

## Open

1. **Optional arguments** (`pico.open &[title=..., dim=...]`, where fields may
   be omitted). The record may be nominal, not necessarily structural.
    - A. nominal record, an omitted field takes the default of the declaration
      (Céu, `data` with defaults)
    - B. nominal record with `opt` fields, tested by the receiver (Céu,
      `var? int`)
    - C. dynamic hash table, checked at run time (Atmos)
2. **Reference to a task of an inner block** (`set :out` of Atmos, not used
   in birds 01). It is not possible as in Atmos, where the reference remains
   valid after the block ends (a void task), since the memory of a task is
   now in its block. Céu has an equivalent: `var&? T t = spawn T()`, an
   optional reference that is unset when the task terminates, and that must
   be tested before each use.
3. **Records of a fixed type** (8): how a type is declared, and the meaning of
   the modes `'!'` and `'%'`.
4. **Public fields of a task** (not used in birds 01): they need types, and
   `pub` may be renamed to `this`.
