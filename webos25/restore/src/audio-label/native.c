/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include "native.h"
gboolean
audio_label_read_message(GstMessage *message, AudioLabel *label)
{
    gint codec, immersive;
    const GstStructure *s = gst_message_get_structure(message);
    if (!gst_message_has_name(message, AUDIO_LABEL_MESSAGE) ||
        !gst_structure_get_int(s, "codec", &codec) ||
        !gst_structure_get_int(s, "immersive", &immersive))
        return FALSE;
    if (codec != AUDIO_CODEC_UNKNOWN && !audio_codec_to_string((AudioCodec)codec))
        return FALSE;
    if (!audio_label_native_immersive((AtmosState)immersive))
        return FALSE;
    *label = (AudioLabel){(AudioCodec)codec, (AtmosState)immersive};
    return TRUE;
}
gboolean
audio_label_post_native(GstElement *sender, GstObject *source,
    const gchar *stream_id, AudioLabel label)
{
    const gchar *immersive = audio_label_native_immersive(label.atmos);
    if (!stream_id || !*stream_id || !immersive)
        return FALSE;
    /* Native codec-name mapping is unverified. Never overwrite it.
     * Preserve the child source: LG filters sources containing decproxy. */
    return gst_element_post_message(sender, gst_message_new_application(source,
        gst_structure_new("media-info", "stream-id", G_TYPE_STRING, stream_id,
            "immersive", G_TYPE_STRING, immersive, NULL)));
}
