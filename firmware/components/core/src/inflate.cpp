#include "pr/inflate.h"

namespace pr {

// The stream, read a few bits at a time, the first bit of a byte lowest.
struct Inflater::Bits {
    const uint8_t* in;
    size_t len, pos = 0;
    uint32_t hold = 0;
    int held = 0;
    bool starved = false;  // more bits were asked than the stream has

    uint32_t take(int n) {
        while (held < n) {
            if (pos >= len) {
                starved = true;
                return 0;
            }
            hold |= uint32_t(in[pos++]) << held;
            held += 8;
        }
        const uint32_t v = hold & ((1u << n) - 1);
        hold >>= n;
        held -= n;
        return v;
    }
    // To the start of the next byte not yet used (a stored block starts there).
    // The bytes read ahead and not touched go back.
    void toByte() {
        pos -= size_t(held / 8);
        hold = 0;
        held = 0;
    }
};

// False for a set of lengths that is not a code (more codes than a length can hold).
bool Inflater::build(Code& c, const uint8_t* lengths, int n) {
    for (int i = 0; i < 16; ++i) c.count[i] = 0;
    for (int i = 0; i < n; ++i) ++c.count[lengths[i]];
    int left = 1;
    for (int len = 1; len < 16; ++len) {
        left = left * 2 - c.count[len];
        if (left < 0) return false;
    }
    uint16_t start[16];
    start[1] = 0;
    for (int len = 1; len < 15; ++len) start[len + 1] = uint16_t(start[len] + c.count[len]);
    for (int i = 0; i < n; ++i) {
        if (lengths[i]) c.symbol[start[lengths[i]]++] = uint16_t(i);
    }
    for (int i = 0; i < (1 << kFast); ++i) c.fast[i] = 0;
    int code = 0, index = 0;
    for (int len = 1; len <= kFast; ++len) {
        for (int k = 0; k < c.count[len]; ++k, ++code, ++index) {
            int rev = 0;  // the stream has a code's first bit lowest
            for (int bit = 0; bit < len; ++bit) rev |= ((code >> bit) & 1) << (len - 1 - bit);
            for (int at = rev; at < (1 << kFast); at += 1 << len) c.fast[at] = uint16_t(c.symbol[index] | len << 9);
        }
        code <<= 1;
    }
    return true;
}

// The next symbol, or -1 for bits that are no code. A stream that ends inside
// a code leaves `starved` set: whoever calls looks at it.
int Inflater::decode(Bits& b, const Code& c) {
    while (b.held < kFast && b.pos < b.len) {
        b.hold |= uint32_t(b.in[b.pos++]) << b.held;
        b.held += 8;
    }
    if (const uint16_t e = c.fast[b.hold & ((1 << kFast) - 1)]) {
        const int len = e >> 9;
        if (len > b.held) {
            b.starved = true;
            return -1;
        }
        b.hold >>= len;
        b.held -= len;
        return e & 511;
    }
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; ++len) {
        code |= int(b.take(1));
        const int count = c.count[len];
        if (code - count < first) return c.symbol[index + (code - first)];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    return -1;
}

namespace {

const uint16_t kLenBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27,
                               31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const uint8_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const uint16_t kDistBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
                                257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
const uint8_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

}  // namespace

long Inflater::run(const uint8_t* in, size_t len, uint8_t* out, size_t cap) {
    Bits b{in, len};
    size_t n = 0;
    bool last = false;
    while (!last) {
        last = b.take(1) != 0;
        const uint32_t type = b.take(2);
        if (b.starved || type == 3) return -1;
        if (type == 0) {  // stored: its length, the same with every bit turned, the bytes
            b.toByte();
            if (b.pos + 4 > len) return -1;
            const uint32_t size = in[b.pos] | uint32_t(in[b.pos + 1]) << 8;
            if ((size ^ (in[b.pos + 2] | uint32_t(in[b.pos + 3]) << 8)) != 0xFFFF) return -1;
            b.pos += 4;
            if (b.pos + size > len || n + size > cap) return -1;
            for (uint32_t i = 0; i < size; ++i) out[n++] = in[b.pos++];
            continue;
        }
        if (type == 1) {  // the code the format fixes
            for (int i = 0; i < 288; ++i) lengths_[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            build(lit_, lengths_, 288);
            for (int i = 0; i < 30; ++i) lengths_[i] = 5;
            build(dist_, lengths_, 30);
        } else {  // a code of its own, itself written with a code
            const int nLit = int(b.take(5)) + 257, nDist = int(b.take(5)) + 1, nCode = int(b.take(4)) + 4;
            if (b.starved || nLit > 286 || nDist > 30) return -1;
            static const uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            for (int i = 0; i < 19; ++i) lengths_[i] = 0;
            for (int i = 0; i < nCode; ++i) lengths_[kOrder[i]] = uint8_t(b.take(3));
            if (b.starved || !build(meta_, lengths_, 19)) return -1;
            int i = 0;
            while (i < nLit + nDist) {
                const int sym = decode(b, meta_);
                if (sym < 0 || b.starved) return -1;
                if (sym < 16) {
                    lengths_[i++] = uint8_t(sym);
                    continue;
                }
                uint8_t value = 0;
                int repeat;
                if (sym == 16) {
                    if (i == 0) return -1;
                    value = lengths_[i - 1];
                    repeat = 3 + int(b.take(2));
                } else if (sym == 17) {
                    repeat = 3 + int(b.take(3));
                } else {
                    repeat = 11 + int(b.take(7));
                }
                if (b.starved || i + repeat > nLit + nDist) return -1;
                while (repeat--) lengths_[i++] = value;
            }
            if (!build(lit_, lengths_, nLit) || !build(dist_, lengths_ + nLit, nDist)) return -1;
        }
        for (;;) {
            const int sym = decode(b, lit_);
            if (sym < 0 || b.starved) return -1;
            if (sym < 256) {
                if (n >= cap) return -1;
                out[n++] = uint8_t(sym);
            } else if (sym == 256) {
                break;
            } else {
                if (sym > 285) return -1;
                const size_t run = kLenBase[sym - 257] + b.take(kLenExtra[sym - 257]);
                const int d = decode(b, dist_);
                if (d < 0 || d > 29 || b.starved) return -1;
                const size_t back = kDistBase[d] + b.take(kDistExtra[d]);
                if (b.starved || back > n || n + run > cap) return -1;
                for (size_t i = 0; i < run; ++i, ++n) out[n] = out[n - back];
            }
        }
    }
    return long(n);
}

}  // namespace pr
