#!/bin/sh
# rivr - makes a program of tests/fuzz/run.sh small that a configuration
# (TARGET/OPTION[/OPTION...], as run.sh's CFGS) compiles wrongly:
# tests/fuzz/rvreduce.cc removes what it can while the program still fails.
# Without PATTERN the failure is output that differs from -O0's, on the host
# and on the target itself (so the reduced program still means the same
# everywhere); with PATTERN it is a compile that fails with PATTERN in its
# messages.
# INPUT: the argument of the runs (run.sh's input that shows the failure).
# usage: tests/fuzz/reduce.sh FILE.rv CONFIGURATION [PATTERN]   (FILE.rv is reduced in place)
# Copyright (C) 2026 René Rebe <rene@exactco.de>
# SPDX-License-Identifier: GPL-2.0-only

if [ "$1" != --test ]; then
	[ $# -ge 2 ] || { sed -n 's/^# usage: /usage: /p' "$0"; exit 2; }
	f=$(realpath "$1"); shift
	cd "$(dirname "$0")/../.." || exit 1
	. tests/fuzz/common.sh
	build_tool rvreduce
	[ -n "$REMOTE" ] && { REMOTE_M=$(tests/remote.sh -m) || exit 1; export REMOTE REMOTE_M; }
	exec build/rvreduce "$f" "RIVR='${RIVR:-build/rivr}' tests/fuzz/reduce.sh --test '$f' '$1' '$2'"
fi

f=$2 cfg=$3 pat=$4
t=${cfg%%/*} o=$(echo "${cfg#*/}" | tr / " ")
. tests/fuzz/common.sh
RIVR_BIN=${RIVR:-build/rivr}
limits
host=$($RIVR_BIN --host-target)
timeout 60 $RIVR_BIN --target $host -O0 -w $f -o $f.a 2> /dev/null || exit 1
if [ -n "$pat" ]; then
	timeout ${RIVR_TIMEOUT:-300} $RIVR_BIN --target $t $o -w $FUZZ_FLAGS $f -o $f.c 2> $f.err && exit 1
	grep -q -e "$pat" $f.err
	exit
fi
timeout 60 $RIVR_BIN --target $t -O0 -w $f -o $f.b 2> /dev/null || exit 1
timeout ${RIVR_TIMEOUT:-300} $RIVR_BIN --target $t $o -w $FUZZ_FLAGS $f -o $f.c 2> /dev/null || exit 1
timeout 10 $f.a $INPUT > $f.ao 2> /dev/null || exit 1
timeout 30 $(runner $t "$o") $f.b $INPUT > $f.bo 2> /dev/null || exit 1
timeout 30 $(runner $t "$o") $f.c $INPUT > $f.co 2> /dev/null || exit 1
cmp -s $f.ao $f.bo && ! cmp -s $f.ao $f.co
