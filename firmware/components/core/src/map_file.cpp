// FileMapSource: a basemap read from a file through a small cache.
//
// The file is read with open/read and not with the C streams: an unbuffered
// stream asks the card for one byte at a time (opening the 22 MB map took
// eleven seconds that way), and a buffered one copies everything twice.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

#include "pr/basemap.h"

namespace pr {

namespace {

// Short reads (an index entry is 8 bytes) are widened to a whole block, or to
// two when they cross from one into the next: the neighbours are wanted next,
// and a card reads 512 bytes at a time anyway. So no piece is smaller than a
// block, but the file's last: on the device small pieces would come out of
// the internal memory, which is the scarce one, and a file of many small
// tiles (the relief) would have dozens of them.
constexpr uint32_t kBlock = 8192;
constexpr uint32_t kMaxPieces = 96;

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
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
    dropAll();
    size_ = 0;
    failed_ = true;
    if (!path_[0]) return false;
    const int fd = ::open(path_, O_RDONLY);
    if (fd < 0) return false;
    const off_t end = ::lseek(fd, 0, SEEK_END);
    if (end <= 0) {
        ::close(fd);
        return false;
    }
    fd_ = fd;
    size_ = uint32_t(end);
    failed_ = false;
    return true;
}

void FileMapSource::close() {
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
    dropAll();
    failed_ = true;
}

bool FileMapSource::readAt(uint32_t offset, uint8_t* data, uint32_t len) {
    if (::lseek(fd_, off_t(offset), SEEK_SET) != off_t(offset)) return false;
    uint32_t got = 0;
    while (got < len) {
        const ssize_t n = ::read(fd_, data + got, len - got);
        if (n <= 0) return false;
        got += uint32_t(n);
    }
    return true;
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
    if (fd_ < 0 || failed_) return nullptr;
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
    // A second try before giving up: on wires this long a read can go wrong once.
    if (!readAt(offset, data, len) && !readAt(offset, data, len)) {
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
            const uint32_t blocks = uint64_t(offset) + len > uint64_t(from) + kBlock ? 2 * kBlock : kBlock;
            n = size_ - from < blocks ? size_ - from : blocks;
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
