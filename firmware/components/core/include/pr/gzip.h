// Answers that come compressed. Asked with "Accept-Encoding: gzip", a server
// may send its answer as one gzip member (RFC 1952): a header, the deflated
// bytes, and a trailer with the checksum and the length of what they inflate
// to. The platform inflates them (the ESP32-S3 has an inflater in its ROM);
// this finds them and says what the result must be, so that these rules are
// tested on the computer too.
#pragma once

#include <cstddef>
#include <cstdint>

namespace pr {

struct GzipMember {
    const uint8_t* deflated = nullptr;  // a raw deflate stream
    size_t deflatedLen = 0;
    uint32_t crc = 0;   // CRC-32 of the inflated bytes
    uint32_t size = 0;  // how many they are (modulo 4 GB)
};

// Reads the one member that `data` holds. False if it is not gzip, uses a
// method other than deflate, or is cut short.
bool gzipMember(const uint8_t* data, size_t len, GzipMember& out);

}  // namespace pr
