/* ARM probe for run-qemu.py. No video decoder is needed to check the output
 * of the real demuxer and FEL parser. */
#include <gst/gst.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static GMutex lock;
static GCond arrived;
static guint buffers;
static gboolean p4;
static GstElement *target;
static FILE *output;

static GstPadProbeReturn
answer (GstPad * pad, GstPadProbeInfo * info, gpointer data)
{
  GstStructure *s = gst_query_writable_structure (GST_PAD_PROBE_INFO_QUERY (info));

  (void) pad;
  (void) data;
  if (!s || !gst_structure_has_name (s, "smart-properties"))
    return GST_PAD_PROBE_OK;
  gst_structure_set (s, "dolby-vision-support", G_TYPE_BOOLEAN, TRUE, NULL);
  return GST_PAD_PROBE_HANDLED;
}

static void
check_profile (GstCaps * caps, gint expected)
{
  const GstStructure *s = gst_caps_get_structure (caps, 0);
  gboolean dolby = FALSE;
  gint profile = 0;

  if (!gst_structure_has_name (s, "video/x-h265") ||
      !gst_structure_get_boolean (s, "dolby-vision", &dolby) || !dolby ||
      !gst_structure_get_int (s, "dolby-vision-profile", &profile) ||
      profile != expected)
    g_error ("expected Dolby Vision profile %d, got %" GST_PTR_FORMAT, expected, caps);
}

static GstPadProbeReturn
record (GstPad * pad, GstPadProbeInfo * info, gpointer data)
{
  (void) pad;
  (void) data;
  if (GST_PAD_PROBE_INFO_TYPE (info) & GST_PAD_PROBE_TYPE_BUFFER) {
    GstBuffer *buffer = GST_PAD_PROBE_INFO_BUFFER (info);
    GstMapInfo map;

    if (!gst_buffer_map (buffer, &map, GST_MAP_READ) || !GST_BUFFER_PTS_IS_VALID (buffer))
      g_error ("missing picture or timestamp");
    fprintf (output, "%" G_GUINT64_FORMAT " %zu\n", GST_BUFFER_PTS (buffer), map.size);
    if (fwrite (map.data, 1, map.size, output) != map.size)
      g_error ("cannot write probe output");
    gst_buffer_unmap (buffer, &map);
    g_mutex_lock (&lock);
    buffers++;
    g_cond_signal (&arrived);
    g_mutex_unlock (&lock);
  } else {
    GstEvent *event = GST_PAD_PROBE_INFO_EVENT (info);

    if (GST_EVENT_TYPE (event) == GST_EVENT_CAPS) {
      GstCaps *caps;

      gst_event_parse_caps (event, &caps);
      check_profile (caps, p4 ? 8 : 4);
    } else if (GST_EVENT_TYPE (event) == GST_EVENT_FLUSH_STOP) {
      rewind (output);
      if (ftruncate (fileno (output), 0))
        g_error ("cannot clear pre-seek output");
    }
  }
  return GST_PAD_PROBE_OK;
}

static void
pad_added (GstElement * demux, GstPad * pad, gpointer data)
{
  GstPad *sink = gst_element_get_static_pad (target, "sink");
  GstCaps *caps = gst_pad_get_current_caps (pad);
  GList *factories, *matches;

  (void) demux;
  (void) data;
  if (!caps || gst_pad_is_linked (sink))
    g_error ("expected exactly one MP4 video pad");
  check_profile (caps, 4);
  factories = gst_element_factory_list_get_elements (GST_ELEMENT_FACTORY_TYPE_PARSER, GST_RANK_MARGINAL);
  matches = gst_element_factory_list_filter (factories, caps, GST_PAD_SINK, FALSE);
  if (!matches || ((strcmp (GST_OBJECT_NAME (matches->data), "dovip4felparse") == 0) != p4))
    g_error ("unexpected highest-ranked parser for profile 4");
  gst_plugin_feature_list_free (matches);
  gst_plugin_feature_list_free (factories);
  gst_caps_unref (caps);
  if (gst_pad_link (pad, sink) != GST_PAD_LINK_OK)
    g_error ("cannot link demuxer");
  gst_object_unref (sink);
}

