/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef AUDIO_LABEL_NATIVE_H
#define AUDIO_LABEL_NATIVE_H
#include <gst/gst.h>
#include "audio-label.h"
#define AUDIO_LABEL_MESSAGE "audio-label-update"
/* Private decoder-to-switch contract. Both plugins must be updated together. */
static inline GstMessage *
audio_label_message(GstObject *source, AudioLabel label)
{
    return gst_message_new_element(source, gst_structure_new(AUDIO_LABEL_MESSAGE,
        "codec", G_TYPE_INT, (gint)label.codec, "immersive", G_TYPE_INT,
        (gint)label.atmos, NULL));
}
gboolean audio_label_read_message(GstMessage *message, AudioLabel *label);
gboolean audio_label_post_native(GstElement *sender, GstObject *source,
    const gchar *stream_id, AudioLabel label);
#endif
