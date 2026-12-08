/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include "luna.h"
#include "../lgroute-control.h"
#include <stdio.h>
#include <string.h>
#ifndef LUNA_SEND
#define LUNA_SEND "/usr/bin/luna-send"
#endif

/* @pipeline's object in a getAudioInputProperty @reply and its length, or NULL. */
static const gchar *
audio_label_luna_object (const gchar * reply, const gchar * pipeline, gsize * length)
{
  gchar *key = g_strdup_printf ("\"pipelineId\":\"%s\"", pipeline);
  const gchar *match = strstr (reply, key), *start = match, *end;

  g_free (key);
  while (start != NULL && start > reply && *start != '{')
    start--;
  end = match != NULL ? strchr (match, '}') : NULL;
  if (end == NULL)
    return NULL;
  *length = end - start;
  return start;
}

/* TRUE when @pipeline has both of the given audio input properties. */
gboolean
audio_label_luna_matches (const gchar * reply, const gchar * pipeline,
    AudioLabel label)
{
  gsize length = 0;
  const gchar *object = audio_label_luna_object (reply, pipeline, &length);
  const gchar *codec = audio_codec_to_string (label.codec);
  const gchar *immersive = atmos_state_to_string (label.atmos);

  if (object == NULL || codec == NULL || immersive == NULL)
    return FALSE;

  gchar *codec_key = g_strdup_printf ("\"codec\":\"%s\"", codec);
  gchar *immersive_key = g_strdup_printf ("\"immersive\":\"%s\"", immersive);
  gboolean matches = g_strstr_len (object, length, codec_key) != NULL
      && g_strstr_len (object, length, immersive_key) != NULL;

  g_free (codec_key);
  g_free (immersive_key);
  return matches;
}

/* @pipeline's codec in a getAudioInputProperty @reply. */
gboolean
audio_label_luna_codec (const gchar * reply, const gchar * pipeline, gchar codec[32])
{
  static const gchar key[] = "\"codec\":\"";
  gsize length = 0;
  const gchar *object = audio_label_luna_object (reply, pipeline, &length), *value, *end;

  value = object != NULL ? g_strstr_len (object, length, key) : NULL;
  end = value != NULL ? strchr (value + sizeof key - 1, '"') : NULL;
  if (end == NULL || end - value - (sizeof key - 1) >= 32)
    return FALSE;
  g_strlcpy (codec, value + sizeof key - 1, end - value - (sizeof key - 1) + 1);
  return codec[0] != 0;
}

gboolean
audio_label_luna_call (const gchar * uri, const gchar * payload, gchar ** reply)
{
  const gchar *argv[] = { LUNA_SEND, "-n", "1", "-w", "2000", uri, payload, NULL };
  /* LG's LD_PRELOAD in the media pipeline breaks luna-send. */
  gchar **env = g_environ_unsetenv (g_get_environ (), "LD_PRELOAD"), *out = NULL;
  gboolean ok = g_spawn_sync (NULL, (gchar **) argv, env, G_SPAWN_STDERR_TO_DEV_NULL,
      NULL, NULL, &out, NULL, NULL, NULL) && out != NULL
      && strstr (out, "\"returnValue\":true") != NULL;

  g_strfreev (env);
  if (reply != NULL)
    *reply = out;
  else
    g_free (out);
  return ok;
}

/* This process's pipeline id, from -scom.webos.pipeline.<id>. */
gboolean
audio_label_luna_pipeline_id (gchar id[64])
{
  static const gchar prefix[] = "-scom.webos.pipeline.";
  gchar *args = NULL;
  gsize length = 0;

  id[0] = 0;
  if (!g_file_get_contents ("/proc/self/cmdline", &args, &length, NULL))
    return FALSE;
  for (gchar * arg = args; arg < args + length; arg += strlen (arg) + 1)
    if (g_str_has_prefix (arg, prefix))
      g_strlcpy (id, arg + sizeof prefix - 1, 64);
  g_free (args);
  return id[0] != 0 && id[strspn (id,
          "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-")] == 0;
}

/* LG's audio sink in the pipeline we are in, or NULL. Returns a ref. */
GstElement *
audio_label_find_sink (GstElement * self)
{
  GstObject *top = gst_object_ref (GST_OBJECT_CAST (self)), *parent;
  GstIterator *iterator;
  GValue value = G_VALUE_INIT;
  GstElement *found = NULL;

  while ((parent = gst_object_get_parent (top)) != NULL) {
    gst_object_unref (top);
    top = parent;
  }
  iterator = GST_IS_BIN (top)
      ? gst_bin_iterate_all_by_element_factory_name (GST_BIN (top), "audiosink") : NULL;
  while (iterator != NULL && found == NULL) {
    GstIteratorResult result = gst_iterator_next (iterator, &value);

    if (result == GST_ITERATOR_RESYNC) {
      gst_iterator_resync (iterator);
      continue;
    }
    if (result != GST_ITERATOR_OK)
      break;
    GObject *sink = g_value_get_object (&value);
    GObjectClass *klass = G_OBJECT_GET_CLASS (sink);
    if (g_object_class_find_property (klass, "index")
        && g_object_class_find_property (klass, "mixer"))
      found = gst_object_ref (GST_ELEMENT (sink));
    g_value_reset (&value);
  }
  g_value_unset (&value);
  if (iterator != NULL)
    gst_iterator_free (iterator);
  gst_object_unref (top);
  return found;
}

/* LG keys its reports by the audio sink's resource: ADEC<n> or AMIXER<n>. */
gboolean
audio_label_luna_resource (GstElement * self, gchar resource[16])
{
  GstElement *sink = audio_label_find_sink (self);
  guint index = 0;
  gboolean mixer = FALSE;

  if (sink == NULL)
    return FALSE;
  g_object_get (sink, "index", &index, "mixer", &mixer, NULL);
  g_snprintf (resource, 16, "%s%u", mixer ? "AMIXER" : "ADEC", index);
  gst_object_unref (sink);
  return TRUE;
}

/* One line in the receiver log testers send (lgroute.c writes the rest). */
void
audio_label_note (const gchar * text)
{
  FILE *log = fopen (LGROUTE_RUN "/lgroute.log", "a");
  GDateTime *now;
  gchar *when;

  if (log == NULL)
    return;
  now = g_date_time_new_now_local ();
  when = g_date_time_format (now, "%T.%f");
  fprintf (log, "%.12s %s\n", when, text);
  g_free (when);
  g_date_time_unref (now);
  fclose (log);
}

gboolean
audio_label_luna_set_pcm (const gchar * pipeline, const gchar * resource,
    const gchar * codec, guint channels)
{
  gchar *channel = channels ? g_strdup_printf (",\"channel\":\"%u\"", channels) : g_strdup ("");
  gchar *payload = g_strdup_printf ("{\"categoryType\":\"audioInputInfo\","
      "\"requestType\":\"setAudioInputInfo\",\"pipelineInfo\":{\"pipelineId\":\"%s\","
      "\"resource\":\"%s\",\"sourceType\":\"MEDIA\"},\"categoryInfo\":{\"codec\":\"%s\"%s,"
      "\"immersive\":\"none\"}}", pipeline, resource, codec, channel);
  gboolean ok = audio_label_luna_call
      ("luna://com.webos.service.audio/tv/setQualityAttribute", payload, NULL);

  g_free (payload);
  g_free (channel);
  return ok;
}

