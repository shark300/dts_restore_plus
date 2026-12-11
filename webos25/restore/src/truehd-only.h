/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef TRUEHD_ONLY_H
#define TRUEHD_ONLY_H

#include <glib.h>

/* A boot-time profile, shared by the registry scan and the media process.
 * Change only with a fresh registry scan and media process restart. */
#ifndef TRUEHD_ONLY_MARKER
#define TRUEHD_ONLY_MARKER "/var/lib/webosbrew/dts25/truehd-only"
#endif

static inline gboolean
truehd_only_enabled (void)
{
  return g_file_test (TRUEHD_ONLY_MARKER, G_FILE_TEST_IS_REGULAR);
}

#endif
