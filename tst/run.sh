#!/bin/sh
# Each tst/*.ceu starts with its expected result:
#  ;;! <error>      a compile error that contains <error>
#  ;;> <line>       the lines of the output
#  ;;@ <options>    more options of the compiler
cd "$(dirname "$0")/.." || exit 1
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
ok=0; bad=0
for f in tst/*.ceu; do
    err=$(sed -n 's/^;;! //p' "$f")
    sed -n 's/^;;> //p' "$f" > "$TMP/exp"
    ./ceu --env=tst/env $(sed -n 's/^;;@ //p' "$f") --emit=c "$f" > "$TMP/x.c" 2> "$TMP/out"
    if [ $? = 0 ]; then
        ${CC:-cc} -Wall -Wno-unused-function -Isrc -Itst/env "$TMP/x.c" -lm -o "$TMP/x" 2> "$TMP/out" && "$TMP/x" > "$TMP/out"
    fi
    if [ -n "$err" ]; then
        grep -qF -- "$err" "$TMP/out"
    else
        cmp -s "$TMP/exp" "$TMP/out"
    fi
    if [ $? = 0 ]; then
        ok=$((ok+1))
    else
        bad=$((bad+1)); echo "FAIL $f"; cat "$TMP/out"
    fi
done
echo "$ok passed, $bad failed"
[ $bad = 0 ]
