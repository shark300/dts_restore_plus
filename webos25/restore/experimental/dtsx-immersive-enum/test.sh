#!/bin/sh
set -eu
cd "$(dirname "$0")"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
cxx=${CXX:-c++}
cat > "$work/mock.cpp" <<'CPP'
#include <string>
namespace aal_se {
int ConvertImmersiveInfoStrToEnum(const std::string &value)
{
    return value == "atmos" ? 1 : value == "other" ? 7 : 0;
}
}
extern "C" int convert(const std::string &value)
{
    return aal_se::ConvertImmersiveInfoStrToEnum(value);
}
CPP
cat > "$work/main.cpp" <<'CPP'
#include <cassert>
#include <string>
extern "C" int convert(const std::string &);
int main(int argc, char **)
{
    assert(convert("none") == 0);
    assert(convert("atmos") == 1);
    assert(convert("other") == 7);
    assert(convert("DTSX") == 0);
    assert(convert(std::string("dtsx\0x", 6)) == 0);
    assert(convert("dtsx") == (argc == 2 ? 2 : 0));
}
CPP
"$cxx" -std=c++11 -O2 -Wall -Wextra -Werror -shared -fPIC -fvisibility=hidden \
    immersive-enum.cpp -o "$work/preload.so" -ldl
for id in ac04d6f3fd00a1b329d01dc6dcb8d413252acf66 0123456789012345678901234567890123456789; do
    "$cxx" -std=c++11 -O2 -Wall -Wextra -Werror -shared -fPIC \
        "-Wl,--build-id=0x$id" "$work/mock.cpp" -o "$work/libmock.so"
    "$cxx" -std=c++11 -Wall -Wextra -Werror "$work/main.cpp" \
        -L"$work" -lmock -Wl,-rpath,"$work" -o "$work/main"
    "$work/main"
    if [ "$id" = ac04d6f3fd00a1b329d01dc6dcb8d413252acf66 ]; then
        LD_PRELOAD="$work/preload.so" "$work/main" enabled
    else
        LD_PRELOAD="$work/preload.so" "$work/main"
    fi
done
echo 'PASS: DTS:X conversion, native forwarding, unsupported build ID'
