# DTS:X toast diagnostics (C4 43.21.96)

Original diagnostic-only prototype. The functional experiment is documented in
[TOAST.md](TOAST.md); do not load the two preloads together. The original
preload's timer and notification tracing were also exercised on the C4.
No routing changes, no injected DTS:X or Atmos flags, no additional timer, no
C++ object writes. No service configuration changes are included.

## Verified target

`audiod`: ELF32 ARM EABI5 soft-float, SHA256:
`f1e415078c67a03f9e34dbe7d33b59405969ee59d7b751de6a6782e4888c180d`.

The native timer's `g_timeout_add` call at ELF address 0x471220 uses the
exported `_ZN12DolbyManager24_dolbyPopupTimerCallBackEPv` callback, 2000 ms,
and a duplicated C-string pipeline ID. The original callback owns its data.
No offsets or absolute addresses are embedded in the prototype.

## Native smoke test

```
sh test.sh
```

## Cross-build in the existing dts_restore_plus build image

Run from this directory on WSL after the project's restore build has created
its `dts25-dtsdec-build` image:

```
docker run --rm -v "$PWD:/work" -w /work dts25-dtsdec-build sh -ec '
    arm-linux-gnueabi-gcc -std=gnu11 -O2 -Wall -Wextra -Werror \
        -shared -fPIC -fvisibility=hidden \
        -o libdtsx-toast-debug.so dtsx-toast-debug.c -ldl -pthread
    arm-linux-gnueabi-readelf -h libdtsx-toast-debug.so | grep -E "Machine|Flags"
    arm-linux-gnueabi-objdump -T libdtsx-toast-debug.so | grep -oE "GLIBC_[0-9.]+" | sort -Vu
'
```

Alternatively, use the same `arm-linux-gnueabi-gcc` command directly in a
compatible ARM soft-float SDK. Verify the GLIBC requirements against the TV
(the project's existing build targets glibc 2.35). Do not use hard-float.

## Runtime validation

Copy the library to `/tmp/libdtsx-toast-debug.so`. Add it only to audiod's
existing service-specific LD_PRELOAD environment, preserving any existing
preloads. Inspect the current init/service configuration before making any
change. Do not use global `/etc/ld.so.preload` or start a second audiod.
Restart via the service's normal mechanism only after preparing rollback.
Remove the additional preload entry and restart normally to restore the
original service. A /tmp file is not persistent across reboot; do not leave
it in a persistent service configuration.

Verify the library is mapped and inspect the trace:

```
p=$(pidof audiod)
grep -F libdtsx-toast-debug /proc/$p/maps
cat /tmp/dtsx-toast-debug.log
```

Play a known working Dolby Atmos, Dolby Vision, and Dolby Vision + Atmos
sample, then a DTS:X-only and DV+DTS:X sample. Stop playback between samples.
Collect the trace and record which samples actually displayed a toast.
The probe logs the original native timer registration, invocation, return
value, and matching notification payload/call result. The GLib callback's
return is not a Dolby popup status; a Luna call returning true is not proof
that the toast was shown. Only notification calls with the stock Dolby icon
filename are logged; a nonmatching payload is forwarded untouched.

Limitations: no cancellation trace or
private C++ popup status inspection; no DTS:X detection or UI change.
The log is root/service-user-only, limited to approximately 1 MiB and
contains pipeline IDs and Dolby toast payloads. Delete it before a fresh run
if needed. The synchronous diagnostic logging may slightly affect timing.
