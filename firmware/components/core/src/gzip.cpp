#include "pr/gzip.h"

namespace pr {

namespace {

// The header's flags (FTEXT, bit 0, says nothing that matters here).
constexpr uint8_t kHeaderCrc = 2, kExtra = 4, kName = 8, kComment = 16, kReserved = 0xe0;
constexpr size_t kHeader = 10, kTrailer = 8;

uint32_t le32(const uint8_t* p) {
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}

// Steps over a field that ends with a zero; false if the zero is not there.
bool skipZeroEnded(const uint8_t*& p, const uint8_t* end) {
    while (p < end && *p) ++p;
    if (p == end) return false;
    ++p;
    return true;
}

}  // namespace

bool gzipMember(const uint8_t* data, size_t len, GzipMember& out) {
    if (len < kHeader + kTrailer || data[0] != 0x1f || data[1] != 0x8b || data[2] != 8) return false;
    const uint8_t flags = data[3];
    if (flags & kReserved) return false;  // a format newer than this
    const uint8_t* p = data + kHeader;
    const uint8_t* const end = data + len - kTrailer;  // the header's fields and the deflated bytes stop here
    if (flags & kExtra) {
        if (end - p < 2) return false;
        const size_t extra = size_t(p[0]) | size_t(p[1]) << 8;
        p += 2;
        if (size_t(end - p) < extra) return false;
        p += extra;
    }
    if ((flags & kName) && !skipZeroEnded(p, end)) return false;
    if ((flags & kComment) && !skipZeroEnded(p, end)) return false;
    if (flags & kHeaderCrc) {
        if (end - p < 2) return false;
        p += 2;  // not checked: the trailer's checksum covers what counts
    }
    if (p == end) return false;  // even an empty stream takes a few bytes
    out.deflated = p;
    out.deflatedLen = size_t(end - p);
    out.crc = le32(end);
    out.size = le32(end + 4);
    return true;
}

}  // namespace pr
