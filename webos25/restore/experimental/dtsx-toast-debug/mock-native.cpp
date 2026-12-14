/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <string>

struct LSHandle {};
struct LSMessage {};
struct LSError { int error_code; char *message; const char *file; int line;
    const char *func; void *padding; unsigned long magic; };
using Reply = bool (*)(LSHandle *, LSMessage *, void *);
using Source = int (*)(void *);

static Source pending;
static void *pending_data;
static unsigned schedules, calls;
static std::string payload;
static void *last_context;
static LSHandle handle;

extern "C" unsigned g_timeout_add(unsigned interval, Source fn, void *data)
{
    assert(interval == 2000);
    assert(!pending);
    pending = fn;
    pending_data = data;
    return ++schedules;
}
extern "C" bool mock_pending() { return pending != nullptr; }
extern "C" unsigned mock_schedules() { return schedules; }
extern "C" void mock_fire()
{
    assert(pending);
    Source fn = pending;
    void *data = pending_data;
    pending = nullptr;
    pending_data = nullptr;
    assert(fn(data) == 0);
}
extern "C" void LSErrorInit(LSError *e) { memset(e, 0, sizeof *e); }
extern "C" void LSErrorFree(LSError *) {}
extern "C" const char *LSMessageGetPayload(LSMessage *) { return "{\"returnValue\":true}"; }
extern "C" LSHandle *mock_handle() { return &handle; }
extern "C" unsigned mock_calls() { return calls; }
extern "C" const char *mock_payload() { return payload.c_str(); }
extern "C" void *mock_context() { return last_context; }
extern "C" void mock_reset() { calls = 0; payload.clear(); last_context = nullptr; }
extern "C" bool LSCallOneReply(LSHandle *h, const char *uri, const char *json,
                               Reply reply, void *context, unsigned long *token, LSError *)
{
    assert(h == &handle);
    assert(!strcmp(uri, "luna://com.webos.notification/createToast"));
    calls++;
    payload = json;
    last_context = context;
    if (token) *token = 42;
    LSMessage message;
    if (reply) assert(reply(h, &message, context));
    return true;
}
extern "C" bool LSCall(LSHandle *h, const char *uri, const char *json,
                       Reply reply, void *context, unsigned long *token, LSError *e)
{
    return LSCallOneReply(h, uri, json, reply, context, token, e);
}
