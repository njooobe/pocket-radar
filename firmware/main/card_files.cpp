// The SD card from the phone: files sent to it, and questions about it.
//
// One task does all the card work the phone asks for, one thing after the
// other: receiving a file (pr::FileReceiver keeps the books), reading the
// folder for CardInfo, removing a file, starting the installation of a
// firmware. Ejecting, mounting and formatting are done by the task that draws
// (main.cpp), which shares its bus with the card: this one only asks.
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <mutex>
#include <sys/stat.h>
#include <unistd.h>

#include "app.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pr/file_receiver.h"

namespace app {

namespace proto = pr::proto;

namespace {

constexpr char TAG[] = "cardfiles";
// What the phone may send ahead of what is on the card: four blocks of 16 KB,
// in PSRAM. At 100 KB/s that is over half a second of data, while writing a
// block takes a few hundredths.
constexpr uint32_t kWindow = 4 * pr::FileReceiver::kBlock;
// The link stays quick while pieces keep coming; a phone that stopped sending
// (left, or was closed) gets the usual pace back after this long.
constexpr uint32_t kQuietMs = 10000;

// Work for the task.
constexpr uint32_t kWork = 1, kInfo = 2, kDelete = 4, kInstall = 8;

void path(char* out, size_t cap, const char* name) {
    snprintf(out, cap, "%s/%s/%s", board::kSdRoot, kCardFolder, name);
}

// The device's folder on the card, as the receiver sees it. Every operation
// takes the card for itself (sdUse); if the card is unmounted under a file
// being written, the unmount hook closes it first (unmounting).
class CardStore : public pr::FileStore {
public:
    bool ready() override { return board::sdInfo().state == board::SdState::Mounted; }

    uint64_t freeBytes() override {
        uint32_t mb = 0;
        return board::sdFreeMb(mb) ? uint64_t(mb) << 20 : UINT64_MAX;
    }

    int64_t sizeOf(const char* name) override {
        char file[80];
        path(file, sizeof file, name);
        if (!board::sdUse()) return -1;
        struct stat info;
        const int64_t size = stat(file, &info) == 0 ? int64_t(info.st_size) : -1;
        board::sdDone();
        return size;
    }

