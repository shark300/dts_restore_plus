/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef AUDIO_LABEL_POLLING_H
#define AUDIO_LABEL_POLLING_H
#include <gst/gst.h>
#include "audio-label.h"
/* generation must live inside owner; the worker retains owner until exit. */
void audio_label_poll_start(GstElement *owner, gint *generation, gint serial,
    AudioLabel match, AudioLabel replacement);
#endif
