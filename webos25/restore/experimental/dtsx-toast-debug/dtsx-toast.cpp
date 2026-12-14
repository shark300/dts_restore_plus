/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../../src/dtsx-toast-protocol.h"
#include <dlfcn.h>
#include <link.h>
#include <pthread.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdarg>
#include <string>
#include <fcntl.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#define EXPORT extern "C" __attribute__((visibility("default")))
#define STRING_ABI "ERKNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEEE"
#define MANAGER "_ZN12DolbyManager"
#define DOLBY_ICON "/etc/palm/audiod/light_toast_icon_dolby.png"
#ifndef DTSX_TOAST_ICON_DIRECTORY
#define DTSX_TOAST_ICON_DIRECTORY "/run/dtsx-toast-icons"
#endif
#define DTS_ICON DTSX_TOAST_ICON_DIRECTORY "/dts.png"
#define COMBINED_ICON DTSX_TOAST_ICON_DIRECTORY "/dolby-dts.png"
#define TOAST_URI "luna://com.webos.notification/createToast"
#ifndef DTSX_TOAST_WATCHER
#define DTSX_TOAST_WATCHER "/run/dts25/sound-output"
#endif

/* LS2's public C ABI; on the verified ARM target LSError is 28 bytes.
 * No LG private object layouts, writes or absolute code addresses. */
struct LSHandle;
struct LSMessage;
struct LSError {
    int error_code;
    char *message;
    const char *file;
    int line;
    const char *func;
    void *padding;
    unsigned long magic;
};
using LSMessageToken = unsigned long;
using Reply = bool (*)(LSHandle *, LSMessage *, void *);
using Call = bool (*)(LSHandle *, const char *, const char *, Reply,
                      void *, LSMessageToken *, LSError *);
using Source = int (*)(void *);
using FdSource = int (*)(int, unsigned, void *);
static unsigned (*real_timeout)(unsigned, Source, void *);
static unsigned (*fd_add)(int, unsigned, FdSource, void *);
static int (*source_remove)(unsigned);
static Source native_callback;
static Call real_call, real_one;
static void *(*manager_instance)();
static void (*start_timer)(void *, const std::string &);
static int (*popup_status)(void *, const std::string &);
static bool (*notification_ready)(void *);
static std::string (*active_pipeline)(void *);
static std::string (*format_message)(void *, const std::string &);
static LSHandle *(*palm_service)();
static void (*error_init)(LSError *);
static void (*error_free)(LSError *);
static const char *(*reply_payload)(LSMessage *);
static bool enabled;
static pthread_once_t symbols_once = PTHREAD_ONCE_INIT;
static pthread_once_t listener_once = PTHREAD_ONCE_INIT;

/* GIOCondition values from GLib. All connection state lives on the default
 * main context, as does the native Dolby popup callback. */
enum { IO_IN = 1, IO_ERR = 8, IO_HUP = 16, IO_NVAL = 32 };
struct Lease {
    bool used, ready, attempted;
    int fd;
    unsigned source;
    pid_t pid;
    char pipeline[DTSX_TOAST_ID_SIZE];
};
static Lease leases[4];
static Lease *active;
struct Popup {
    Lease *lease;
    std::string message, vision, icon;
    bool combined, native_seen;
};
static thread_local Popup *current_popup;

static void log_line(const char *format, ...)
{
    int saved = errno;
    char line[1024];
    va_list ap;
    va_start(ap, format);
    int n = vsnprintf(line, sizeof line - 1, format, ap);
    va_end(ap);
    if (n >= 0) {
        size_t len = static_cast<size_t>(n);
        if (len > sizeof line - 2) len = sizeof line - 2;
        line[len++] = '\n';
        int fd = open(DTSX_TOAST_DIRECTORY "/trace.log",
                      O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600);
        if (fd >= 0) {
            struct stat st;
            if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) &&
                st.st_uid == geteuid() && st.st_nlink == 1 &&
                !(st.st_mode & 0077) && st.st_size < 1024 * 1024) {
                ssize_t written = write(fd, line, len);
                (void)written;
            }
            close(fd);
        }
    }
    errno = saved;
}

