#!/usr/bin/env python3
"""Check single-track profile 4 FEL in the ARM MP4 reader and FEL parser."""
import argparse
import os
from pathlib import Path
import shlex
import struct
import subprocess
import tempfile

RESTORE = Path(__file__).resolve().parents[3]
TEST = RESTORE / 'src/test'
START = b'\0\0\0\1'
RATE = 24


def words(*values):
    return struct.pack('>' + 'I' * len(values), *values)


def box(kind, data):
    return words(len(data) + 8) + kind + data


def access_units(film, rpu, missing=False):
    units = []
    for nal in film.split(START)[1:]:
        kind = nal[0] >> 1
        if kind == 35:
            units.append([])
        if kind == 62:
            nal = rpu
        if missing and len(units) == 7 and kind == 63 and nal[2] >> 1 <= 31:
            continue
        units[-1].append(nal)
    return units


def fixture(units):
    # Reuse the actual parameter sets of the synthetic 4K test film.
    sets = [next(n for n in units[0] if n[0] >> 1 == t) for t in (32, 33, 34)]
    sps = sets[1][2:].replace(b'\0\0\3', b'\0\0')
    # Profile/tier/level from the SPS, 4:2:0, 10-bit and four-byte NAL lengths.
    config = b'\1' + sps[1:13] + bytes.fromhex('f000fcfdfafa00000f03')
    for nal in sets:
        config += struct.pack('>BHH', 128 | (nal[0] >> 1), 1, len(nal)) + nal
    samples = [b''.join(words(len(n)) + n for n in unit) for unit in units]
    keys = [i + 1 for i, unit in enumerate(units) if any(16 <= n[0] >> 1 <= 23 for n in unit)]
    width, height = 3840, 2160
    count = len(samples)
    ftyp = box(b'ftyp', b'isom' + words(0) + b'isom')
    offsets, position = [], 0
    for sample in samples:
        offsets.append(position)
        position += len(sample)

    def moov(start):
        tkhd = words(7, 0, 0, 1, 0, count) + bytes(52) + words(width << 16, height << 16)
        mdhd = words(0, 0, 0, RATE, count, 0)
        hdlr = words(0, 0) + b'vide' + bytes(13)
        video = bytes(7) + b'\1' + bytes(16) + struct.pack('>HH', width, height) + bytes(50)
        video += box(b'hvcC', config)
        # Profile 4, level 6, BL/EL/RPU present, SDR-compatible single track.
        video += box(b'dvcC', bytes([1, 0, 4 << 1, 6 << 3 | 7, 2 << 4]) + bytes(19))
        tables = box(b'stsd', words(0, 1) + box(b'hev1', video))
        tables += box(b'stts', words(0, 1, count, 1))
        tables += box(b'stsc', words(0, 1, 1, 1, 1))
        tables += box(b'stsz', words(0, 0, count, *map(len, samples)))
        tables += box(b'stco', words(0, count, *(start + n for n in offsets)))
        tables += box(b'stss', words(0, len(keys), *keys))
        media = box(b'mdhd', mdhd) + box(b'hdlr', hdlr) + box(b'minf', box(b'stbl', tables))
        track = box(b'trak', box(b'tkhd', tkhd) + box(b'mdia', media))
        movie = box(b'mvhd', words(0, 0, 0, RATE, count) + bytes(80))
        return box(b'moov', movie + track)

    return ftyp + moov(len(ftyp) + len(moov(0)) + 8) + box(b'mdat', b''.join(samples)), samples


def records(path):
    data = []
    with path.open('rb') as stream:
        while line := stream.readline():
            pts, size = map(int, line.split())
            payload = stream.read(size)
            if len(payload) != size:
                raise RuntimeError('truncated probe output')
            data.append((pts, payload))
    return data


