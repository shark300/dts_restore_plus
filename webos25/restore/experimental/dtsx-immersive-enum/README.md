# Experimental DTS:X immersive enum (C4 43.21.96)

Isolated experiment: extend the SoundEngine string-to-enum conversion with
`dtsx = 2`. Do not advertise this value from the decoder yet. No toast,
routing, service configuration, FFmpeg or production build changes.

The target is libaudio-adaptation-layer-soundengine.so.1.0.0, ARM EABI5
soft-float, SHA256
`b28998bc9c281e016d730d844e08654390bbfce93a1b49f21563080c2e245074`,
GNU build ID `ac04d6f3fd00a1b329d01dc6dcb8d413252acf66`.
The exported C++11 ABI conversion symbol is at 0x11a189 and has a
R_ARM_JUMP_SLOT relocation at 0x17c69c. The preload interposes that
function rather than modifying the vendor map or private object layout.
All other strings and nonmatching build IDs are forwarded unchanged.
Missing original symbol is a fatal loader/configuration error.

## Native smoke test

    sh test.sh

The mock uses the exact symbol and matching/nonmatching build IDs;
it is not a test of the LG audio engine.

## ARM build

Use a compatible soft-float ARM toolchain, not armhf:

    arm-linux-gnueabi-g++ -std=c++11 -O2 -Wall -Wextra -Werror \
        -shared -fPIC -fvisibility=hidden -Wl,--no-undefined \
        immersive-enum.cpp -o libdtsx-immersive-enum.so -ldl

Check ELF flags, exported symbols, GLIBC/GLIBCXX versions against the
target before deployment. No automatic installation is provided.

## Limits

The new enum is not a new DSP format. The inspected Atmos conditions
compare against 1, including the mode selector. That does not prove all
consumers of the enum are safe. The original immersive setter can still
reapply sound processing. Do not send custom metadata or enable this
preload in a service until the differential tests and a controlled device
A/B have been reviewed. Keep existing preloads and a rollback path.