#ifndef DTSX_TOAST_TEST
static int check_main_build(struct dl_phdr_info *info, size_t, void *result)
{
    static const unsigned char expected[] = {
        0xa5,0x40,0x1b,0x0a,0xe2,0xda,0xb6,0x27,0x30,0xe5,
        0x88,0x46,0x60,0x74,0x56,0x4f,0x80,0x7e,0x22,0x39
    };
    if (info->dlpi_name && info->dlpi_name[0])
        return 0;
    for (unsigned i = 0; i < info->dlpi_phnum; ++i) {
        const auto &ph = info->dlpi_phdr[i];
        if (ph.p_type != PT_NOTE) continue;
        auto *p = reinterpret_cast<const unsigned char *>(info->dlpi_addr + ph.p_vaddr);
        size_t remaining = ph.p_filesz;
        while (remaining >= sizeof(ElfW(Nhdr))) {
            ElfW(Nhdr) note;
            memcpy(&note, p, sizeof note);
            p += sizeof note;
            remaining -= sizeof note;
            size_t namesz = note.n_namesz, descsz = note.n_descsz;
            if (namesz > remaining || descsz > remaining) break;
            size_t namepad = (namesz + 3u) & ~size_t(3);
            size_t descpad = (descsz + 3u) & ~size_t(3);
            if (namepad > remaining || descpad > remaining - namepad) break;
            if (note.n_type == NT_GNU_BUILD_ID && namesz == 4 &&
                descsz == sizeof expected && !memcmp(p, "GNU", 4) &&
                !memcmp(p + namepad, expected, sizeof expected))
                *static_cast<bool *>(result) = true;
            p += namepad + descpad;
            remaining -= namepad + descpad;
        }
    }
    return 1;
}
#endif

static void resolve()
{
    real_timeout = reinterpret_cast<decltype(real_timeout)>(dlsym(RTLD_NEXT, "g_timeout_add"));
    real_call = reinterpret_cast<Call>(dlsym(RTLD_NEXT, "LSCall"));
    real_one = reinterpret_cast<Call>(dlsym(RTLD_NEXT, "LSCallOneReply"));
    bool build_ok = false;
#ifdef DTSX_TOAST_TEST
    build_ok = true;
#else
    static_assert(sizeof(void *) == 4 && sizeof(std::string) == 24,
                  "C4 ARM32 new libstdc++ string ABI required");
    static_assert(sizeof(LSError) == 28, "unexpected LS2 ABI");
    dl_iterate_phdr(check_main_build, &build_ok);
#endif
    const char *opt_in = getenv("DTSX_TOAST_ENABLE");
    if (!build_ok || !opt_in || strcmp(opt_in, "1"))
        return;
#define RESOLVE(var, symbol) var = reinterpret_cast<decltype(var)>(dlsym(RTLD_DEFAULT, symbol))
    RESOLVE(fd_add, "g_unix_fd_add");
    RESOLVE(source_remove, "g_source_remove");
    RESOLVE(native_callback, MANAGER "24_dolbyPopupTimerCallBackEPv");
    RESOLVE(manager_instance, MANAGER "23getDolbyManagerInstanceEv");
    RESOLVE(start_timer, MANAGER "31startDolbyAtmosVisionPopupTimer" STRING_ABI);
    RESOLVE(popup_status, MANAGER "19getDolbyPopupStatus" STRING_ABI);
    RESOLVE(notification_ready, "_ZNK12DolbyManager27getNotificationServerStatusEv");
    RESOLVE(active_pipeline, MANAGER "24getDolbyActivePipelineIdB5cxx11Ev");
    RESOLVE(format_message, MANAGER "20getToastPopupMessage" STRING_ABI);
    RESOLVE(palm_service, "_Z14GetPalmServicev");
    RESOLVE(error_init, "LSErrorInit");
    RESOLVE(error_free, "LSErrorFree");
    RESOLVE(reply_payload, "LSMessageGetPayload");
#undef RESOLVE
    enabled = real_timeout && real_call && real_one && fd_add && source_remove &&
        native_callback && manager_instance && start_timer && popup_status &&
        notification_ready && active_pipeline && format_message && palm_service &&
        error_init && error_free && reply_payload;
    log_line("native popup bridge %s", enabled ? "enabled" : "missing ABI symbol");
}

