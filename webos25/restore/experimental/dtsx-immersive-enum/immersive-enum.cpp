#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <link.h>
#include <string>

namespace {
using Convert = int (*)(const std::string &);
constexpr int dtsx = 2;
constexpr unsigned char build_id[] = {
    0xac, 0x04, 0xd6, 0xf3, 0xfd, 0x00, 0xa1, 0xb3, 0x29, 0xd0,
    0x1d, 0xc6, 0xdc, 0xb8, 0xd4, 0x13, 0x25, 0x2a, 0xcf, 0x66
};

int match_image(dl_phdr_info *info, size_t, void *data)
{
    if (info->dlpi_addr != *static_cast<ElfW(Addr) *>(data))
        return 0;
    for (unsigned i = 0; i < info->dlpi_phnum; ++i) {
        const auto &ph = info->dlpi_phdr[i];
        if (ph.p_type != PT_NOTE)
            continue;
        auto p = reinterpret_cast<const unsigned char *>(info->dlpi_addr + ph.p_vaddr);
        size_t left = ph.p_filesz;
        while (left >= sizeof(ElfW(Nhdr))) {
            ElfW(Nhdr) note;
            std::memcpy(&note, p, sizeof(note));
            p += sizeof(note);
            left -= sizeof(note);
            if (note.n_namesz > left || note.n_descsz > left)
                break;
            const size_t name = (static_cast<size_t>(note.n_namesz) + 3u) & ~size_t(3);
            const size_t desc = (static_cast<size_t>(note.n_descsz) + 3u) & ~size_t(3);
            if (name > left || desc > left - name)
                break;
            if (note.n_type == NT_GNU_BUILD_ID && note.n_namesz == 4 &&
                note.n_descsz == sizeof(build_id) && !std::memcmp(p, "GNU", 4) &&
                !std::memcmp(p + name, build_id, sizeof(build_id)))
                return 1;
            p += name + desc;
            left -= name + desc;
        }
    }
    return 0;
}

struct Native {
    Convert convert;
    bool supported;
    Native()
    {
        void *symbol = dlsym(RTLD_NEXT,
            "_ZN6aal_se29ConvertImmersiveInfoStrToEnumERKNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEEE");
        if (!symbol)
            std::abort();
        convert = reinterpret_cast<Convert>(symbol);
        Dl_info info{};
        supported = false;
        if (dladdr(symbol, &info)) {
            auto base = reinterpret_cast<ElfW(Addr)>(info.dli_fbase);
            supported = dl_iterate_phdr(match_image, &base) == 1;
        }
    }
};
}

namespace aal_se {
__attribute__((visibility("default")))
int ConvertImmersiveInfoStrToEnum(const std::string &value)
{
    static const Native native;
    if (native.supported && value == "dtsx")
        return dtsx;
    return native.convert(value);
}
}
