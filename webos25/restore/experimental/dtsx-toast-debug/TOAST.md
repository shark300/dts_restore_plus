# Experimental DTS:X presentation (LG C4 43.21.96)

This is a toast-only experiment on top of the FFmpeg 6.1.7 upgrade. It does
not set codec/immersive labels, change routing or replace adecswitch.
Use the functional preload, not the older diagnostic preload, and never both.

## Design

A separate DCA decoder examines at most 64 complete DTS packets while native
ES passthrough is active. Only successful decoded frames with a positive
DTS:X or DTS:X IMAX profile qualify. The probe is opt-in via the presence of
the private presentation socket. It is released after detection or the packet
budget. The actual audio data still follows the original carrier path.

After successfully packing a whole frame and passing the existing native ES
route checks (including during the receiver lead-in),
the decoder sends its pipeline ID over a nonblocking local SOCK_SEQPACKET
connection. Closing the connection withdraws the presentation lease. The
audiod side verifies the peer UID, PID, pipeline ID and receiver selection.
There is no additional popup timer or polling thread. Only one active lease
and one pending socket handshake are kept. EOF is checked at popup time.

The preload is restricted to the inspected audiod ELF build ID
a5401b0ae2dab62730e588466074564f807e2239 and requires DTSX_TOAST_ENABLE=1.
It invokes the existing DolbyManager timer, keeps its original callback and
uses the native message formatter for the localized external-device suffix.
A matching DV-only notification is rewritten; otherwise a DTS:X notification
(or combined DV+DTS:X when the native status indicates DV) is sent through
the existing Luna handle. Native Atmos notifications are not rewritten.

## Build on WSL

From the repository root:

```sh
export OUT=/tmp/dtsx-toast-build
mkdir -p "$OUT"
bash webos25/restore/build.sh
sh webos25/restore/experimental/dtsx-toast-debug/test-toast.sh

docker run --rm -v "$PWD:/work:ro" -v "$OUT:/out" \
  -w /work/webos25/restore/experimental/dtsx-toast-debug \
  dts25-dtsdec-build sh -ec '
    apt-get update -qq
    apt-get install -y -qq --no-install-recommends g++-arm-linux-gnueabi
    arm-linux-gnueabi-g++ -std=c++11 -O2 -Wall -Wextra -Werror \
      -D_GLIBCXX_USE_CXX11_ABI=1 -shared -fPIC -fvisibility=hidden \
      -Wl,--version-script=dtsx-toast.exports \
      -o /out/libdtsx-toast.so dtsx-toast.cpp -ldl -pthread
    arm-linux-gnueabi-readelf -h /out/libdtsx-toast.so
    arm-linux-gnueabi-readelf -d /out/libdtsx-toast.so
    arm-linux-gnueabi-readelf -V /out/libdtsx-toast.so
  '
```

Check ARM soft-float, GLIBC <= 2.35, and all required GLIBCXX/CXXABI
versions against the TV shared libstdc++. Do not deploy if incompatible.
The functional preload uses the TV C++ runtime because strings cross the
native ABI. No generated libraries should be committed for this experiment.

## Temporary TV test

Close Plex/playback. Stage the two built libraries in /tmp and supply the
previously prepared DTS:X and combined Dolby+DTS:X PNGs as /tmp/dts.png and
/tmp/dolby-dts.png. No icon assets are included here.

First check the firmware and existing installation. These instructions assume
the original decoder is installed and there are no other test bind mounts or
diagnostic preloads. Inspect audiod's current unit and environment first.

```sh
sha256sum /usr/sbin/audiod /var/lib/webosbrew/dts25/libgstdtsdec.so
systemctl cat audiod.service
p=$(pidof audiod)
tr '\000' '\n' < /proc/$p/environ | grep '^LD_PRELOAD='
grep libgstdtsdec /proc/mounts || :
```

Expected audiod SHA256:
f1e415078c67a03f9e34dbe7d33b59405969ee59d7b751de6a6782e4888c180d.
For the original C4 decoder used during development the SHA256 is
7ad839fdc1e8c2cf6e3ead012b607d9400bc5b28ed0e4912eeb1587e250b9b90.
Stop if either hash differs, or a previous test is active.

As root, with the stock service running and the above checks passed:

