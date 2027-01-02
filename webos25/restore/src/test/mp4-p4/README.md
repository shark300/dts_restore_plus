# Single-track Dolby Vision profile 4 in MP4

The ARM probe uses LG's MP4 reader, video parser and the committed FEL plugin
under QEMU, without a hardware decoder. The fixture reuses the moving boxes
from `../dovifel/film.hevc` (4K base and wrapped 1080p enhancement pictures);
`test-felshvc-p4.c --rpu` supplies the synthetic profile 4 RPU, including a
luma weight that requires a denominator of 5. The test creates the MP4,
firmware stand-in, independent registries and profile selections in a private
temporary directory.

It checks P4 off, P7 only, P4 only and both switches, including the highest
ranked parser for the input caps, unchanged demuxed samples when P4 is off,
profile 8 output caps, both layers and one RPU-bearing picture per input
picture. A keyframe seek to 1 s must give the same picture order as the
uninterrupted run; a missing enhancement picture must fail with the P4
refusal rather than play the base layer alone.

The build reproducibility workflow runs this test after rebuilding the
demuxers, using the LG GStreamer prefix from that build. To reproduce it with
Docker and the pinned LG GStreamer source checkout:

```sh
bash webos25/restore/build-demux.sh /path/to/gstreamer-webos-25 /tmp/demux /tmp/gst-qemu
bash webos25/restore/src/test/mp4-p4/run-ci.sh /tmp/gst-qemu /tmp/demux
```

Or use an existing ARM soft-float sysroot (glibc 2.34 or newer), LG GStreamer
1.24 prefix and ARM compiler/pkg-config, plus a native C compiler, Python 3
and `qemu-arm`:

```sh
python3 webos25/restore/src/test/mp4-p4/run-qemu.py \
  --sysroot /path/to/arm-sysroot --gst-prefix /path/to/lg-gstreamer \
  --cc /path/to/arm-webos-linux-gnueabi-gcc --pkg-config /path/to/pkg-config
```

Use `--demux` for a different directory of ARM demuxer/parser plugins and
`--fel` for a different FEL binary. This checks software integration, not
the hardware decoder, colour accuracy or inverse-NLQ clipping.
