#!/bin/sh
# SPDX-License-Identifier: LGPL-2.1-or-later
# Real UNIX sockets and GLib fd watches; mocked native symbols and LS2.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
chmod 700 "$tmp"
touch "$tmp/dts.png" "$tmp/dolby-dts.png"
cxx=$(command -v g++)
flags="-std=c++11 -O2 -Wall -Wextra -Werror"
"$cxx" $flags -fPIC -shared -o "$tmp/libmock-native.so" mock-native.cpp
"$cxx" $flags -DDTSX_TOAST_TEST "-DDTSX_TOAST_DIRECTORY=\"$tmp\"" \
    "-DDTSX_TOAST_ICON_DIRECTORY=\"$tmp\"" \
    "-DDTSX_TOAST_WATCHER=\"$tmp/sound-output\"" -fPIC -shared -fvisibility=hidden \
    -Wl,--version-script=dtsx-toast.exports \
    -o "$tmp/libdtsx-toast.so" dtsx-toast.cpp -ldl -pthread
"$cxx" $flags "-DDTSX_TOAST_DIRECTORY=\"$tmp\"" -rdynamic \
    -o "$tmp/mock" test-toast.cpp -L"$tmp" -lmock-native \
    -Wl,-rpath,"$tmp" -l:libglib-2.0.so.0
env -u DTSX_TOAST_ENABLE LD_PRELOAD="$tmp/libdtsx-toast.so" "$tmp/mock" -scom.webos.pipeline._testPipeline
DTSX_TOAST_ENABLE=1 LD_PRELOAD="$tmp/libdtsx-toast.so" "$tmp/mock" -scom.webos.pipeline._testPipeline
cat "$tmp/trace.log"
