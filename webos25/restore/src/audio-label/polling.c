/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include "polling.h"
#include "luna.h"
#define LABEL_POLLS 16
#define LABEL_POLL_US AUDIO_LABEL_POLL_US

typedef struct
{
  GstElement *self;
  gint *generation;
  gint serial;
  AudioLabel match;
  AudioLabel replacement;
} LabelCheck;

/* Its own thread: LG lists a pipeline up to a few seconds after it starts,
 * and its decoder's report can change the label after that. */
static gpointer
gst_adecswitch_label_thread (gpointer data)
{
  LabelCheck *check = data;
  GstElement *self = check->self;
  gchar pipeline[64], resource[16];

  for (guint i = 0; i < LABEL_POLLS && audio_label_luna_pipeline_id (pipeline); i++) {
    gchar *reply = NULL;
    gboolean wrong;

    g_usleep (LABEL_POLL_US);
    if (g_atomic_int_get (check->generation) != check->serial)
      break;
    wrong = audio_label_luna_call
        ("luna://com.webos.service.audio/tv/getAudioInputProperty", "{}", &reply)
        && audio_label_luna_matches (reply, pipeline,
            check->match);
    g_free (reply);
    if (wrong && audio_label_luna_resource (self, resource)
        && g_atomic_int_get (check->generation) == check->serial) {
      gchar *payload = g_strdup_printf ("{\"categoryType\":\"audioInputInfo\","
          "\"requestType\":\"setAudioInputInfo\",\"pipelineInfo\":{\"pipelineId\":\"%s\","
          "\"resource\":\"%s\",\"sourceType\":\"MEDIA\"},\"categoryInfo\":{\"codec\":\"%s\","
          "\"immersive\":\"%s\"}}", pipeline, resource,
          audio_codec_to_string (check->replacement.codec),
          atmos_state_to_string (check->replacement.atmos));
      gboolean ok = audio_label_luna_call
          ("luna://com.webos.service.audio/tv/setQualityAttribute", payload, NULL);
      gchar *text = g_strdup_printf ("audio label: LG reported codec=%s, immersive=%s, "
          "requested codec=%s, immersive=%s on %s: %s",
          audio_codec_to_string (check->match.codec),
          atmos_state_to_string (check->match.atmos),
          audio_codec_to_string (check->replacement.codec),
          atmos_state_to_string (check->replacement.atmos),
          resource, ok ? "accepted" : "refused");

      GST_INFO_OBJECT (self, "%s", text);
      audio_label_note (text);
      g_free (text);
      g_free (payload);
    }
  }
  gst_object_unref (self);
  g_free (check);
  return NULL;
}

void
audio_label_poll_start (GstElement * self, gint *generation, gint serial,
    AudioLabel match, AudioLabel replacement)
{
  g_return_if_fail (audio_label_is_valid (match));
  g_return_if_fail (audio_label_is_valid (replacement));

  LabelCheck *check = g_new (LabelCheck, 1);

  check->self = gst_object_ref (self);
  check->generation = generation;
  check->serial = serial;
  check->match = match;
  check->replacement = replacement;
  g_thread_unref (g_thread_new ("adecswitch-label", gst_adecswitch_label_thread, check));
}