```sh
set -e
test ! -e /run/dtsx-toast
test ! -e /run/dtsx-toast-icons
test ! -e /run/systemd/system/audiod.service.d/90-dtsx-toast.conf
test -s /tmp/libdtsx-toast.so
test -s /tmp/libgstdtsdec.so
test -s /tmp/dts.png
test -s /tmp/dolby-dts.png
mkdir -m 700 /run/dtsx-toast
mkdir -m 755 /run/dtsx-toast-icons
cp /tmp/libdtsx-toast.so /tmp/libgstdtsdec.so /run/dtsx-toast/
cp /tmp/dts.png /tmp/dolby-dts.png /run/dtsx-toast-icons/
chmod 644 /run/dtsx-toast-icons/*.png

p=$(pidof audiod)
old=$(tr '\000' '\n' < /proc/$p/environ | sed -n 's/^LD_PRELOAD=//p')
printf 'LD_PRELOAD=%s%s/run/dtsx-toast/libdtsx-toast.so\nDTSX_TOAST_ENABLE=1\n' \
  "$old" "${old:+:}" > /run/dtsx-toast/audiod.env
chmod 600 /run/dtsx-toast/audiod.env
mkdir -p /run/systemd/system/audiod.service.d
printf '[Service]\nEnvironmentFile=/run/dtsx-toast/audiod.env\n' \
  > /run/systemd/system/audiod.service.d/90-dtsx-toast.conf
systemctl daemon-reload
systemctl restart audiod.service
```

Confirm the service is running, the library is mapped, and the socket
exists before installing the decoder. The listener starts on the first
native Dolby timer registration (observed at startup on this C4).
If the checks fail, roll back rather than proceeding.

```sh
systemctl is-active audiod.service
grep -F libdtsx-toast.so /proc/$(pidof audiod)/maps
cat /run/dtsx-toast/trace.log
test -S /run/dtsx-toast/events.sock
```

Only after those checks pass, bind mount the experimental decoder:

```sh
mount --bind /run/dtsx-toast/libgstdtsdec.so /var/lib/webosbrew/dts25/libgstdtsdec.so
```

Restart the player, then test DTS:X only, DV+DTS:X, ordinary DTS-HD MA
(no DTS:X toast), native Atmos and a stop/track switch before the timer.
Observe the screen and soundbar. Collect:

```sh
cat /run/dtsx-toast/trace.log
cat /run/dts25/lgroute.log
```

## Rollback

Close the player. If the experimental decoder mount was made, unmount it
first and confirm the original hash. Then remove only the experiment's
runtime drop-in, reload and restart audiod. Confirm the original service is
running without the experimental mapping before removing the temporary
files and directories.

```sh
# If mounted by this test:
umount /var/lib/webosbrew/dts25/libgstdtsdec.so
sha256sum /var/lib/webosbrew/dts25/libgstdtsdec.so
# Also applicable if the preload test failed before the bind mount:
rm -f /run/systemd/system/audiod.service.d/90-dtsx-toast.conf
systemctl daemon-reload
systemctl restart audiod.service
systemctl is-active audiod.service
grep -F libdtsx-toast.so /proc/$(pidof audiod)/maps || :
```

Once the original service is restored:

```sh
rm -rf /run/dtsx-toast /run/dtsx-toast-icons
```

## Validation and limitations

The host mock uses actual UNIX sockets and GLib FD sources. It covers opt-out,
standalone and combined notifications, native Atmos, deduplication, lease
EOF, output changes, notification availability, pipeline matching and callback
filtering. It mocks the native Dolby and LS2 APIs, so it is not a TV test.

ARM compilation, actual DTS profile detection with media, actual native ABI
calls and on-screen rendering remain to be verified. The media process must
have the same effective UID as audiod and access to the private socket. The
native status mapping and formatter were inspected statically for this exact
firmware. No notification is synthesized if the required state, icon or
localized suffix is unavailable. The 64-packet synchronous probe is bounded
but its CPU cost has not been measured on the TV. A failed or withdrawn
one-shot lease is not retried within the same track. Native timer cancellation
or an unavailable notification server can suppress the DTS:X toast. Seeking
or pausing without a stream change is not separately handled by the lease.
A confirmed route can announce during the lead-in to join a pending native DV
popup. If DV has already been displayed before the DTS:X claim arrives, the
bridge cannot retract that toast; a combined follow-up is still possible.

The host test is not an FFmpeg upgrade regression test. The upgrade branch
and its binaries are managed separately.
