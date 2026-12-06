// FileMapSource: a basemap read from a file through a small cache.
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "pr/basemap.h"

namespace pr {

namespace {

// Short reads (an index entry is 8 bytes) are widened to a whole block: the
// neighbours are wanted next, and a card reads 512 bytes at a time anyway.
constexpr uint32_t kBlock = 8192;
constexpr uint32_t kMaxPieces = 96;

FILE* asFile(void* f) { return static_cast<FILE*>(f); }

}  // namespace

FileMapSource::FileMapSource(uint32_t cacheBytes, uint32_t keepBytes) : cacheBytes_(cacheBytes), keepBytes_(keepBytes) {}

FileMapSource::~FileMapSource() {
    close();
}

bool FileMapSource::open(const char* path) {
    close();
    std::snprintf(path_, sizeof path_, "%s", path);
    return reopen();
}

bool FileMapSource::reopen() {
    if (file_) std::fclose(asFile(file_));
    file_ = nullptr;
    dropAll();
    size_ = 0;
    failed_ = true;
    if (!path_[0]) return false;
    FILE* f = std::fopen(path_, "rb");
    if (!f) return false;
    std::setvbuf(f, nullptr, _IONBF, 0);  // the cache below is the buffer
    long end = -1;
    if (std::fseek(f, 0, SEEK_END) == 0) end = std::ftell(f);
    if (end <= 0) {
        std::fclose(f);
        return false;
    }
    file_ = f;
    size_ = uint32_t(end);
    failed_ = false;
    return true;
}

void FileMapSource::close() {
    if (file_) std::fclose(asFile(file_));
    file_ = nullptr;
    dropAll();
    failed_ = true;
}

void FileMapSource::drop(size_t index) {
    Piece& p = pieces_[index];
    (p.kept ? kept_ : cached_) -= p.len;
    std::free(p.data);
    pieces_.erase(pieces_.begin() + long(index));
}

void FileMapSource::dropAll() {
    for (Piece& p : pieces_) std::free(p.data);
    pieces_.clear();
    cached_ = kept_ = 0;
}

FileMapSource::Piece* FileMapSource::find(uint32_t offset, uint32_t len) {
    for (Piece& p : pieces_) {
        if (offset >= p.offset && uint64_t(offset) + len <= uint64_t(p.offset) + p.len) return &p;
    }
    return nullptr;
}

FileMapSource::Piece* FileMapSource::load(uint32_t offset, uint32_t len, bool kept) {
    if (!file_ || failed_) return nullptr;
    // Make room first: the oldest ordinary pieces go. (The piece the caller
    // still holds is from the previous read, which by contract may go too.)
    if (!kept) {
        while (!pieces_.empty() && (cached_ + len > cacheBytes_ || pieces_.size() >= kMaxPieces)) {
            size_t oldest = pieces_.size();
            for (size_t i = 0; i < pieces_.size(); ++i) {
                if (pieces_[i].kept) continue;
                if (oldest == pieces_.size() || pieces_[i].stamp < pieces_[oldest].stamp) oldest = i;
            }
            if (oldest == pieces_.size()) break;  // only kept pieces left
            drop(oldest);
        }
    }
    uint8_t* data = static_cast<uint8_t*>(std::malloc(len));
    if (!data) return nullptr;
    ++fileReads_;
    fileBytes_ += len;
    if (std::fseek(asFile(file_), long(offset), SEEK_SET) != 0 || std::fread(data, 1, len, asFile(file_)) != len) {
        std::free(data);
        failed_ = true;  // the card is gone: stop asking
        return nullptr;
    }
    Piece p;
    p.offset = offset;
    p.len = len;
    p.data = data;
    p.kept = kept;
    p.stamp = ++clock_;
    (kept ? kept_ : cached_) += len;
    pieces_.push_back(p);
    return &pieces_.back();
}

const uint8_t* FileMapSource::read(uint32_t offset, uint32_t len) {
    if (len == 0 || uint64_t(offset) + len > size_) return nullptr;
    Piece* p = find(offset, len);
    if (!p) {
        uint32_t from = offset, n = len;
        if (len < kBlock) {
            from = offset - offset % kBlock;
            n = size_ - from < kBlock ? size_ - from : kBlock;
            if (uint64_t(offset) + len > uint64_t(from) + n) {  // straddles two blocks
                from = offset;
                n = len;
            }
        }
        p = load(from, n, false);
        if (!p) return nullptr;
    }
    p->stamp = ++clock_;
    return p->data + (offset - p->offset);
}

void FileMapSource::keep(uint32_t offset, uint32_t len) {
    if (len == 0 || uint64_t(offset) + len > size_ || kept_ + len > keepBytes_) return;
    if (Piece* p = find(offset, len)) {
        if (p->kept) return;
    }
    load(offset, len, true);
}

}  // namespace pr