def check_converted(data, first, count):
    # The converter also emits hidden reference pictures and a final drain
    # picture. Only the made pictures carry the rewritten RPU.
    frames = []
    for pts, payload in data:
        nals = payload.split(START)[1:]
        if any(n[0] >> 1 == 63 for n in nals):
            raise RuntimeError('wrapped enhancement NAL was not converted')
        if not any(n[0] >> 1 == 62 for n in nals):
            continue
        layers = {(n[0] & 1) << 5 | n[1] >> 3 for n in nals if n[0] >> 1 <= 31}
        if not {0, 1} <= layers:
            raise RuntimeError('made picture lost a layer')
        frames.append((pts * RATE + 500_000_000) // 1_000_000_000)
    if sorted(frames) != list(range(first, count)):
        raise RuntimeError(f'wrong frame timestamps: {frames}')
    return frames


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sysroot', required=True, type=Path)
    parser.add_argument('--gst-prefix', required=True, type=Path)
    parser.add_argument('--cc', default='arm-linux-gnueabi-gcc')
    parser.add_argument('--pkg-config', default='pkg-config')
    parser.add_argument('--library-path', default='')
    parser.add_argument('--demux', type=Path, default=RESTORE / 'demux-out')
    parser.add_argument('--fel', type=Path, default=RESTORE / 'fel-out/libgstdovifel.so')
    args = parser.parse_args()
    prefix, root = args.gst_prefix.resolve(), args.sysroot.resolve()
    with tempfile.TemporaryDirectory(prefix='mp4-p4-') as directory:
        work = Path(directory)
        lib = work / 'lib'
        lib.mkdir()
        for path in (root / 'lib').iterdir():
            if path.name != 'firmware':
                (lib / path.name).symlink_to(path)
        (lib / 'firmware').mkdir()
        (lib / 'firmware/vdec.bin').write_text('vx_codec')
        gates = work / 'run/dts25'
        gates.mkdir(parents=True)
        (gates / 'fel.log').touch()
        plugins = work / 'plugins'
        plugins.mkdir()
        for plugin in (args.demux / 'libgstisomp4.so', args.demux / 'libgstvideoparsersbad.so',
                       prefix / 'lib/gstreamer-1.0/libgstcoreelements.so', args.fel):
            (plugins / plugin.name).symlink_to(plugin.resolve(strict=True))

        generator = work / 'rpu'
        subprocess.run(['cc', '-std=gnu11', '-O2', '-o', generator,
                        TEST / 'test-felshvc-p4.c', '-lm'], check=True)
        rpu = subprocess.check_output([generator, '--rpu'])
        assert rpu.startswith(START + b'\x7c\1')
        film = (TEST / 'dovifel/film.hevc').read_bytes()
        units = access_units(film, rpu[len(START):])
        original, samples = fixture(units)
        bad, _ = fixture(access_units(film, rpu[len(START):], missing=True))

        flags = subprocess.check_output([args.pkg_config, '--cflags', '--libs', 'gstreamer-1.0'], text=True)
        probe = work / 'probe'
        subprocess.run([args.cc, '-Wall', '-Wextra', '-Werror', '-o', probe,
                        TEST / 'mp4-p4/probe.c', *shlex.split(flags)], check=True)
        env = {k: v for k, v in os.environ.items() if not k.startswith('GST_')}
        env.update(GST_REGISTRY_FORK='no', GST_PLUGIN_SYSTEM_PATH_1_0='',
                   GST_PLUGIN_PATH_1_0=str(plugins), G_DEBUG='fatal-criticals')
        libraries = [str(prefix / 'lib'), str(root / 'lib'), str(root / 'usr/lib')]
        if args.library_path:
            libraries.append(args.library_path)
        qemu = ['qemu-arm', '-L', work, '-E', 'LD_LIBRARY_PATH=' + ':'.join(libraries)]
        full_frames = None
        for case, selection, p4, p7, seek, fail in (
                ('off', '', 0, 0, 0, False),
                ('P7 only', '7', 0, 1, 0, False),
                ('P4 only', '4', 1, 0, 0, False),
                ('both', '4 7', 1, 1, 0, False),
                ('seek', '4', 1, 0, 1000, False),
                ('missing EL', '4', 1, 0, 0, True)):
            (gates / 'fel-profiles').write_text(selection)
            (work / 'input.mp4').write_bytes(bad if fail else original)
            (work / 'out').unlink(missing_ok=True)
            env['GST_REGISTRY_1_0'] = str(work / (case + '.bin'))
            cmd = [*qemu, probe, 'input.mp4', 'out', str(p4), str(p7), str(seek)]
            result = subprocess.run(cmd, env=env, cwd=work, capture_output=True, text=True, timeout=40)
            if fail:
                if not result.returncode or 'profile 4 FEL:' not in result.stderr:
                    raise RuntimeError('missing EL did not cause P4 refusal\n' + result.stdout + result.stderr)
            else:
                if result.returncode:
                    raise RuntimeError(result.stdout + result.stderr)
                data = records(work / 'out')
                if not p4:
                    if [payload for _, payload in data] != samples:
                        raise RuntimeError('P4 off changed the MP4 payload')
                else:
                    frames = check_converted(data, seek * RATE // 1000, len(units))
                    if not seek:
                        if full_frames is not None and frames != full_frames:
                            raise RuntimeError('enabling P7 changed P4 picture order')
                        full_frames = frames
                    elif frames != [frame for frame in full_frames if frame >= RATE]:
                        raise RuntimeError('picture order differs after seek')
            print(f'PASS {case}')


if __name__ == '__main__':
    main()
