#!/bin/sh
# rivr - the cases of tests/tools/re2rv.rv: the module of tests/mod/regexgen.pats
# in the layout of rivr --format is tests/mod/regexgen.rv (which
# tests/regexgen.rv runs on every target), the constants alone, and the
# messages for patterns it cannot take
# Copyright (C) 2026 René Rebe <rene@exactco.de>
# SPDX-License-Identifier: GPL-2.0-only
d=$1
mkdir -p $d || exit 1

$PROG tests/mod/regexgen.pats > $d/gen.rv 2> $d/err
echo "-- exit $?"
cat $d/err
${RIVR:-build/rivr} --format $d/gen.rv > $d/out
cmp -s $d/out tests/mod/regexgen.rv && echo same || echo differs

$PROG -r tests/mod/regexgen.pats | grep -v '^$'
echo "-- exit $?"

# at most 1750 bytes of tables a pattern: every pattern's DFAs, and of the
# three tables of groups the two those bytes hold too
$PROG -m 1750 tests/mod/regexgen.pats | grep -c '_one = '

# -s: patterns that need their program when the program runs are errors
printf 'a (x*)(x*)\nb (?<k>x+)\nc [a-z]+\n' > $d/needs
$PROG -s $d/needs > $d/out 2> $d/err
echo "-- exit $?"
sed "s,^$d/,," $d/err

# a program of patterns with their tables has none of the compiler
R=${RIVR:-build/rivr}
h=$($R --host-target)
printf 'fn isize main() {\n    Regex re(pair);\n    Str t("x key=42;");\n    if (re.search(t, 0) && re.start(2) == 6) 0 else 1\n}\n' > $d/only.rv
$R --target $h -O2 -g lib/std/string.rv lib/std/vector.rv lib/std/regex.rv tests/mod/regexgen.rv lib/sys/$h.rv lib/std.rv $d/only.rv -o $d/only
$d/only
echo "-- exit $?"
llvm-readelf -s $d/only | grep -c 'Compiler\.\|Regex\.vm\|Regex\.dstep'

printf 'a (b\nc x**\n# d\n\ne [ab]*a[ab]{24}\n' > $d/bad
$PROG $d/bad > $d/out 2> $d/err
echo "-- exit $?"
sed "s,^$d/,," $d/err
wc -c < $d/out