static bool pipeline_matches(pid_t pid, const char *pipeline)
{
    char path[64], args[4096];
    snprintf(path, sizeof path, "/proc/%ld/cmdline", static_cast<long>(pid));
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    size_t n = fread(args, 1, sizeof args, f);
    fclose(f);
    if (!n || n == sizeof args || args[n-1] != 0) return false;
    const char prefix[] = DTSX_TOAST_PIPELINE_PREFIX;
    for (size_t i = 0; i < n; i += strlen(args + i) + 1) {
        if (!strncmp(args + i, prefix, sizeof prefix - 1) &&
            !strcmp(args + i + sizeof prefix - 1, pipeline))
            return true;
    }
    return false;
}

static bool lease_live(const Lease *l)
{
    if (!l || !l->used || !l->ready) return false;
    char byte;
    ssize_t n = recv(l->fd, &byte, 1, MSG_PEEK | MSG_DONTWAIT);
    return n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK);
}

static bool receiver_selected()
{
    FILE *f = fopen(DTSX_TOAST_WATCHER, "r");
    if (!f) return false;
    long pid = 0;
    char output[64], mode[64];
    int n = fscanf(f, "%ld %63s %63s", &pid, output, mode);
    fclose(f);
    return n == 3 && pid > 0 && !strcmp(output, "external_arc") &&
        !strcmp(mode, "passThrough") && kill(static_cast<pid_t>(pid), 0) == 0;
}

static void drop(Lease *l, bool remove_source)
{
    if (active == l) active = nullptr;
    if (remove_source && l->source) source_remove(l->source);
    close(l->fd);
    *l = Lease{};
}

static int client_event(int fd, unsigned condition, void *arg)
{
    Lease *l = static_cast<Lease *>(arg);
    if (condition & (IO_HUP | IO_ERR | IO_NVAL)) {
        drop(l, false);
        return 0;
    }
    char id[DTSX_TOAST_ID_SIZE] = {};
    ssize_t n = recv(fd, id, sizeof id - 1, MSG_DONTWAIT | MSG_TRUNC);
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return 1;
    if (l->ready || n <= 0 || n >= static_cast<ssize_t>(sizeof id) ||
        strlen(id) != static_cast<size_t>(n) || id[strspn(id, DTSX_TOAST_ID_CHARS)] ||
        !pipeline_matches(l->pid, id)) {
        drop(l, false);
        return 0;
    }
    try {
        void *manager = manager_instance();
        if (!manager || !receiver_selected()) {
            drop(l, false);
            return 0;
        }
        std::string selected = active_pipeline(manager);
        if (!selected.empty() && selected != id) {
            drop(l, false);
            return 0;
        }
        if (active && active != l) drop(active, true);
        memcpy(l->pipeline, id, static_cast<size_t>(n) + 1);
        l->ready = true;
        active = l;
        log_line("DTS:X lease pipeline=%s; requesting native timer", id);
        start_timer(manager, std::string(id));
        return 1;
    } catch (...) {
        drop(l, false);
        return 0;
    }
}