    bool create(const char* name) override {
        char dir[64], file[80];
        snprintf(dir, sizeof dir, "%s/%s", board::kSdRoot, kCardFolder);
        path(file, sizeof file, name);
        if (!board::sdUse()) return false;
        mkdir(dir, 0777);  // gone after a format; already there otherwise, which is fine
        fd_ = open(file, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        board::sdDone();
        if (fd_ < 0) ESP_LOGW(TAG, "cannot create %s", file);
        return fd_ >= 0;
    }

    bool append(const uint8_t* data, uint32_t len) override {
        if (!board::sdUse()) return false;
        bool ok = fd_ >= 0;
        while (ok && len > 0) {
            const ssize_t n = write(fd_, data, len);
            ok = n > 0;
            if (ok) {
                data += n;
                len -= uint32_t(n);
            }
        }
        board::sdDone();
        return ok;
    }

    bool close() override {
        if (!board::sdUse()) return false;  // unmounted: the hook closed the file already
        const bool ok = fd_ >= 0 && ::close(fd_) == 0;
        fd_ = -1;
        board::sdDone();
        return ok;
    }

    bool replace(const char* from, const char* to) override {
        char src[80], dst[80];
        path(src, sizeof src, from);
        path(dst, sizeof dst, to);
        return cardSwapIn(src, dst);
    }

    void remove(const char* name) override {
        char file[80];
        path(file, sizeof file, name);
        if (!board::sdUse()) return;
        unlink(file);
        board::sdDone();
    }

    // The card is about to be unmounted: called with it held, from the board.
    void unmounting() {
        if (fd_ < 0) return;
        ::close(fd_);
        fd_ = -1;
    }

private:
    int fd_ = -1;
};

CardStore s_store;
pr::FileReceiver* s_rx = nullptr;
TaskHandle_t s_task = nullptr;

std::mutex s_mutex;  // the members below
proto::CardInfoMsg s_info;
char s_deleteName[proto::kFileNameField + 1] = {};
uint32_t s_lastPieceMs = 0;
// Speed, measured over the last few seconds. The mark is set by the first
// piece of a file: until then the receiver's count may still be the last file's.
bool s_rateMarked = false;
uint32_t s_rateMarkMs = 0, s_rateMarkBytes = 0, s_bytesPerSec = 0;

void wake(uint32_t what) {
    if (s_task) xTaskNotify(s_task, what, eSetBits);
}

void act(const pr::FileReceiver::Next& n) {
    if (n.wakeWriter) wake(kWork);
    if (n.tellPhone) bleFileState();
}

void collectInfo() {
    proto::CardInfoMsg c;
    const board::SdInfo sd = board::sdInfo();
    c.state = sd.state == board::SdState::Mounted      ? proto::CardState::Ready
              : sd.state == board::SdState::Unreadable ? proto::CardState::Unreadable
              : sd.ejected                             ? proto::CardState::Ejected
                                                       : proto::CardState::None;
    snprintf(c.firmware, sizeof c.firmware, "%s", updateWaiting());
    if (c.state == proto::CardState::Ready) {
        c.sizeMb = sd.sizeMb;
        uint32_t freeMb;
        if (board::sdFreeMb(freeMb)) c.freeMb = freeMb;
        char dir[64];
        snprintf(dir, sizeof dir, "%s/%s", board::kSdRoot, kCardFolder);
        if (board::sdUse()) {
            if (DIR* d = opendir(dir)) {
                while (dirent* e = readdir(d)) {
                    if (c.fileCount == proto::kCardFilesMax) break;
                    // Left out: a file still arriving (its .part goes when it is
                    // complete, or at the next start), and a name too long for
                    // the message, which the phone could not ask to delete.
                    const size_t len = strlen(e->d_name);
                    if (len > proto::kFileNameField || (len > 5 && !strcmp(e->d_name + len - 5, ".part"))) continue;
                    char file[336];
                    snprintf(file, sizeof file, "%s/%s", dir, e->d_name);
                    struct stat info;
                    if (stat(file, &info) != 0 || S_ISDIR(info.st_mode)) continue;
                    proto::CardFile& f = c.files[c.fileCount++];
                    memcpy(f.name, e->d_name, len + 1);
                    f.size = uint32_t(info.st_size);
                }
                closedir(d);
            }
            board::sdDone();
        }
    }
    dataCardChanged(c);
    std::lock_guard<std::mutex> lock(s_mutex);
    s_info = c;
}

void task(void*) {
    for (;;) {
        uint32_t what = 0;
        xTaskNotifyWait(0, UINT32_MAX, &what, portMAX_DELAY);
        bool cardChanged = what & kInfo;
        if (what & kDelete) {
            char name[proto::kFileNameField + 1];
            {
                std::lock_guard<std::mutex> lock(s_mutex);
                snprintf(name, sizeof name, "%s", s_deleteName);
            }
            if (!cardRemove(name)) ESP_LOGW(TAG, "%s: not removed (not there?)", name);
            cardChanged = true;
        }
        if (what & kInstall) {
            if (!updateStart()) ESP_LOGW(TAG, "nothing to install, or an installation is running already");
        }
        if (what & kWork) {
            const bool wasReceiving = s_rx->progress().receiving;
            bool tell = false;
            while (s_rx->work(s_store, tell)) {
                if (tell) bleFileState();
            }
            const pr::FileReceiver::Progress p = s_rx->progress();
            if (wasReceiving && !p.receiving) {  // done, failed or stopped: what is on the card changed
                cardChanged = true;
                if (p.status == proto::FileStatus::Done) dataRemember(p.name, p.size, p.crc);
                ESP_LOGI(TAG, "%s: %u of %u bytes, %s", p.name, unsigned(p.written), unsigned(p.size),
                         p.status == proto::FileStatus::Done ? "in place" : "not kept");
            }
        }
        if (cardChanged) {
            collectInfo();
            bleCardInfo();
        }
    }
}

}  // namespace

void cardFilesInit() {
    auto* buffer = static_cast<uint8_t*>(heap_caps_malloc(kWindow, MALLOC_CAP_SPIRAM));
    if (!buffer) {
        ESP_LOGE(TAG, "no memory for the file buffer: files from the phone are off");
        return;
    }
    s_rx = new pr::FileReceiver(buffer, kWindow);
    // Above the log copier (1), below the interface and the radios. The stack:
    // of 4096 bytes, 180 were left after looking at the card's files once
    // ("power stacks" tells), and a build with the card driver's detailed
    // log went past the end at every start.
    xTaskCreate(task, "cardfiles", 8192, nullptr, 2, &s_task);
    wake(kInfo);  // ready for the first question
}

void cardFileBegin(const proto::FileBeginMsg& f) {
    if (!s_rx) return;
    // An installation reads the card and then restarts; a format erases it.
    const bool busy = updatePercent() >= 0 || [] {
        std::lock_guard<std::mutex> lock(state().mutex);
        return state().cardRequest == CardRequest::Format || state().cardRequest == CardRequest::Eject;
    }();
    ESP_LOGI(TAG, "the phone sends %s, %u bytes%s", f.name, unsigned(f.size), busy ? ": busy, refused" : "");
    act(busy ? s_rx->refuse(f.name, f.size, proto::FileStatus::Busy) : s_rx->begin(f.name, f.size, f.crc));
    std::lock_guard<std::mutex> lock(s_mutex);
    s_lastPieceMs = nowMs();
    s_rateMarked = false;
    s_bytesPerSec = 0;
}

void cardFileData(uint32_t offset, const uint8_t* data, size_t len) {
    if (!s_rx) return;
    act(s_rx->data(offset, data, uint32_t(len)));
    const uint32_t now = nowMs();
    std::lock_guard<std::mutex> lock(s_mutex);
    s_lastPieceMs = now;
    const uint32_t written = s_rx->progress().written;
    if (!s_rateMarked || written < s_rateMarkBytes) {  // the first piece, or the file started again
        s_rateMarked = true;
        s_rateMarkMs = now;
        s_rateMarkBytes = written;
    } else if (now - s_rateMarkMs >= 2000) {
        s_bytesPerSec = uint32_t(uint64_t(written - s_rateMarkBytes) * 1000 / (now - s_rateMarkMs));
        s_rateMarkMs = now;
        s_rateMarkBytes = written;
    }
}

void cardAsk(const proto::CardAskMsg& a) {
    switch (a.action) {
        case proto::CardAction::Info:
            wake(kInfo);
            break;
        case proto::CardAction::Cancel:
            if (s_rx) act(s_rx->cancel());
            break;
        case proto::CardAction::Delete: {
            std::lock_guard<std::mutex> lock(s_mutex);
            snprintf(s_deleteName, sizeof s_deleteName, "%s", a.name);
            wake(kDelete);
            break;
        }
        case proto::CardAction::Format:
            ESP_LOGI(TAG, "the phone asks for a format");
            cardRequest(CardRequest::Format, 0);
            break;
        case proto::CardAction::Eject:
            cardRequest(CardRequest::Eject, 0);
            break;
        case proto::CardAction::Mount:
            cardRequest(CardRequest::Look, 0);
            break;
        case proto::CardAction::Install:
            wake(kInstall);
            break;
        case proto::CardAction::Download:
            ESP_LOGI(TAG, "the phone asks to download the files of the list");
            dataGetStart();  // FileState says how each file goes, and when there is none
            break;
        default:
            break;  // unknown: a newer app
    }
}

bool cardFileReport(proto::FileStateMsg& out) {
    return s_rx && s_rx->report(out);
}

void cardInfoGet(proto::CardInfoMsg& out) {
    std::lock_guard<std::mutex> lock(s_mutex);
    out = s_info;
}

void cardInfoChanged() {
    wake(kInfo);
}

bool cardFilesReceiving() {
    if (!s_rx || !s_rx->progress().receiving) return false;
    std::lock_guard<std::mutex> lock(s_mutex);
    return nowMs() - s_lastPieceMs < kQuietMs;
}

void cardFilesUnmounting() {
    s_store.unmounting();
}

bool cardFilesStop() {
    if (!s_rx || s_rx->idle()) return true;
    act(s_rx->cancel());
    for (int i = 0; i < 100 && !s_rx->idle(); ++i) vTaskDelay(pdMS_TO_TICKS(20));
    return s_rx->idle();
}

CardTransfer cardFilesProgress() {
    CardTransfer t;
    if (!s_rx) return t;
    const pr::FileReceiver::Progress p = s_rx->progress();
    t.active = p.receiving;
    snprintf(t.name, sizeof t.name, "%s", p.name);
    t.size = p.size;
    t.written = p.written;
    std::lock_guard<std::mutex> lock(s_mutex);
    t.bytesPerSec = s_bytesPerSec;
    t.quiet = nowMs() - s_lastPieceMs >= kQuietMs;
    return t;
}

}  // namespace app
