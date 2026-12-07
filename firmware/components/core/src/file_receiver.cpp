#include "pr/file_receiver.h"

#include <cstdio>
#include <cstring>

namespace pr {

using proto::FileStatus;

namespace {

void copyName(char* out, const char* name) {
    std::snprintf(out, proto::kFileNameField + 1, "%s", name);
}

constexpr size_t kPartNameCap = proto::kFileNameField + 6;  // name + ".part"

}  // namespace

FileReceiver::FileReceiver(uint8_t* buffer, uint32_t capacity) : buf_(buffer), cap_(capacity / kBlock * kBlock) {}

void FileReceiver::partName(char* out, size_t cap) const {
    std::snprintf(out, cap, "%s.part", name_);
}

// ------------------------------------------------------------ Bluetooth ----

FileReceiver::Next FileReceiver::begin(const char* name, uint32_t size, uint32_t crc) {
    Request r;
    copyName(r.name, name);
    r.size = size;
    r.crc = crc;
    r.verdict = proto::plainFileName(name) ? FileStatus::Receiving : FileStatus::BadName;
    return request(r);
}

FileReceiver::Next FileReceiver::refuse(const char* name, uint32_t size, FileStatus why) {
    Request r;
    copyName(r.name, name);
    r.size = size;
    r.verdict = why;
    return request(r);
}

FileReceiver::Next FileReceiver::cancel() {
    Request r;
    r.cancel = true;
    return request(r);
}

FileReceiver::Next FileReceiver::request(const Request& r) {
    std::lock_guard<std::mutex> lock(mutex_);
    Next n;
    const auto sameFile = [&r](const char* name, uint32_t size, uint32_t crc) {
        return !std::strcmp(name, r.name) && size == r.size && crc == r.crc;
    };
    const bool wanted = !r.cancel && r.verdict == FileStatus::Receiving;
    // A file announced and not ready yet: waiting for work(), or being prepared by it.
    const bool beginOnItsWay = (pending_ || phase_ == Phase::Waiting) && !request_.cancel &&
                               request_.verdict == FileStatus::Receiving;
    if (wanted && !pending_ && phase_ == Phase::Receiving && sameFile(name_, size_, crc_)) {
        n.tellPhone = true;  // the same file after a pause: it goes on from `next`
        return n;
    }
    if (wanted && beginOnItsWay && sameFile(request_.name, request_.size, request_.crc)) {
        return n;  // the answer comes once the file is prepared
    }
    if (r.cancel && !pending_ && (phase_ == Phase::Idle || phase_ == Phase::Finished)) {
        n.tellPhone = true;  // nothing to stop: the phone hears how things stand
        return n;
    }
    Request next = r;
    if (r.cancel && beginOnItsWay) {  // stopped before it started: the report names it
        copyName(next.name, request_.name);
        next.size = request_.size;
    }
    request_ = next;
    pending_ = true;
    phase_ = Phase::Waiting;
    strayTold_ = false;
    n.wakeWriter = true;
    return n;
}

FileReceiver::Next FileReceiver::data(uint32_t offset, const uint8_t* bytes, uint32_t len) {
    std::lock_guard<std::mutex> lock(mutex_);
    Next n;
    if (phase_ != Phase::Receiving) {
        // A file the device is not receiving (it restarted, or the transfer
        // ended): the phone is told once, and announces it again.
        if (phase_ != Phase::Waiting && !strayTold_) {
            strayTold_ = true;
            n.tellPhone = true;
        }
        return n;
    }
    if (offset < next_) {  // sent twice: only what follows on is new
        const uint32_t seen = next_ - offset;
        if (seen >= len) return n;
        offset = next_;
        bytes += seen;
        len -= seen;
    }
    if (offset != next_ || len > size_ - next_ || next_ - written_ + len > cap_) {
        // A piece went missing (or the phone went past the end of the file, or
        // of its window): everything is dropped until the missing one comes.
        if (!gapTold_) {
            gapTold_ = resendDue_ = true;
            n.tellPhone = true;
        }
        return n;
    }
    gapTold_ = false;
    const uint32_t at = next_ % cap_;
    const uint32_t first = len < cap_ - at ? len : cap_ - at;
    std::memcpy(buf_ + at, bytes, first);
    std::memcpy(buf_, bytes + first, len - first);
    next_ += len;
    // The writer has something to do when a block fills up, and at the end.
    n.wakeWriter = next_ / kBlock != (next_ - len) / kBlock || next_ == size_;
    return n;
}

bool FileReceiver::report(proto::FileStateMsg& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (phase_ == Phase::Waiting) return false;
    out = proto::FileStateMsg();
    copyName(out.name, name_);
    out.size = size_;
    out.next = next_;
    out.written = written_;
    out.window = cap_;
    if (phase_ == Phase::Idle) {
        out.status = FileStatus::Unknown;
    } else if (phase_ == Phase::Receiving) {
        out.status = resendDue_ ? FileStatus::Resend : FileStatus::Receiving;
        resendDue_ = false;
    } else {
        out.status = status_;
    }
    return true;
}

// ---------------------------------------------------------------- writer ----

bool FileReceiver::work(FileStore& store, bool& tellPhone) {
    tellPhone = false;
    Request r;
    bool took = false, closing = false;
    const uint8_t* block = nullptr;
    uint32_t len = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (pending_) {
            r = request_;
            pending_ = false;
            took = true;
        } else if (phase_ != Phase::Receiving) {
            return false;
        } else if (written_ == size_) {
            closing = true;
        } else {
            const uint32_t ready = next_ - written_;
            if (ready < kBlock && next_ != size_) return false;  // more pieces first
            block = buf_ + written_ % cap_;  // whole blocks until the last: never across the end of the buffer
            len = ready < kBlock ? ready : kBlock;
        }
    }
    tellPhone = true;  // whatever happens below, the phone hears about it

