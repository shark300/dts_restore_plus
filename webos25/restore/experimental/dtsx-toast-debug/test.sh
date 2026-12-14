#!/bin/sh
set -eu
cd "$(dirname "$0")"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
cc=${CC:-cc}
cat > "$work/mock.h" <<'C'
#include <stdbool.h>
typedef int (*Timer)(void *);
typedef struct LSHandle LSHandle;
typedef struct LSMessage LSMessage;
typedef struct LSError LSError;
typedef unsigned long LSMessageToken;
typedef bool (*Filter)(LSHandle *, LSMessage *, void *);
unsigned g_timeout_add(unsigned, Timer, void *);
bool LSCall(LSHandle *, const char *, const char *, Filter, void *, LSMessageToken *, LSError *);
bool LSCallOneReply(LSHandle *, const char *, const char *, Filter, void *, LSMessageToken *, LSError *);
extern Timer queued;
extern void *queued_data;
extern unsigned queued_interval;
extern const char *last_payload;
extern void *last_context;
extern Filter last_filter;
extern unsigned calls;
C
cat > "$work/mock.c" <<'C'
#include "mock.h"
#include <errno.h>
Timer queued;
void *queued_data;
unsigned queued_interval;
const char *last_payload;
void *last_context;
Filter last_filter;
unsigned calls;
unsigned g_timeout_add(unsigned i, Timer f, void *d) {
    queued_interval = i; queued = f; queued_data = d; return 42;
}
bool LSCall(LSHandle *h, const char *u, const char *p, Filter f, void *d,
            LSMessageToken *t, LSError *e) {
    (void)h; (void)u; (void)e; last_payload=p; last_context=d; last_filter=f;
    if (t) *t=19;
    calls++; errno=EAGAIN; return false;
}
bool LSCallOneReply(LSHandle *h, const char *u, const char *p, Filter f,
                    void *d, LSMessageToken *t, LSError *e) {
    (void)h; (void)u; (void)e; last_payload=p; last_context=d; last_filter=f;
    if (t) *t=20;
    calls++; return true;
}
C
cat > "$work/main.c" <<'C'
#define _GNU_SOURCE
#include "mock.h"
#include <assert.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
static int fired;
static void *expected;
int dolby(void *data) __asm__("_ZN12DolbyManager24_dolbyPopupTimerCallBackEPv");
int dolby(void *data) { assert(data==expected); assert(!strcmp(data,"_testPipeline"));
    fired++; free(data); errno=ERANGE; return 0; }
static int other(void *data) { (void)data; return 1; }
static bool filter(LSHandle *h, LSMessage *m, void *d) { (void)h;(void)m;(void)d;return false; }
int main(void) {
    char *p=strdup("_testPipeline"); expected=p;
    assert(g_timeout_add(1000,other,p)==42 && queued==other && queued_data==p);
    assert(g_timeout_add(2000,other,p)==42 && queued==other);
    assert(g_timeout_add(1000,dolby,p)==42 && queued==dolby);
    assert(g_timeout_add(2000,dolby,p)==42 && queued!=dolby && queued_data==p && queued_interval==2000);
    assert(queued(queued_data)==0 && fired==1 && errno==ERANGE);
    const char *uri="luna://com.webos.notification/createToast";
    const char *payload="{\"iconUrl\":\"/etc/palm/audiod/light_toast_icon_dolby.png\"}";
    LSMessageToken token=0;
    assert(!LSCall(0,uri,payload,filter,&token,&token,0));
    assert(token==19 && last_payload==payload && last_context==&token && last_filter==filter && errno==EAGAIN);
    assert(LSCallOneReply(0,uri,payload,filter,&token,&token,0));
    assert(token==20 && last_payload==payload && last_filter==filter);
    assert(LSCallOneReply(0,uri,"{}",0,0,0,0));
    assert(LSCallOneReply(0,"luna://other/test",payload,0,0,0,0));
    assert(calls==4);
}
C
"$cc" -Wall -Wextra -Werror -fPIC -shared "$work/mock.c" -o "$work/libmock.so"
"$cc" -Wall -Wextra -Werror -rdynamic "$work/main.c" -L"$work" -lmock -Wl,-rpath,"$work" -o "$work/main"
"$cc" -std=gnu11 -O2 -Wall -Wextra -Werror -fPIC -fvisibility=hidden -shared \
    "-DLOG_PATH=\"$work/trace.log\"" dtsx-toast-debug.c -o "$work/preload.so" -ldl -pthread
LD_PRELOAD="$work/preload.so" "$work/main"
grep -q 'init callback=found timeout=found LSCall=found LSCallOneReply=found' "$work/trace.log"
[ "$(grep -c 'timer-add interval=' "$work/trace.log")" = 1 ]
[ "$(grep -c 'timer-fire pipeline=_testPipeline' "$work/trace.log")" = 1 ]
grep -q 'timer-added source=42' "$work/trace.log"
grep -q 'timer-return keep=0' "$work/trace.log"
[ "$(grep -c 'toast payload=' "$work/trace.log")" = 2 ]
grep -q 'LSCall toast result=0' "$work/trace.log"
grep -q 'LSCallOneReply toast result=1' "$work/trace.log"
cat "$work/trace.log"
echo 'PASS: timer filtering, original callback ownership/result, LS arguments/results, toast filtering'
