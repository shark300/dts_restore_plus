/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef DTSX_TOAST_PROBE_H
#define DTSX_TOAST_PROBE_H

#include "dtsx-toast-protocol.h"
#include <gst/gst.h>
#include <libavcodec/avcodec.h>
#include <limits.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

/* Bounded, opt-in probe. Never reuse the playback decoder, packet or muxer.
 * Absence of evidence is not a positive DTS:X classification. */
#define DTSX_PROBE_PACKETS 64
typedef struct DtsxToastProbe {
  AVCodecContext *ctx;
  AVFrame *frame;
  guint packets;
  gboolean detected, attempted;
  int lease;
} DtsxToastProbe;

static void
dtsx_probe_release_decoder (DtsxToastProbe *probe)
{
  avcodec_free_context (&probe->ctx);
  av_frame_free (&probe->frame);
}

static DtsxToastProbe *
dtsx_probe_new (void)
{
  const AVCodec *codec;
  DtsxToastProbe *probe;
  if (access (DTSX_TOAST_SOCKET, W_OK) != 0)
    return NULL;
  codec = avcodec_find_decoder (AV_CODEC_ID_DTS);
  if (!codec)
    return NULL;
  probe = g_try_new0 (DtsxToastProbe, 1);
  if (!probe)
    return NULL;
  probe->lease = -1;
  probe->ctx = avcodec_alloc_context3 (codec);
  probe->frame = av_frame_alloc ();
  if (!probe->ctx || !probe->frame || avcodec_open2 (probe->ctx, codec, NULL) < 0)
    dtsx_probe_release_decoder (probe);
  return probe;
}

static void
dtsx_probe_withdraw (DtsxToastProbe *probe)
{
  if (probe && probe->lease >= 0) {
    close (probe->lease);
    probe->lease = -1;
  }
}

static void
dtsx_probe_free (DtsxToastProbe *probe)
{
  if (!probe)
    return;
  dtsx_probe_withdraw (probe);
  dtsx_probe_release_decoder (probe);
  g_free (probe);
}

static void
dtsx_probe_feed (DtsxToastProbe *probe, const guint8 *data, gsize size)
{
  AVPacket *packet;
  if (!probe || !probe->ctx)
    return;
  probe->packets++;
  packet = av_packet_alloc ();
  if (packet && size <= INT_MAX && av_new_packet (packet, (int) size) >= 0) {
    /* av_new_packet provides FFmpeg's required zeroed input padding. */
    memcpy (packet->data, data, size);
    if (avcodec_send_packet (probe->ctx, packet) == 0
        && avcodec_receive_frame (probe->ctx, probe->frame) == 0) {
      probe->detected = probe->ctx->profile == FF_PROFILE_DTS_HD_MA_X
          || probe->ctx->profile == FF_PROFILE_DTS_HD_MA_X_IMAX;
      av_frame_unref (probe->frame);
    }
  }
  av_packet_free (&packet);
  if (probe->detected || probe->packets >= DTSX_PROBE_PACKETS)
    dtsx_probe_release_decoder (probe);
}

/* A nonblocking one-shot lease. Its EOF invalidates pending presentation on
 * EOS, track replacement, fallback or process death. */
static gboolean
dtsx_probe_publish (DtsxToastProbe *probe)
{
  static const gchar prefix[] = DTSX_TOAST_PIPELINE_PREFIX;
  gchar *args = NULL, id[DTSX_TOAST_ID_SIZE] = {0};
  gsize length = 0;
  struct sockaddr_un addr = { .sun_family = AF_UNIX, .sun_path = DTSX_TOAST_SOCKET };
  int fd;

  if (!probe || !probe->detected || probe->attempted)
    return FALSE;
  probe->attempted = TRUE;
  if (!g_file_get_contents ("/proc/self/cmdline", &args, &length, NULL))
    return FALSE;
  for (gchar *arg = args; arg < args + length; arg += strlen (arg) + 1)
    if (g_str_has_prefix (arg, prefix)
        && strlen (arg + sizeof prefix - 1) < sizeof id)
      g_strlcpy (id, arg + sizeof prefix - 1, sizeof id);
  g_free (args);
  if (!id[0] || id[strspn (id, DTSX_TOAST_ID_CHARS)])
    return FALSE;
  fd = socket (AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  if (fd < 0)
    return FALSE;
  if (connect (fd, (struct sockaddr *) &addr, sizeof addr) < 0
      || send (fd, id, strlen (id), MSG_NOSIGNAL) != (ssize_t) strlen (id)) {
    close (fd);
    return FALSE;
  }
  probe->lease = fd;
  return TRUE;
}
#endif
