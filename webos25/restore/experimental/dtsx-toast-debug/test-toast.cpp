/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../../src/dtsx-toast-protocol.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

struct LSHandle;
struct LSMessage;
struct LSError;
using Source = int (*)(void *);
using Reply = bool (*)(LSHandle *, LSMessage *, void *);
extern "C" unsigned g_timeout_add(unsigned, Source, void *);
extern "C" int g_main_context_iteration(void *, int);
extern "C" bool LSCallOneReply(LSHandle *, const char *, const char *, Reply,
                               void *, unsigned long *, LSError *);
extern "C" bool mock_pending();
extern "C" unsigned mock_schedules();
extern "C" void mock_fire();
extern "C" LSHandle *mock_handle();
extern "C" unsigned mock_calls();
extern "C" const char *mock_payload();
extern "C" void *mock_context();
extern "C" void mock_reset();

static const char id[] = "_testPipeline";
static const char uri[] = "luna://com.webos.notification/createToast";
static const char stock_dv[] =
    "{\"iconUrl\":\"/etc/palm/audiod/light_toast_icon_dolby.png\","
    "\"message\":\"Dolby Vision\",\"type\":\"light\",\"opacity\":0.7}";
static const char stock_atmos[] =
    "{\"iconUrl\":\"/etc/palm/audiod/light_toast_icon_dolby.png\","
    "\"message\":\"Dolby Atmos\",\"type\":\"light\",\"opacity\":0.7}";
static int status = 4, native_calls;
static bool emit_native, ready = true;
static std::string selected = id;
static int native_context;
static bool reply(LSHandle *, LSMessage *, void *ctx) { return ctx == &native_context; }

class DolbyManager {
public:
    static DolbyManager *getDolbyManagerInstance();
    static int _dolbyPopupTimerCallBack(void *);
    void startDolbyAtmosVisionPopupTimer(const std::string &);
    int getDolbyPopupStatus(const std::string &);
    bool getNotificationServerStatus() const;
    std::string getDolbyActivePipelineId();
    std::string getToastPopupMessage(const std::string &);
};
DolbyManager *DolbyManager::getDolbyManagerInstance()
{
    static DolbyManager manager;
    return &manager;
}
LSHandle *GetPalmService() { return mock_handle(); }
int DolbyManager::_dolbyPopupTimerCallBack(void *p)
{
    native_calls++;
    if (emit_native) {
        unsigned long token = 0;
        assert(LSCallOneReply(mock_handle(), uri, status == 3 ? stock_dv : stock_atmos,
                              reply, &native_context, &token, nullptr));
        assert(token == 42);
    }
    free(p);
    return 0;
}
void DolbyManager::startDolbyAtmosVisionPopupTimer(const std::string &id)
{
    if (!mock_pending()) g_timeout_add(2000, _dolbyPopupTimerCallBack, strdup(id.c_str()));
}
int DolbyManager::getDolbyPopupStatus(const std::string &) { return status; }
bool DolbyManager::getNotificationServerStatus() const { return ready; }
std::string DolbyManager::getDolbyActivePipelineId() { return selected; }
std::string DolbyManager::getToastPopupMessage(const std::string &text)
{
    if (text == "Dolby Vision<br>Dolby Atmos via sound bar")
        return "Dolby Vision<br>Dolby Atmos<br><font size=\"1\">hangeszközön keresztül</font>";
    return text;
}

static void watcher(const char *output)
{
    FILE *f = fopen(DTSX_TOAST_DIRECTORY "/sound-output", "w");
    assert(f);
    fprintf(f, "%ld %s passThrough\n", static_cast<long>(getpid()), output);
    fclose(f);
}

static void pump()
{
    for (int i = 0; i < 30; i++) {
        while (g_main_context_iteration(nullptr, 0)) {}
        usleep(1000);
    }
}

static int claim(const char *pipeline = id)
{
    int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    assert(fd >= 0);
    struct sockaddr_un addr = {};
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path, DTSX_TOAST_SOCKET, sizeof DTSX_TOAST_SOCKET);
    assert(connect(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof addr) == 0);
    assert(send(fd, pipeline, strlen(pipeline), MSG_NOSIGNAL) == static_cast<ssize_t>(strlen(pipeline)));
    pump();
    return fd;
}

static void release(int fd)
{
    close(fd);
    pump();
    mock_reset();
    emit_native = false;
    status = 4;
    ready = true;
    watcher("external_arc");
    selected = id;
}

static void expect_message(const char *fragment)
{
    assert(mock_calls() == 1);
    assert(strstr(mock_payload(), fragment));
    assert(strstr(mock_payload(), "hangeszközön keresztül"));
}

int main()
{
    watcher("external_arc");
    auto *m = DolbyManager::getDolbyManagerInstance();
    m->startDolbyAtmosVisionPopupTimer("");
    mock_fire();
    assert(native_calls == 1 && !mock_calls());
    if (!getenv("DTSX_TOAST_ENABLE")) {
        assert(access(DTSX_TOAST_SOCKET, F_OK) != 0);
        puts("PASS: opt-out preserves stock timer");
        return 0;
    }
    assert(access(DTSX_TOAST_SOCKET, F_OK) == 0);

    int fd = claim();
    assert(mock_pending());
    mock_fire();
    expect_message("DTS:X<br>");
    assert(strstr(mock_payload(), "/dts.png"));
    m->startDolbyAtmosVisionPopupTimer(id);
    mock_fire();
    assert(mock_calls() == 1);
    release(fd);

    status = 3;
    emit_native = true;
    fd = claim();
    mock_fire();
    expect_message("Dolby Vision<br>DTS:X<br>");
    assert(strstr(mock_payload(), "/dolby-dts.png"));
    assert(mock_context() == &native_context);
    release(fd);

    status = 3;
    fd = claim();
    mock_fire();
    expect_message("Dolby Vision<br>DTS:X<br>");
    release(fd);

    for (int atmos : {1, 2}) {
        status = atmos;
        emit_native = true;
        fd = claim();
        mock_fire();
        assert(mock_calls() == 1 && !strcmp(mock_payload(), stock_atmos));
        release(fd);
    }

    fd = claim();
    assert(mock_pending());
    close(fd);
    mock_fire();
    assert(!mock_calls());
    pump();

    fd = claim();
    watcher("tv_speaker");
    mock_fire();
    assert(!mock_calls());
    release(fd);

    ready = false;
    fd = claim();
    mock_fire();
    assert(!mock_calls());
    release(fd);

    unsigned before = mock_schedules();
    fd = claim("_wrongPipeline");
    assert(mock_schedules() == before && !mock_pending());
    release(fd);

    selected = "_anotherPipeline";
    fd = claim();
    assert(!mock_pending());
    release(fd);

    auto unrelated = +[](void *p) -> int { assert(p == &native_context); return 0; };
    int old_native = native_calls;
    g_timeout_add(2000, unrelated, &native_context);
    mock_fire();
    assert(native_calls == old_native);
    puts("PASS: standalone, DV merge, native Atmos, one-shot, EOF, receiver, notification availability, pipeline and callback filtering");
}
