/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef LGROUTE_MAT_FORMAT_H
#define LGROUTE_MAT_FORMAT_H
#include <string.h>

/* C4 diagnostic only. One attempt per arm, no adoption of an existing MAT word. */
typedef struct {
  int attempted;
  int owned;
} LgMatFormat;

static const long lgmat_old[5] = { 2, 1, 0, 0, 0 };
static const long lgmat_target[5] = { 2, 7, 0, 0, 0 };

/* 0 success, -1 failure. The caller serializes access and checks the lease. */
static inline int lgmat_apply (LgMatFormat *s, int (*get) (long *),
    int (*set) (const long *))
{
  long out[5];
  if (s->attempted)
    return -1;
  s->attempted = 1;
  if (get (out) || memcmp (out, lgmat_old, sizeof out))
    return -1;
  /* A failed ioctl can still have side effects; conditionally roll back. */
  s->owned = 1;
  if (set (lgmat_target))
    return -1;
  return get (out) || memcmp (out, lgmat_target, sizeof out) ? -1 : 0;
}

static inline int lgmat_check (const LgMatFormat *s, int (*get) (long *))
{
  long out[5];
  return s->owned && !get (out) && !memcmp (out, lgmat_target, sizeof out) ? 0 : -1;
}

/* 0 restored/already old, 1 external change (left alone), -1 unreadable/failure. */
static inline int lgmat_restore (LgMatFormat *s, int (*get) (long *),
    int (*set) (const long *))
{
  long out[5];
  if (!s->owned)
    return 0;
  s->owned = 0;
  if (get (out))
    return -1;
  if (!memcmp (out, lgmat_old, sizeof out))
    return 0;
  if (memcmp (out, lgmat_target, sizeof out))
    return 1;
  if (set (lgmat_old) || get (out) || memcmp (out, lgmat_old, sizeof out))
    return -1;
  return 0;
}
#endif
