# TrueHD Atmos notification — MAT carrier caps

## Scope and findings

LG OLED C4 (o22n2) and C5 (o22n3), firmware 43.21.96; C6 (o26),
firmware 43.21.98. December 2026.

- All three examined audio sinks use the presence of a readable boolean
  `atmos` caps field to report Atmos, irrespective of its value.
- The native element decoders separately derive `bAtmos` from the selected
  codec, including TrueHD Atmos.
- The project advertises TrueHD Atmos through MAT carrier caps rather than
  rewriting TrueHD audio-service labels.

The firmware findings describe static behaviour and do not establish
runtime compatibility, lossless transport or object rendering. The carrier
behaviour is derived from the project source. See [Firmware evidence](#firmware-evidence)
for the examined binary identities.

## Caps contract

In the examined LG audio sink, a successfully read `atmos` boolean caps
field produces `immersive=ATMOS`, regardless of the boolean value.
For non-Atmos content, **omit the field rather than setting it to false**.
For Atmos content, supply `atmos=(boolean)true`.

The examined component is `/usr/lib/gstreamer-1.0/libgstlgaudiosink.so`.

The branch tests the return value of `gst_structure_get_boolean()`, not
the boolean it reads. Equivalent pseudocode (not original LG source):

```c
if (gst_structure_get_boolean(caps_structure, "atmos", &atmos)) {
    audio_info.atmos = atmos;
    gst_structure_set(info, "immersive", G_TYPE_STRING, "ATMOS", NULL);
} else {
    audio_info.atmos = FALSE;
    gst_structure_set(info, "immersive", G_TYPE_STRING, "none", NULL);
}
```

| Caps field | Sink media-info immersive value |
| --- | --- |
| absent | none |
| boolean false | ATMOS |
| boolean true | ATMOS |

The boolean itself is retained in the internal audio information. This
finding applies to the examined caps-event path.

## Native element decoder Atmos reporting (C4, C5 and C6)

A separate reporting path exists in
`/usr/lib/element/libelement-audio-decoder.so.1.0.0` on all three models.

The codec mapping and Atmos flag assignment below apply to all three
models. `_updateAtmosInfo()` is byte-identical across the three builds.

`Element::DecoderAudio::_updateAtmosInfo()` sets the Atmos flag according
to the selected codec, not by inspecting Atmos payloads. The codec names
are resolved from the initializers of `ParamCodec::codecTypeTable` and
`ParamCodec::codecTypeTableRevs` (string-to-enum and enum-to-string).

| Firmware codec name | Atmos flag |
| --- | --- |
| `ac3` | false |
| `eac3` | false |
| `eac3_atmos` | true |
| `ac4` | false |
| `ac4_atmos` | true |
| `mat` | false |
| `mat_atmos` | true |
| `truehd` | false |
| `truehd_atmos` | true |
| `dts_x_p1` | false |
| `dts_x_p2` | false |

Equivalent semantic pseudocode (descriptive names, not recovered LG
source-level member or enum names):

```cpp
void DecoderAudio::_updateAtmosInfo() {
    bAtmos = codec == EAC3_ATMOS ||
             codec == AC4_ATMOS ||
             codec == MAT_ATMOS ||
             codec == TRUEHD_ATMOS;
}
```

All other codecs clear the flag. On all three models, `_makeDecInfoJson()`
reports the selected codec as `codec` (using `codecTypeTableRevs`),
the source codec as `codecSrc`, and the Atmos flag as `bAtmos`.

Unlike the GStreamer sink, the native element decoder derives its Atmos
flag from the selected codec.

The examined GStreamer decoder (`/usr/lib/gstreamer-1.0/libgstlgaudiodec.so`)
also exposes E-AC-3 and AC-4 Atmos reporting, including
`LGADEC_CODEC_AC4_ATMOS` and `lgadec_get_atmos`. The C4 build includes
`dts_audiodec` and DTS caps strings; neither is present in the examined
C5 or C6 builds. The native element decoder retains DTS:X codec names on
all three models, which alone do not establish DTS:X decoding or passthrough
support.

## Dolby notification machinery

The following static findings apply to all three models:

- `audiod`: `DolbyManager::startDolbyAtmosVisionPopupTimer()` uses a
  2000 ms timeout. `addDolbyVisionPopupStatus()` stores the incoming
  Vision flag without first comparing it with the previous value.
- `libpqc-ux-plugin.so.1.0.0`: `plugin::createHdrToast()` checks the
  current HDR type against the stored type and also checks two state
  flags before deciding whether to process an unchanged type.
  `uxAdapter::sendDolbyPopupInfoToAudio()` passes an empty callback.
- `pqcontroller`: `videoInfoParser::_parseVideoTimingInfo()` has a
  zero-initialization path that clears the local HDR field.
  On C6, a null `videoInfo` value triggers the reset.

## Implications for the TrueHD MAT carrier

The implementation in [`truehd-atmos.h`](../restore/src/truehd-atmos.h)
uses a valid TrueHD major sync to identify the 16-channel spatial
presentation (four substreams and the presentation bit), following the
FFmpeg profile check. Minor syncs, invalid headers and unsupported
substream counts are unknown observations, not evidence of plain TrueHD.

In [`gstdtsdec.c`](../restore/src/gstdtsdec.c), `gst_truehd_mat_handle_frame()`
and `gst_truehd_mat_set_caps()` apply the sink contract:

| Detected profile | Carrier caps |
| --- | --- |
| `ATMOS_PRESENT` | Set `atmos=(boolean)true` |
| `ATMOS_ABSENT` | Omit `atmos` |
| `ATMOS_UNKNOWN`, before the first advertisement | Omit `atmos` |
| `ATMOS_UNKNOWN`, after an advertisement | Preserve the advertised caps |

A subsequent known profile change updates caps; repeating the same profile
does not. `gst_truehd_mat_start()` initializes the advertised state to unknown.
`gst_truehd_mat_flush()` resets MAT accumulation and synchronization, but
preserves the advertised profile across seeks. The switch can reuse the
same decoder factory across track changes.

[`lgroute.c`](../restore/src/lgroute.c) accepts the carrier both with and
without the true Atmos flag. A rejected output caps update requests
fallback to `avdec_truehd`. In
[`gstadecswitch.c`](../restore/src/gstadecswitch.c), the existing AC-3 to
E-AC-3 label correction remains; TrueHD labels are no longer polled or
rewritten.

## History

### 2026-08-19 — The "Dolby Atmos" / "DTS:X" badge (C5)

Investigated on the C5, because it is the question users actually
ask: *AC-3 content shows an Atmos badge and DTS/TrueHD content does not — can that
be fixed?*

**An AVR is not required for the badge.** The badge appears with **TV speakers only**
and no AVR attached. This observation does not establish object rendering.

The earlier investigation focused on **`libgstlgaudiodec.so`**, LG's
GStreamer audio decoder element, which contains an Atmos codepath:
`LGADEC_CODEC_EAC3_ATMOS`, `LGADEC_CODEC_AC4_ATMOS`, `INPUT_STREAM_ATMOS` /
`INPUT_STREAM_NON_ATMOS`, `atmos_decoding`, `isAtmos`, `lgadec_get_atmos`. Its sink
caps are:

```
audio/x-ac3  x-ac4  x-adpcm  x-alaw  x-eac3  x-flac  x-iamf  x-lpcm  x-lpcm-1
x-mulaw  x-opus  x-private-lg-lpcm  x-private-ts-lpcm  x-private1-ac3
x-private1-lpcm  x-private2-lpcm  x-raw  x-vorbis  x-wma
```

**No `audio/x-dts`. No `audio/x-true-hd`.** Only E-AC-3 and AC-4 have Atmos enums at
all in this element. DTS and TrueHD are absent from its advertised sink caps;
this limits that decoder path, not the entire LG audio stack or the separate
sink-caps reporting path.

**Original conclusion (C5, August 2026):** the Atmos/DTS:X badge was considered
unavailable based on the GStreamer decoder's caps. This conclusion is historical,
not a general limitation of notification reporting: the native element decoder
and sink-caps findings above identify additional Atmos metadata paths.

### 2026-12 — C4, C5 and C6 firmware investigation

The discovery of the sink caps contract and native element decoder reporting
supersedes the August conclusion about notification availability.

## Firmware evidence

SHA-256 and ELF build ID identify the examined binaries from C4/C5
43.21.96 and C6 43.21.98.

### `/usr/lib/gstreamer-1.0/libgstlgaudiosink.so`

| Model | SHA-256 | ELF build ID |
| --- | --- | --- |
| C4 | `0180ba9fc389b7a9cf9a417adf1f2a576144d24b5b7aeefdf81adae53d83cbf2` | `e45c2ae0e841ff4abac2c57f32c12df233083f54` |
| C5 | `8dff6d1b17f0d451e9965247ee1741fbb9f7081e1c4e818db05db9f30d225d35` | `df3e2257162b0dd301825e765703da5224c7ab1f` |
| C6 | `883093db3a2b9b518ddf37231eaebb7b62723737dc9417510f091a929906bde5` | `e2a0c6708449c6517a4bb6b3c3db571bc3bef001` |

### `/usr/lib/element/libelement-audio-decoder.so.1.0.0`

| Model | SHA-256 | ELF build ID |
| --- | --- | --- |
| C4 | `692862c69a56282314e28eeb0399ee795acbbc4e8b373d4f4895a5cf015a9e31` | `aaeb5e6c22ca8194267716dc7d6acf35ffab58a8` |
| C5 | `c263352e355fb66cb4e3d8b015b627fb1e2cb6c7c1c9e041a7e895941c7124bc` | `821ae94e9d8ca621aa15e9ec18a28e010745bd40` |
| C6 | `fc72f17d11c3601c35cca0f9f0cc32846ac2633fa8121ac2aceac7cd7d55a0a3` | `2fc925eb7e070770676545515b4d5f795dcdd1e9` |

### `/usr/lib/gstreamer-1.0/libgstlgaudiodec.so`

| Model | SHA-256 | ELF build ID |
| --- | --- | --- |
| C4 | `9f562514c7b87120b6ccae05f2955a0dee40f4287a7824c11ab5a6afc302cc16` | `2193f2863f61a63adc3a12f35b1ab97cde1b9546` |
| C5 | `319498ec5460a94839eb8225d5cdd76bfb86aa518e8b627069df5d90f4d21f77` | `427c751d40eb69b641741eefa7eed51689245e97` |
| C6 | `c60e797dc7fbf9c8b6999dca7e9f83b57b842d5f6482e650cb0d2417c8a39849` | `e227dd20e371bba26d5997cd68a7ccd0c6a0ecd5` |

### `/usr/sbin/audiod`

| Model | SHA-256 | ELF build ID |
| --- | --- | --- |
| C4 | `f1e415078c67a03f9e34dbe7d33b59405969ee59d7b751de6a6782e4888c180d` | `a5401b0ae2dab62730e588466074564f807e2239` |
| C5 | `6e8687eba1431f57b06d60da222f8a2ac8da672c942c3ab41a6a2ab9b6049055` | `7102fcd5b684373276d0f362c197a16fc784d094` |
| C6 | `f059d896282eaa358455611297663a4232d1119a88ace3832995f9dc33b93ecf` | `88d2c1278c538bd538b591ae17ec44873eaf8ad7` |

### `/usr/lib/libpqc-ux-plugin.so.1.0.0`

| Model | SHA-256 | ELF build ID |
| --- | --- | --- |
| C4 | `a7e1273c1260eb26d912f3fa6321c1d550ee716a750bb6aec07ec0e9bcddcd03` | `6fe8f61824f63b4b25d28ed7e3a61a76f6cdebc7` |
| C5 | `2eb0b7db711de30d63bdb01dbd132b1f3393abf70fe55cba67c1db612ebae953` | `03a5565bee475a34a58f3b05c7acec9c7b83b335` |
| C6 | `21f216519afd0db4dc7a57e0a086217634835afc3a74e094a4cc392a07709589` | `9f7905e375e4a591279feaa9a1af01f9df45c4e5` |

### `/usr/sbin/pqcontroller`

| Model | SHA-256 | ELF build ID |
| --- | --- | --- |
| C4 | `d3604c9808802839e36bd0c9051579df0ae79e7170b0958a94a18d9ef59ab43f` | `9684b915827ecea99d2347ea44d1e1856dabce8c` |
| C5 | `15b688b48def7be299ced7999b78a9108f1c6c158909674a9d7920fdf61dc102` | `08045096fdb2f5731035f9b8335420bb4370d511` |
| C6 | `cc46f5fe089591837bcda827be90b2c5454eebd77362dc1dc4650c7b417f100b` | `b740ffa9563a9ab731bf84ebf00576362caaf729` |