    if (took) {
        const bool wasOpen = open_;
        if (wasOpen) {  // what was being received goes
            store.close();
            char part[kPartNameCap];
            partName(part, sizeof part);
            store.remove(part);
            std::lock_guard<std::mutex> lock(mutex_);
            open_ = false;
        }
        if (!r.cancel) {
            prepare(store, r);
            return true;
        }
        std::lock_guard<std::mutex> lock(mutex_);
        if (r.name[0]) {  // a file announced and stopped before it started
            copyName(name_, r.name);
            size_ = r.size;
            next_ = written_ = 0;
        }
        // Nothing open and nothing announced: the file had just been finished, and stays.
        if (wasOpen || r.name[0]) status_ = FileStatus::Cancelled;
        if (!pending_) phase_ = Phase::Finished;
        return true;
    }

    if (closing) {
        finish(store);
        return true;
    }

    if (store.append(block, len)) {
        sum_ = proto::crc32(sum_, block, len);
        std::lock_guard<std::mutex> lock(mutex_);
        written_ += len;  // the phone may send that much more
        return true;
    }
    FileStatus why = FileStatus::NoCard;
    if (store.ready()) why = store.freeBytes() < len ? FileStatus::CardFull : FileStatus::WriteError;
    store.close();
    char part[kPartNameCap];
    partName(part, sizeof part);
    store.remove(part);
    std::lock_guard<std::mutex> lock(mutex_);
    open_ = false;
    status_ = why;
    if (!pending_) phase_ = Phase::Finished;
    return true;
}

void FileReceiver::prepare(FileStore& store, const Request& r) {
    FileStatus result = r.verdict;
    bool already = false;
    if (result == FileStatus::Receiving) {
        if (!store.ready()) {
            result = FileStatus::NoCard;
        } else if (!std::strcmp(r.name, doneName_) && r.size == doneSize_ && r.crc == doneCrc_ &&
                   store.sizeOf(r.name) == int64_t(r.size)) {
            result = FileStatus::Done;  // it arrived whole a moment ago, and it is still there
            already = true;
        } else {
            const uint64_t free = store.freeBytes();
            if (free != UINT64_MAX && free < uint64_t(r.size) + kSpareBytes) result = FileStatus::CardFull;
        }
    }
    bool opened = false;
    if (result == FileStatus::Receiving) {
        char part[kPartNameCap];
        std::snprintf(part, sizeof part, "%s.part", r.name);
        opened = store.create(part);
        if (!opened) result = store.ready() ? FileStatus::WriteError : FileStatus::NoCard;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    copyName(name_, r.name);
    size_ = r.size;
    crc_ = r.crc;
    next_ = written_ = already ? r.size : 0;
    sum_ = 0;
    resendDue_ = gapTold_ = false;
    open_ = opened;
    status_ = result;
    // A newer request may have come meanwhile: it is the next thing work() does.
    if (!pending_) phase_ = opened ? Phase::Receiving : Phase::Finished;
}

void FileReceiver::finish(FileStore& store) {
    char part[kPartNameCap];
    partName(part, sizeof part);
    FileStatus result = FileStatus::Done;
    if (!store.close()) result = FileStatus::WriteError;
    else if (sum_ != crc_) result = FileStatus::BadChecksum;
    else if (!store.replace(part, name_)) result = FileStatus::WriteError;
    if (result != FileStatus::Done) store.remove(part);
    std::lock_guard<std::mutex> lock(mutex_);
    open_ = false;
    status_ = result;
    if (result == FileStatus::Done) {
        copyName(doneName_, name_);
        doneSize_ = size_;
        doneCrc_ = crc_;
    }
    if (!pending_) phase_ = Phase::Finished;
}

// ---------------------------------------------------------------- others ----

bool FileReceiver::idle() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return !open_ && !pending_ && phase_ != Phase::Waiting;
}

FileReceiver::Progress FileReceiver::progress() const {
    std::lock_guard<std::mutex> lock(mutex_);
    Progress p;
    p.receiving = phase_ == Phase::Receiving;
    copyName(p.name, name_);
    p.size = size_;
    p.written = written_;
    p.crc = crc_;
    p.status = phase_ == Phase::Receiving ? FileStatus::Receiving
               : phase_ == Phase::Finished ? status_
                                           : FileStatus::Unknown;
    return p;
}

}  // namespace pr
