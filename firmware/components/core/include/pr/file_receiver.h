// A file sent by the phone to the SD card, on the device's side.
//
// The bytes travel through a buffer: Bluetooth adds the pieces as they come
// (data), the task that writes to the card takes them out a block at a time
// (work). The phone may send as far as `written + window`, the window being
// the size of the buffer, so the buffer cannot overflow. A piece that does not
// follow on from the previous one is dropped, and the phone is told once to go
// back to the first byte missing. The file is written under another name
// (name + ".part") and takes its own only when it is complete and its checksum
// matches: an interrupted transfer leaves the card as it was.
//
// The platform moves the bytes and does the card work (FileStore); this class
// keeps the books, so that its rules run the same in the tests on the computer.
// begin, data, cancel and report may come from one task while work() runs in
// another: the card is written outside the lock, from the part of the buffer
// that data() does not touch.
#pragma once

#include <cstdint>
#include <mutex>

#include "pr/protocol.h"

namespace pr {

// The card operations the receiver needs, all inside the device's folder.
class FileStore {
public:
    virtual ~FileStore() = default;
    virtual bool ready() = 0;                                    // a card is there and readable
    virtual uint64_t freeBytes() = 0;                            // UINT64_MAX: not known
    virtual int64_t sizeOf(const char* name) = 0;                // -1: no such file
    virtual bool create(const char* name) = 0;                   // an empty file, replacing any with that name
    virtual bool append(const uint8_t* data, uint32_t len) = 0;  // to the file just created
    virtual bool close() = 0;                                    // false: what was written may not all be there
    virtual bool replace(const char* from, const char* to) = 0;  // `from` takes the name `to`
    virtual void remove(const char* name) = 0;
};

class FileReceiver {
public:
    static constexpr uint32_t kBlock = 16 * 1024;  // what goes to the card at once
    static constexpr uint32_t kSpareBytes = 64 * 1024;  // free space wanted beyond the file itself

    // `buffer` holds `capacity` bytes, a multiple of kBlock: the window the
    // phone is given. It must outlive the receiver.
    FileReceiver(uint8_t* buffer, uint32_t capacity);

    // What has to happen after a call from Bluetooth.
    struct Next {
        bool tellPhone = false;   // send a FileState (see report)
        bool wakeWriter = false;  // work() has something to do
    };
    // The phone announces a file. The same file announced again (after the
    // link dropped) goes on from where it got; another one replaces it.
    Next begin(const char* name, uint32_t size, uint32_t crc);
    Next data(uint32_t offset, const uint8_t* bytes, uint32_t len);
    Next cancel();
    // Turns a file down without looking at it (the card is busy): the phone is told why.
    Next refuse(const char* name, uint32_t size, proto::FileStatus why);

    // What to tell the phone now. False while an announced file is being
    // prepared: the phone waits for the answer before it sends anything.
    bool report(proto::FileStateMsg& out);

    // For the task that writes to the card: does the next thing waiting
    // (prepares an announced file, writes a block, finishes a complete file).
    // Returns false when there was nothing to do; `tellPhone` says whether the
    // phone should hear about what was done.
    bool work(FileStore& store, bool& tellPhone);

    // Nothing open on the card and nothing waiting: the card can be formatted or taken out.
    bool idle() const;

    struct Progress {
        bool receiving = false;
        char name[proto::kFileNameField + 1] = {};
        uint32_t size = 0;
        uint32_t written = 0;
        uint32_t crc = 0;  // the checksum announced: the file's own once the status is Done
        // How the last file ended (Done, BadChecksum, ...); Receiving while one
        // is coming, Unknown before the first. Unlike report(), reading it changes nothing.
        proto::FileStatus status = proto::FileStatus::Unknown;
    };
    Progress progress() const;

    uint32_t window() const { return cap_; }

private:
    enum class Phase : uint8_t { Idle, Waiting, Receiving, Finished };
    struct Request {
        bool cancel = false;
        char name[proto::kFileNameField + 1] = {};
        uint32_t size = 0, crc = 0;
        proto::FileStatus verdict = proto::FileStatus::Receiving;  // anything else: refused for this reason
    };
    Next request(const Request& r);
    void prepare(FileStore& store, const Request& r);
    void finish(FileStore& store);
    void partName(char* out, size_t cap) const;

    mutable std::mutex mutex_;
    uint8_t* buf_;
    uint32_t cap_;
    Phase phase_ = Phase::Idle;
    bool pending_ = false;  // `request_` waits for work()
    Request request_;
    proto::FileStatus status_ = proto::FileStatus::Unknown;  // once Finished
    char name_[proto::kFileNameField + 1] = {};
    uint32_t size_ = 0, crc_ = 0;
    uint32_t next_ = 0;      // bytes taken into the buffer
    uint32_t written_ = 0;   // bytes on the card (taken out of the buffer)
    uint32_t sum_ = 0;       // checksum of the bytes written; only work() touches it
    bool open_ = false;      // the partial file is open on the card
    bool resendDue_ = false; // the next report says Resend
    bool gapTold_ = false;   // the phone knows about the gap: no more notices until it is filled
    bool strayTold_ = false; // pieces came while nothing was being received, and the phone was told
    // The last file that arrived whole: announced again, it need not travel twice.
    char doneName_[proto::kFileNameField + 1] = {};
    uint32_t doneSize_ = 0, doneCrc_ = 0;
};

}  // namespace pr