static void
check_factory (const gchar * name, gboolean want)
{
  GstElementFactory *factory = gst_element_factory_find (name);

  if ((factory != NULL) != want)
    g_error ("unexpected factory registration: %s", name);
  if (factory)
    gst_object_unref (factory);
}

int
main (int argc, char **argv)
{
  GstElement *pipeline, *source, *demux, *sink;
  GstPad *pad;
  GstBus *bus;
  GstMessage *message;
  gboolean p7, ok;
  guint seek;

  if (argc != 6)
    return 2;
  gst_init (NULL, NULL);
  p4 = atoi (argv[3]) != 0;
  p7 = atoi (argv[4]) != 0;
  seek = atoi (argv[5]);
  check_factory ("dovip4felparse", p4);
  check_factory ("dovip7felparse", p7);
  check_factory ("dovifelparse", p7);

  output = fopen (argv[2], "wb");
  if (!output)
    g_error ("cannot open probe output");
  pipeline = gst_pipeline_new (NULL);
  source = gst_element_factory_make ("filesrc", NULL);
  demux = gst_element_factory_make ("qtdemux", NULL);
  sink = gst_element_factory_make ("fakesink", NULL);
  target = p4 ? gst_element_factory_make ("dovip4felparse", NULL) : sink;
  if (!source || !demux || !sink || !target)
    g_error ("missing pipeline element");

  g_object_set (source, "location", argv[1], NULL);
  g_object_set (sink, "sync", seek != 0, "async", FALSE, NULL);
  gst_bin_add_many (GST_BIN (pipeline), source, demux, sink, NULL);
  if (p4) {
    gst_bin_add (GST_BIN (pipeline), target);
    if (!gst_element_link (target, sink))
      g_error ("cannot link converter");
  }
  pad = gst_element_get_static_pad (source, "src");
  gst_pad_add_probe (pad, GST_PAD_PROBE_TYPE_QUERY_UPSTREAM, answer, NULL, NULL);
  gst_object_unref (pad);
  pad = gst_element_get_static_pad (sink, "sink");
  gst_pad_add_probe (pad, GST_PAD_PROBE_TYPE_BUFFER | GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM |
      GST_PAD_PROBE_TYPE_EVENT_FLUSH, record, NULL, NULL);
  gst_object_unref (pad);
  g_signal_connect (demux, "pad-added", G_CALLBACK (pad_added), NULL);
  if (!gst_element_link (source, demux) ||
      gst_element_set_state (pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE)
    g_error ("cannot start pipeline");

  if (seek) {
    gint64 end = g_get_monotonic_time () + 10 * G_TIME_SPAN_SECOND;

    g_mutex_lock (&lock);
    while (buffers < 4)
      if (!g_cond_wait_until (&arrived, &lock, end))
        g_error ("no pictures before seek");
    g_mutex_unlock (&lock);
    if (!gst_element_seek_simple (pipeline, GST_FORMAT_TIME,
            GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT, seek * GST_MSECOND))
      g_error ("seek failed");
  }
  bus = gst_element_get_bus (pipeline);
  message = gst_bus_timed_pop_filtered (bus, 20 * GST_SECOND, GST_MESSAGE_EOS | GST_MESSAGE_ERROR);
  ok = message && GST_MESSAGE_TYPE (message) == GST_MESSAGE_EOS;
  if (message && !ok) {
    GError *error;
    gchar *debug;

    gst_message_parse_error (message, &error, &debug);
    g_printerr ("%s\n%s\n", error->message, debug);
    g_error_free (error);
    g_free (debug);
  } else if (!message) {
    g_printerr ("pipeline timed out\n");
  }
  gst_clear_message (&message);
  gst_object_unref (bus);
  gst_element_set_state (pipeline, GST_STATE_NULL);
  gst_object_unref (pipeline);
  fclose (output);
  gst_deinit ();
  return !ok;
}