static int accept_event(int fd, unsigned condition, void *)
{
    if (condition & (IO_ERR | IO_HUP | IO_NVAL)) {
        close(fd);
        return 0;
    }
    for (unsigned i = 0; i < 4; ++i) {
        int client = accept4(fd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (client < 0) break;
        struct ucred peer = {};
        socklen_t len = sizeof peer;
        Lease *slot = nullptr;
        for (auto &l : leases) if (!l.used) { slot = &l; break; }
        if (!slot || getsockopt(client, SOL_SOCKET, SO_PEERCRED, &peer, &len) ||
            len != sizeof peer || peer.uid != geteuid() || peer.pid <= 0) {
            close(client);
            continue;
        }
        slot->used = true;
        slot->fd = client;
        slot->pid = peer.pid;
        slot->source = fd_add(client, IO_IN | IO_ERR | IO_HUP | IO_NVAL, client_event, slot);
        if (!slot->source) drop(slot, false);
    }
    return 1;
}

static void start_listener()
{
    struct stat st;
    if (lstat(DTSX_TOAST_DIRECTORY, &st) || !S_ISDIR(st.st_mode) ||
        st.st_uid != geteuid() || (st.st_mode & 0077)) return;
    int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return;
    struct sockaddr_un addr = {};
    addr.sun_family = AF_UNIX;
    static_assert(sizeof DTSX_TOAST_SOCKET <= sizeof addr.sun_path, "socket path too long");
    memcpy(addr.sun_path, DTSX_TOAST_SOCKET, sizeof DTSX_TOAST_SOCKET);
    /* Never unlink an existing path: deployment owns stale socket cleanup. */
    if (bind(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof addr)) {
        close(fd);
        log_line("DTS:X socket bind refused");
        return;
    }
    if (chmod(DTSX_TOAST_SOCKET, 0600) || listen(fd, 4) ||
        !fd_add(fd, IO_IN | IO_ERR | IO_HUP | IO_NVAL, accept_event, nullptr)) {
        close(fd);
        unlink(DTSX_TOAST_SOCKET);
        return;
    }
    log_line("DTS:X presentation socket ready");
}

static std::string json_quote(const std::string &s)
{
    std::string out = "\"";
    const char hex[] = "0123456789abcdef";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { out += '\\'; out += static_cast<char>(c); }
        else if (c < 32) {
            out += "\\u00";
            out += hex[c >> 4];
            out += hex[c & 15];
        } else out += static_cast<char>(c);
    }
    return out + '"';
}

/* Firmware-specific enum verified in getDolbyPopupStatus: 1 Atmos,
 * 2 DV+Atmos, 3 DV, 0/4 no Dolby popup. Never modify an Atmos popup. */
static bool prepare_popup(Popup &p, const char *pipeline)
{
    if (!active || active->attempted || strcmp(active->pipeline, pipeline) ||
        !lease_live(active) || !receiver_selected() ||
        !pipeline_matches(active->pid, pipeline))
        return false;
    void *manager = manager_instance();
    if (!manager || !notification_ready(manager)) return false;
    std::string selected = active_pipeline(manager);
    if (!selected.empty() && selected != pipeline) return false;
    int status = popup_status(manager, std::string(pipeline));
    if (status != 0 && status != 3 && status != 4) return false;
    p.combined = status == 3;
    p.icon = p.combined ? COMBINED_ICON : DTS_ICON;
    if (access(p.icon.c_str(), R_OK)) {
        log_line("DTS:X icon missing: %s", p.icon.c_str());
        return false;
    }
    /* The stock *formatter* (not an audio state setter) provides the native
     * localized external-device suffix. No Atmos label is published. */
    std::string sample = format_message(manager, "Dolby Atmos via sound bar");
    auto suffix = sample.find("<br><font");
    if (suffix == std::string::npos || sample.size() > 1024) {
        log_line("DTS:X native device suffix unavailable");
        return false;
    }
    if (p.combined) {
        p.vision = format_message(manager, "Dolby Vision");
        if (p.vision.empty() || p.vision.size() > 256) return false;
    }
    p.message = (p.combined ? p.vision + "<br>" : std::string()) +
        "DTS:X" + sample.substr(suffix);
    p.lease = active;
    return true;
}

static bool replace_field(std::string &json, const char *key,
                          const std::string &old_value, const std::string &new_value)
{
    std::string prefix = json_quote(key) + ":";
    std::string old_field = prefix + json_quote(old_value);
    auto at = json.find(old_field);
    if (at == std::string::npos || json.find(prefix) != at ||
        json.find(prefix, at + old_field.size()) != std::string::npos)
        return false;
    auto end = at + old_field.size();
    if (end >= json.size() || (json[end] != ',' && json[end] != '}')) return false;
    json.replace(at, old_field.size(), prefix + json_quote(new_value));
    return true;
}

