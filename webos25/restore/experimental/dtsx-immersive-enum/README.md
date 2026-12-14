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

## Differential mode-selector test

`check-immersive-mode.py` loads the original ELF PT_LOAD segments into
Unicorn and executes GetSoundEngineMode at 0x11b55c plus its five local
helpers through their relocated PLT entries. Only external logging and
its context are mocked. An unexpected instruction address, non-stack
write, failed return, or NONE/DTSX difference fails the test.

On WSL, install Unicorn 2 in a virtual environment:

    python3 -m venv /tmp/dtsx-enum-venv
    /tmp/dtsx-enum-venv/bin/pip install 'unicorn>=2,<3'
    /tmp/dtsx-enum-venv/bin/python check-immersive-mode.py /path/to/libaudio-adaptation-layer-soundengine.so.1.0.0 --quick
    /tmp/dtsx-enum-venv/bin/python check-immersive-mode.py /path/to/libaudio-adaptation-layer-soundengine.so.1.0.0

Reference result from a separate local C register-machine translation of
the decoded instructions: 16,384 cases, 49,152 calls, zero NONE/DTSX
differences, 872 Atmos return-value differences, return values 1, 2, 4.
The reference is not independent CPU emulation. The user reported a successful Unicorn run on WSL: 16,384 cases,
49,152 calls, zero NONE/DTSX mismatches, 872 Atmos return differences,
and modes [1, 2, 4]. The reported command included --quick, which is
inconsistent with the reduced matrix in this revision. Treat the output
as a user-reported run, not verification of this exact script revision.
The native mock test was independently rerun successfully.
No ARM build or on-device test has been performed.

The matrix covers eight selected scalar configurations, all combinations
of ten boolean arguments, and two logging levels. It is not exhaustive
over all enum values or callers. It does not execute setImmersiveInfo,
the remaining sound-engine operations, the UMI path, or real hardware.

## Differential setter / DAP dispatcher test

    /tmp/dtsx-enum-venv/bin/python check-immersive-setter.py /path/to/libaudio-adaptation-layer-soundengine.so.1.0.0

Runs the original AalSeBase::setImmersiveInfo (0x6ea4c) and
_setDAP_SurroundForAtmosContents (0x68fa8). The conversion, mode
reapplication, PSW, non-Atmos DAP defaults and seven Atmos DAP driver
calls are mocked at their relocated call boundaries. The test checks
the initialized/uninitialized paths, DAP enable and mode combinations,
prior enum values, logging levels, and injected downstream failures.
It compares return values, call sequence and arguments (excluding
diagnostic log content), instruction paths, write footprints and
object state except the intended enum field. The Atmos control must
change call sequences. The mock is not a real SoundEngine instance.

The setter harness has not yet run under Unicorn in the analysis
environment. It does not prove equivalence inside the mocked callees
or actual DSP/eARC behavior. The original mode selector is tested
separately; no production changes or device deployment are included.
