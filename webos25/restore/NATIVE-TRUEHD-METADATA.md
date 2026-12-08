# Native TrueHD Atmos metadata

The TrueHD MAT decoder reports a known changed profile only after a successful carrier frame with native ES routing ready. The adecswitch consumes that private element message and posts an application message named media-info with the active stream-id and immersive ("ATMOS" or "none"). The source must be the active truehdmat child: LG filters media-info from names containing decproxy, and adecswitch deliberately uses that name for decodebin3 compatibility. No carrier caps, parser, MAT muxing, routing, or LG binaries are changed. The TrueHD Luna correction is replaced, while E-AC-3 behavior is retained.

## Device evidence

LG OLED C4, webOS 26 firmware 43.21.96; tested commit b7ec9a5f159facc72093d9f6e53371e744b3a899; adecswitch SHA256 c2ddc090bb06ef83c44ac061cc19b166f3ec0b604aa0ace3edad3d0d3b04cb72.

- DV + TrueHD Atmos: one combined toast, confirmed visually. Starfish audioInfo track 4 ATMOS and native AVConnector true-hd/8/atmos observed.
- First DV metadata to Atmos AVConnector call: 1644 ms (one run), versus 2177 ms with Luna correction (different run), native E-AC-3 control 1648 ms. These are individual observations, not a latency guarantee.
- Regression: plain TrueHD, TrueHD Atmos -> E-AC-3 Atmos, reverse switch, native E-AC-3 Atmos, and DV + TrueHD Atmos passed user tests.
- Six of six application posts succeeded in regression capture, five ATMOS and one none. ADEC0 and ADEC1 covered. Two flush recoveries showed correct native Atmos metadata; pipeline recreation also observed. Audio continuity and explicit seek direction not independently established.
- Not validated: HDR10 + TrueHD Atmos, direct Atmos -> non-Atmos TrueHD track switch, DTS:X, PCM fallback. Toast monitor capture incomplete; visual confirmation relied on user observation.
- Duplicate AVConnector calls occur for native E-AC-3 too.

The cleanup after b7ec9a5 is source-reviewed but not device-tested. A failed post or missing stream-id logs a diagnostic; there is no TrueHD Luna fallback and the decoder's existing report-on-change policy does not guarantee retry. No new behavior is claimed for untested routes.

## Module layout

The shared AudioLabel model and native/Luna/polling adapters live under src/audio-label. The decoder emits a typed audio-label-update message; the switch validates the active child and supplies the stream ID. Native output intentionally only updates immersive. Both plugins must be deployed together. Existing E-AC-3 polling and opt-in PCM behavior are retained. The legacy root audio-label.h is a compatibility include for existing tests.
