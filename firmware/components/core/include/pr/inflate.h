// Inflates a raw deflate stream (RFC 1951) whose inflated size is known
// beforehand: the tiles of the relief are stored that way, a few kilobytes
// each. It is here, and not left to the platform as the gzip answers of the
// network are, because the relief is read by this portable part: the same
// code inflates it on the device, in the simulator and in the tests.
#pragma once

#include <cstddef>
#include <cstdint>

namespace pr {

// The codes of a stream are tables of a couple of kilobytes each: they live
// in the object, not on the stack of whoever inflates.
class Inflater {
public:
    // Writes at most `cap` bytes to `out`. Returns how many, or -1 if the
    // stream is damaged, cut short or longer than `cap`.
    long run(const uint8_t* in, size_t len, uint8_t* out, size_t cap);

private:
    // Nearly every symbol read has a short code: `fast` answers those from the
    // next kFast bits at once (the symbol, and its length << 9; 0 for a longer
    // code, which is then read a bit at a time).
    static constexpr int kFast = 9;
    // A canonical Huffman code: how many codes of each length, and the symbols
    // in the order of their codes.
    struct Code {
        uint16_t count[16];
        uint16_t symbol[288];
        uint16_t fast[1 << kFast];
    };
    struct Bits;
    static bool build(Code& c, const uint8_t* lengths, int n);
    static int decode(Bits& b, const Code& c);

    Code lit_, dist_, meta_;
    uint8_t lengths_[320];
};

}  // namespace pr
