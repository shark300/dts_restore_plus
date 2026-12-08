/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef AUDIO_LABEL_LUNA_H
#define AUDIO_LABEL_LUNA_H
#include <gst/gst.h>
#include "audio-label.h"
#define AUDIO_LABEL_POLL_US (300 * G_TIME_SPAN_MILLISECOND)
gboolean audio_label_luna_matches(const gchar *, const gchar *, AudioLabel);
gboolean audio_label_luna_codec(const gchar *, const gchar *, gchar [32]);
gboolean audio_label_luna_call(const gchar *, const gchar *, gchar **);
gboolean audio_label_luna_pipeline_id(gchar [64]);
GstElement *audio_label_find_sink(GstElement *);
gboolean audio_label_luna_resource(GstElement *, gchar [16]);
void audio_label_note(const gchar *);
gboolean audio_label_luna_set_pcm(const gchar *, const gchar *, const gchar *, guint);
#endif
