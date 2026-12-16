// TrophyNX save readers: raw DEFLATE (inflateRaw, include/save_formats.h). The decoder itself: inflate.h.
#include "inflate.h"

using namespace savefmt;

bool inflateRaw(const uint8_t* in, size_t inSize, std::vector<uint8_t>& out, size_t maxOut, std::string* error) {
    out.clear();
    Inflater f(in, inSize, maxOut, inSize * 4);
    bool ok = f.run();
    if (!ok && error) *error = f.err;
    if (ok) out.assign(f.ob, f.ob + f.on);
    return ok;
}