static bool call_popup(Call fn, LSHandle *h, const char *uri, const char *payload,
                       Reply cb, void *ctx, LSMessageToken *token, LSError *error)
{
    if (!fn) return false;
    Popup *p = current_popup;
    if (p && uri && payload && !strcmp(uri, TOAST_URI) && strstr(payload, DOLBY_ICON)) {
        p->native_seen = true;
        /* Only the current native callback's exact DV-only toast. Keep all
         * native callback/context/token/error arguments and all other fields. */
        if (p->combined && lease_live(p->lease) && receiver_selected()) {
            try {
                std::string replacement(payload);
                if (replace_field(replacement, "message", p->vision, p->message) &&
                    replace_field(replacement, "iconUrl", DOLBY_ICON, p->icon)) {
                    p->lease->attempted = true;
                    bool ok = fn(h, uri, replacement.c_str(), cb, ctx, token, error);
                    log_line("DTS:X merged native toast accepted=%d", ok);
                    return ok;
                }
            } catch (...) { /* Fall back to the untouched native notification. */ }
        }
    }
    return fn(h, uri, payload, cb, ctx, token, error);
}

static bool toast_reply(LSHandle *, LSMessage *msg, void *)
{
    const char *payload = msg ? reply_payload(msg) : nullptr;
    log_line("DTS:X notification reply=%.800s", payload ? payload : "(none)");
    return true;
}

static void standalone(Popup &p)
{
    if (!lease_live(p.lease) || !receiver_selected()) return;
    LSHandle *h = palm_service();
    if (!h) return;
    std::string payload = "{\"iconUrl\":" + json_quote(p.icon) +
        ",\"message\":" + json_quote(p.message) + ",\"type\":\"light\",\"opacity\":0.7}";
    LSError error;
    LSMessageToken token = 0;
    error_init(&error);
    p.lease->attempted = true;
    bool ok = real_one(h, TOAST_URI, payload.c_str(), toast_reply, nullptr, &token, &error);
    log_line("DTS:X standalone toast accepted=%d", ok);
    error_free(&error);
}

static int timer_wrapper(void *data)
{
    Popup p{};
    bool present = false;
    /* The original callback owns and frees its pipeline string. */
    try {
        if (data) present = prepare_popup(p, static_cast<const char *>(data));
    } catch (...) {}
    Popup *previous = current_popup;
    current_popup = present ? &p : nullptr;
    int keep = native_callback(data);
    current_popup = previous;
    /* DTS-only has no stock toast to rewrite. If a native toast was seen
     * but not safely replaceable, do not emit a second competing toast. */
    if (present && !p.native_seen) {
        try { standalone(p); } catch (...) {}
    }
    return keep;
}

EXPORT unsigned g_timeout_add(unsigned interval, Source fn, void *data)
{
    int saved = errno;
    pthread_once(&symbols_once, resolve);
    if (enabled && interval == 2000 && fn == native_callback) {
        pthread_once(&listener_once, start_listener);
        errno = saved;
        return real_timeout(interval, timer_wrapper, data);
    }
    errno = saved;
    return real_timeout ? real_timeout(interval, fn, data) : 0;
}

EXPORT bool LSCall(LSHandle *h, const char *uri, const char *payload, Reply cb,
                   void *ctx, LSMessageToken *token, LSError *error)
{
    int saved = errno;
    pthread_once(&symbols_once, resolve);
    errno = saved;
    return call_popup(real_call, h, uri, payload, cb, ctx, token, error);
}

EXPORT bool LSCallOneReply(LSHandle *h, const char *uri, const char *payload, Reply cb,
                           void *ctx, LSMessageToken *token, LSError *error)
{
    int saved = errno;
    pthread_once(&symbols_once, resolve);
    errno = saved;
    return call_popup(real_one, h, uri, payload, cb, ctx, token, error);
}
