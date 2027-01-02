#!/usr/bin/env bash
# Run against LG GStreamer exported by build-demux.sh and the committed FEL
# binary. The fel-out reproducibility job verifies that binary independently.
set -euo pipefail

RESTORE="$(cd "$(dirname "$0")/../../.." && pwd)"
PREFIX="$(realpath "$1")"
DEMUX="$(realpath "$2")"

docker run --rm -i \
  -v "$PREFIX":/opt/gst:ro -v "$DEMUX":/demux:ro -v "$RESTORE":/restore:ro \
  debian:12-slim bash -euo pipefail -s <<'CONTAINER_EOF'
export DEBIAN_FRONTEND=noninteractive
SNAPSHOT=20250601T000000Z
rm -f /etc/apt/sources.list.d/debian.sources
printf 'deb [check-valid-until=no] http://snapshot.debian.org/archive/debian/%s bookworm main\n' "$SNAPSHOT" > /etc/apt/sources.list
printf 'Package: *\nPin: origin "snapshot.debian.org"\nPin-Priority: 1001\n' > /etc/apt/preferences.d/snapshot
dpkg --add-architecture armel
apt-get -o Acquire::Retries=5 update -qq
apt-get -o Acquire::Retries=5 -y -qq --allow-downgrades dist-upgrade >/dev/null
apt-get -o Acquire::Retries=5 install -y -qq --no-install-recommends \
  gcc libc6-dev gcc-arm-linux-gnueabi libc6-dev-armel-cross pkg-config python3 qemu-user \
  libglib2.0-dev:armel zlib1g:armel libbz2-1.0:armel >/dev/null
export PKG_CONFIG_LIBDIR=/opt/gst/lib/pkgconfig:/usr/lib/arm-linux-gnueabi/pkgconfig:/usr/share/pkgconfig
python3 /restore/src/test/mp4-p4/run-qemu.py \
  --sysroot /usr/arm-linux-gnueabi --gst-prefix /opt/gst --demux /demux \
  --library-path /usr/lib/arm-linux-gnueabi:/lib/arm-linux-gnueabi
CONTAINER_EOF
