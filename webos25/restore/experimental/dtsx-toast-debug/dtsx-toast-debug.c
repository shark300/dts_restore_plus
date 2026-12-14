#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* Stable C ABI subset; no private C++ layout or hard-coded addresses. */
typedef int (*GSourceFunc)(void *);
typedef struct LSHandle LSHandle;
typedef struct LSMessage LSMessage;
typedef struct LSError LSError;
typedef unsigned long LSMessageToken;
typedef bool (*LSFilterFunc)(LSHandle *, LSMessage *, void *);
typedef bool (*CallFn)(LSHandle *, const char *, const char *, LSFilterFunc,
                       void *, LSMessageToken *, LSError *);

#ifndef LOG_PATH
#define LOG_PATH "/tmp/dtsx-toast-debug.log"
#endif
#define DOLBY_CALLBACK "_ZN12DolbyManager24_dolbyPopupTimerCallBackEPv"
#define EXPORT __attribute__((visibility("default")))
static pthread_once_t once = PTHREAD_ONCE_INIT;
static unsigned (*real_timeout)(unsigned, GSourceFunc, void *);
static CallFn real_call, real_one;
static GSourceFunc dolby_callback;

static void log_line(const char *format, ...)
{
    int saved_errno = errno;
    char buf[4096];
    struct timespec now = {0};
    struct stat st;
    va_list ap;
    clock_gettime(CLOCK_MONOTONIC, &now);
    int prefix = snprintf(buf, sizeof buf, "%ld.%03ld pid=%ld ",
                          (long)now.tv_sec, now.tv_nsec / 1000000,
                          (long)getpid());
    if (prefix < 0 || (size_t)prefix >= sizeof buf - 2) goto done;
    va_start(ap, format);
    int n = vsnprintf(buf + prefix, sizeof buf - prefix - 1, format, ap);
    va_end(ap);
    if (n < 0) goto done;
    size_t len = (size_t)prefix + (size_t)n;
    if (len > sizeof buf - 2) len = sizeof buf - 2;
    buf[len++] = '\n';
    int fd = open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC |
                            O_NOFOLLOW | O_NONBLOCK, 0600);
    if (fd >= 0) {
        if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) &&
            st.st_uid == geteuid() && st.st_nlink == 1 &&
            !(st.st_mode & 0077) && st.st_size < 1024 * 1024) {
            ssize_t written;
            do {
                written = write(fd, buf, len);
            } while (written < 0 && errno == EINTR);
            /* Best-effort logging: do not retry partial writes or other errors. */
        }
        close(fd);
    }
done:
    errno = saved_errno;
}

static void resolve(void)
{
    real_timeout = (void *)dlsym(RTLD_NEXT, "g_timeout_add");
    real_call = (CallFn)dlsym(RTLD_NEXT, "LSCall");
    real_one = (CallFn)dlsym(RTLD_NEXT, "LSCallOneReply");
    dolby_callback = (GSourceFunc)dlsym(RTLD_DEFAULT, DOLBY_CALLBACK);
    log_line("init callback=%s timeout=%s LSCall=%s LSCallOneReply=%s",
             dolby_callback ? "found" : "missing", real_timeout ? "found" : "missing",
             real_call ? "found" : "missing", real_one ? "found" : "missing");
}

static int timer_wrapper(void *data)
{
    /* Native audiod passes a g_strdup'd pipeline ID. It owns/frees data.
       Do not read data after the original callback has run. */
    int saved_errno = errno;
    log_line("timer-fire pipeline=%.128s data=%p", data ? (const char *)data : "(null)", data);
    errno = saved_errno;
    int keep = dolby_callback(data);
    log_line("timer-return keep=%d", keep);
    return keep;
}

EXPORT unsigned g_timeout_add(unsigned interval, GSourceFunc fn, void *data)
{
    int saved_errno = errno;
    pthread_once(&once, resolve);
    errno = saved_errno;
    if (!real_timeout) return 0;
    /* Exact callback identity, not merely a 2000 ms interval. */
    if (!dolby_callback || fn != dolby_callback || interval != 2000)
        return real_timeout(interval, fn, data);
    log_line("timer-add interval=%u pipeline=%.128s data=%p", interval,
             data ? (const char *)data : "(null)", data);
    unsigned id = real_timeout(interval, timer_wrapper, data);
    log_line("timer-added source=%u", id);
    return id;
}

static bool call_logged(const char *method, CallFn fn, LSHandle *handle,
                        const char *uri, const char *payload, LSFilterFunc cb,
                        void *ctx, LSMessageToken *token, LSError *err)
{
    if (!fn) return false;
    bool trace = dolby_callback && uri && payload &&
        strcmp(uri, "luna://com.webos.notification/createToast") == 0 &&
        strstr(payload, "light_toast_icon_dolby.png");
    if (trace) log_line("%s toast payload=%.3500s", method, payload);
    bool result = fn(handle, uri, payload, cb, ctx, token, err);
    if (trace) log_line("%s toast result=%d", method, result);
    return result;
}

EXPORT bool LSCall(LSHandle *h, const char *uri, const char *payload,
                   LSFilterFunc cb, void *ctx, LSMessageToken *token, LSError *err)
{
    int saved_errno = errno;
    pthread_once(&once, resolve);
    errno = saved_errno;
    return call_logged("LSCall", real_call, h, uri, payload, cb, ctx, token, err);
}

EXPORT bool LSCallOneReply(LSHandle *h, const char *uri, const char *payload,
                           LSFilterFunc cb, void *ctx, LSMessageToken *token, LSError *err)
{
    int saved_errno = errno;
    pthread_once(&once, resolve);
    errno = saved_errno;
    return call_logged("LSCallOneReply", real_one, h, uri, payload, cb, ctx, token, err);
}
