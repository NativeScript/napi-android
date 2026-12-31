#!/bin/sh
# Host (macOS/Linux) regression test for promise-job draining. It links the REAL QuickJS-NG engine,
# napi/quickjs/quickjs-api.c and napi/quickjs/jsr.{h,cpp} (NapiScope), and checks that a continuation
# never runs inside a native -> JS callback made from a job. No device or NDK needed.
# Needs the quickjs-ng submodule (git submodule update --init test-app/runtime/src/main/cpp/napi/quickjs/source_ng).
# Usage: sh run.sh [path-to-a-different-jsr-dir]   (e.g. a copy of the old jsr.h/jsr.cpp to see the test fail)
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
CPP="$HERE/../../main/cpp"
Q="$CPP/napi/quickjs/source_ng"
OUT=${TMPDIR:-/tmp}/qjs-job-reentrancy.$$
mkdir -p "$OUT"
trap 'rm -rf "$OUT"' EXIT
JSR_DIR=${1:-$CPP/napi/quickjs}
INC="-I$HERE/stub -I$JSR_DIR -I$CPP/napi/quickjs -I$Q -I$CPP/napi/common -I$CPP/runtime -I$CPP/runtime/include -I$CPP/runtime/jni -I$CPP/runtime/exceptions -I$CPP/runtime/util"
for f in quickjs libregexp libunicode dtoa; do
  cc -c -O1 -w -D_GNU_SOURCE -DNDEBUG -I"$Q" "$Q/$f.c" -o "$OUT/$f.o"
done
cc -c -O1 -w -D__QUICKJS_NG__ -D__QJS_NG__ $INC "$CPP/napi/quickjs/quickjs-api.c" -o "$OUT/api.o"
c++ -c -std=c++20 -w -D__QUICKJS_NG__ -D__QJS_NG__ $INC "$JSR_DIR/jsr.cpp" -o "$OUT/jsr.o"
c++ -c -std=c++20 -w -D__QUICKJS_NG__ -D__QJS_NG__ $INC "$HERE/stubs.cpp" -o "$OUT/stubs.o"
c++ -c -std=c++20 -w -D__QUICKJS_NG__ -D__QJS_NG__ $INC "$HERE/job_reentrancy.cpp" -o "$OUT/test.o"
c++ "$OUT"/*.o -o "$OUT/job_reentrancy"
"$OUT/job_reentrancy"
