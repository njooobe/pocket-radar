// What lives on the SD card, all in one folder:
//
//   pocket-radar/basemap.prmap   a map with more detail than the one in flash
//   pocket-radar/log.txt         the warnings, kept across restarts
//   pocket-radar/firmware.bin    a new firmware to install (update.cpp)
//
// The device works the same without a card: everything here is optional.
#include <atomic>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include "app.h"
#include "board/board.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net/net.h"
#include "sdkconfig.h"

namespace app {

namespace {

constexpr char TAG[] = "card";
constexpr long kLogMaxBytes = 256 * 1024;   // then log.txt becomes log.old
constexpr uint32_t kLogEveryMs = 15000;

pr::FileMapSource* s_map = nullptr;
// The file arriving from the computer (cardFetch), touched only with the card
// held: if the card is unmounted meanwhile, the hook closes it first, so that
// nothing is left open on a card that is going away.
FILE* s_fetchFile = nullptr;

void path(char* out, size_t cap, const char* name) {
    snprintf(out, cap, "%s/%s%s%s", board::kSdRoot, kCardFolder, name[0] ? "/" : "", name);
}

// Called by the board just before the card is unmounted, with the card held.
void beforeUnmount() {
    if (s_map) s_map->close();
    if (s_fetchFile) {
        fclose(s_fetchFile);
        s_fetchFile = nullptr;
    }
    cardFilesUnmounting();
}

// Files left half written by a transfer that never ended (the device was
// switched off, or the card ejected halfway): nobody will finish them.
void removeLeftovers() {
    char dir[64];
    path(dir, sizeof dir, "");
    if (!board::sdUse()) return;
    if (DIR* d = opendir(dir)) {
        char doomed[4][96];  // whole paths
        const size_t dirLen = strlen(dir);
        int n = 0;
        while (dirent* e = readdir(d)) {
            const size_t len = strlen(e->d_name);
            if (n < 4 && len > 5 && dirLen + 1 + len < sizeof doomed[0] && !strcmp(e->d_name + len - 5, ".part")) {
                memcpy(doomed[n], dir, dirLen);
                doomed[n][dirLen] = '/';
                memcpy(doomed[n] + dirLen + 1, e->d_name, len + 1);
                ++n;
            }
        }
        closedir(d);
        for (int i = 0; i < n; ++i) {
            if (unlink(doomed[i]) == 0) ESP_LOGI(TAG, "removed %s, left by a transfer that never ended", doomed[i]);
        }
    }
    board::sdDone();
}

// Appends the warnings that arrived since the last time. With the card in use.
void appendLog(uint32_t& cursor, bool& headerDone) {
    char file[64], line[160];
    path(file, sizeof file, "");
    mkdir(file, 0777);  // fails when it is already there: fine
    path(file, sizeof file, "log.txt");
    struct stat info;
    if (stat(file, &info) == 0 && info.st_size > kLogMaxBytes) {
        char old[64];
        path(old, sizeof old, "log.old");
        unlink(old);
        rename(file, old);
    }
    FILE* f = fopen(file, "a");
    if (!f) return;
    if (!headerDone) {
        headerDone = true;
        fprintf(f, "---- start, firmware %s ----\n", version());
    }
    while (journalNext(cursor, line, sizeof line)) fprintf(f, "%s\n", line);
    fclose(f);
}

uint32_t s_logCursor = 0;   // the next journal entry to copy
bool s_logHeaderDone = false;

void logOnce() {
    if (!journalPending(s_logCursor) && s_logHeaderDone) return;
    if (!board::sdUse()) return;  // also what keeps two tasks from writing together
    appendLog(s_logCursor, s_logHeaderDone);
    board::sdDone();
}

void logTask(void*) {
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(kLogEveryMs));
        logOnce();
    }
}

}  // namespace

void cardLogNow() {
    logOnce();
}

void cardInit() {
    board::sdOnUnmount(beforeUnmount);
    board::sdMount();
    cardSweep();
    xTaskCreate(logTask, "cardlog", 4096, nullptr, 1, nullptr);
}

void cardSweep() {
    // Once a mount: on a card mounted for a while, a file ending in .part is
    // one being written right now (a "look" comes after every file swapped in).
    static uint32_t swept = 0;
    const uint32_t mount = board::sdInfo().mounts;
    if (mount == swept) return;
    swept = mount;
    removeLeftovers();
}

pr::MapSource* cardMapOpen() {
    if (board::sdInfo().state != board::SdState::Mounted) return nullptr;
    if (!s_map) s_map = new pr::FileMapSource();
    char file[64];
    path(file, sizeof file, "basemap.prmap");
    return s_map->open(file) ? s_map : nullptr;
}

bool cardMapFailed() {
    return s_map && s_map->failed();
}

bool cardSwapIn(const char* part, const char* file) {
    // The map in use may be the very file being replaced. The state is held,
    // so the interface (which draws under it) waits while the old file is let
    // go; and the card is held, so that it cannot be unmounted halfway.
    std::lock_guard<std::mutex> lock(state().mutex);
    if (!board::sdUse()) return false;
    if (s_map) s_map->close();
    unlink(file);
    const bool ok = rename(part, file) == 0;
    board::sdDone();
    askCard(CardRequest::Look);  // a new map, a new firmware: the task that draws takes them
    return ok;
}

void askCard(CardRequest request) {
    CardRequest& pending = state().cardRequest;
    if (pending == CardRequest::None || request != CardRequest::Look) pending = request;
}

bool cardRequest(CardRequest request, uint32_t waitMs) {
    {
        std::lock_guard<std::mutex> lock(state().mutex);
        askCard(request);
    }
    for (uint32_t waited = 0; waited < waitMs; waited += 50) {
        vTaskDelay(pdMS_TO_TICKS(50));
        std::lock_guard<std::mutex> lock(state().mutex);
        if (state().cardRequest == CardRequest::None) return true;
    }
    return waitMs == 0;
}

void cardMapStats(uint32_t& sizeBytes, uint32_t& reads, uint32_t& inMemory) {
    sizeBytes = s_map ? s_map->size() : 0;
    reads = s_map ? s_map->fileReads() : 0;
    inMemory = s_map ? s_map->bytesInMemory() : 0;
}

namespace {

struct FetchJob {
    uint32_t done = 0, total = 0, crc = 0;
    uint32_t lastPrintMs = 0;
    bool writeFailed = false;
    bool console = false;  // asked from the console: progress lines for the computer, messages there
};

// One download at a time, from the console or from the menu (the map). How far
// it got, for the screen.
std::atomic<bool> s_fetching{false};
std::atomic<uint32_t> s_fetchDone{0}, s_fetchTotal{0};
std::atomic<uint8_t> s_mapEnded{0};  // downloads of the map asked from the menu that ended...
std::atomic<bool> s_mapOk{false};    // ... and how the latest one went

// Takes the one place for a download: false when another one has it.
bool fetchClaim() {
    bool idle = false;
    if (!s_fetching.compare_exchange_strong(idle, true)) return false;
    s_fetchDone = 0;  // the screen must not show the previous one's progress
    s_fetchTotal = 0;
    return true;
}

// The end of a download of the map asked from the menu: the result first, so
// that whoever sees the new count sees how it went.
void mapEnded(bool ok) {
    s_mapOk = ok;
    ++s_mapEnded;
}

// Messages for whoever asked: the console, or the log when it was the menu.
void say(bool console, bool problem, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
void say(bool console, bool problem, const char* fmt, ...) {
    char line[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (console) printf("%s\n", line);
    else if (problem) ESP_LOGW(TAG, "%s", line);
    else ESP_LOGI(TAG, "%s", line);
}

bool fetchSink(void* ctx, const uint8_t* data, size_t len) {
    auto* job = static_cast<FetchJob*>(ctx);
    // The card is held while writing, so that it cannot be unmounted halfway.
    bool written = false;
    if (board::sdUse()) {
        written = s_fetchFile && fwrite(data, 1, len, s_fetchFile) == len;
        board::sdDone();
    }
    if (!written) {  // full, or the card went away (and the file with it)
        job->writeFailed = true;
        return false;
    }
    job->crc = esp_rom_crc32_le(job->crc, data, len);
    job->done += uint32_t(len);
    s_fetchDone = job->done;
    s_fetchTotal = job->total;
    if (job->console && nowMs() - job->lastPrintMs >= 1000) {  // a line a second: the computer shows the progress
        job->lastPrintMs = nowMs();
        printf("#PROGRESS %u\n", unsigned(job->done));
        fflush(stdout);
    }
    return true;
}

// Only plain names inside our folder: no path may lead elsewhere on the card.
bool plainName(const char* name) {
    if (!name[0] || strlen(name) > 40 || name[0] == '.') return false;
    for (const char* c = name; *c; ++c) {
        const bool ok = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '.' ||
                        *c == '-' || *c == '_';
        if (!ok) return false;
    }
    return true;
}

// The download itself, for the console and for the menu.
bool fetchToCard(const char* url, const char* name, const char* expectedCrcHex, bool console) {
    if (!plainName(name)) {
        say(console, true, "bad name: only letters, digits, dot and dash");
        return false;
    }
    if (!net::wifiState().connected) {
        say(console, true, "Wi-Fi is not connected: the file comes that way");
        return false;
    }
    char file[80], part[88];
    path(file, sizeof file, name);
    snprintf(part, sizeof part, "%s.part", file);

    // The download goes to a file of its own; the real one is replaced only
    // when everything arrived and the checksum matches.
    if (!board::sdUse()) {
        say(console, true, "no card mounted");
        return false;
    }
    char dir[64];
    path(dir, sizeof dir, "");
    mkdir(dir, 0777);
    s_fetchFile = fopen(part, "wb");
    if (s_fetchFile) setvbuf(s_fetchFile, nullptr, _IOFBF, 16 * 1024);
    const bool opened = s_fetchFile != nullptr;
    board::sdDone();
    if (!opened) {
        say(console, true, "cannot write to the card (locked? full?)");
        return false;
    }
    FetchJob job;
    job.console = console;
    const uint32_t t0 = nowMs();
    bool ok = net::download(url, fetchSink, &job, job.total);
    // Closing writes what is left in the buffer. If the card went away
    // meanwhile, the file was closed with it.
    if (board::sdUse()) {
        if (!s_fetchFile || fclose(s_fetchFile) != 0) job.writeFailed = true;
        s_fetchFile = nullptr;
        board::sdDone();
    } else {
        job.writeFailed = true;
    }
    if (job.writeFailed) {
        say(console, true, "writing to the card failed after %u bytes (full, or ejected?)", unsigned(job.done));
        ok = false;
    } else if (!ok) {
        say(console, true, "download stopped at %u of %u bytes", unsigned(job.done), unsigned(job.total));
    }
    if (ok && expectedCrcHex && expectedCrcHex[0]) {
        const uint32_t expected = uint32_t(strtoul(expectedCrcHex, nullptr, 16));
        if (expected != job.crc) {
            say(console, true, "the file that came is not the one sent (checksum %08x, expected %08x)", unsigned(job.crc),
                unsigned(expected));
            ok = false;
        }
    }
    if (!ok) {
        if (board::sdUse()) {
            unlink(part);
            board::sdDone();
        }
        return false;
    }
    ok = cardSwapIn(part, file);
    const uint32_t ms = nowMs() - t0;
    if (ok) {
        say(console, false, "%s: %u bytes in %u.%u s (%u KB/s)", name, unsigned(job.done), unsigned(ms / 1000),
            unsigned(ms % 1000 / 100), unsigned(job.done / (ms ? ms : 1)));
    } else {
        say(console, true, "cannot give the file its name");
    }
    return ok;
}

// The map from the menu: in a task of its own, the screen follows it.
void mapTask(void*) {
    mapEnded(fetchToCard(CONFIG_PR_MAP_URL, "basemap.prmap", CONFIG_PR_MAP_CRC32, false));
    s_fetching = false;  // after: the screen goes from the progress straight to how it went
    vTaskDelete(nullptr);
}

}  // namespace

bool cardFetch(const char* url, const char* name, const char* expectedCrcHex) {
    if (!fetchClaim()) {
        printf("a download is already running\n");
        return false;
    }
    const bool ok = fetchToCard(url, name, expectedCrcHex, true);
    s_fetching = false;
    return ok;
}

bool mapDownloadStart() {
    // (The menu offers it only when nothing is coming to the card: another
    // download can be there only if the computer asked for it that same moment.)
    if (!fetchClaim()) {
        ESP_LOGW(TAG, "the map: another download is running");
        mapEnded(false);
        return false;
    }
    // TLS needs room: as much as the task that fetches the aircraft.
    if (xTaskCreate(mapTask, "mapget", 8192, nullptr, 2, nullptr) != pdPASS) {
        ESP_LOGW(TAG, "the map: no memory to download it");
        mapEnded(false);
        s_fetching = false;
        return false;
    }
    return true;
}

MapDownload mapDownloadState() {
    // Read in the reverse of the order they are written (the result, the count,
    // then the end of the download): one seen over is also seen counted, with
    // its result, and the screen never shows it neither going nor gone.
    MapDownload d;
    d.active = s_fetching;
    d.ended = s_mapEnded;
    d.ok = s_mapOk;
    d.done = s_fetchDone;
    d.total = s_fetchTotal;
    return d;
}

bool cardRemove(const char* name) {
    if (!plainName(name)) return false;
    char file[80];
    path(file, sizeof file, name);
    // The map in use may be this very file: as in cardSwapIn.
    std::lock_guard<std::mutex> lock(state().mutex);
    if (!board::sdUse()) return false;
    if (s_map) s_map->close();
    const bool ok = unlink(file) == 0;
    board::sdDone();
    askCard(CardRequest::Look);
    return ok;
}

void cardList() {
    if (!board::sdUse()) {
        printf("no card mounted\n");
        return;
    }
    char dir[64];
    path(dir, sizeof dir, "");
    DIR* d = opendir(dir);
    if (!d) {
        printf("the folder %s on the card does not open (%s)\n", kCardFolder, strerror(errno));
    } else {
        int n = 0;
        while (dirent* e = readdir(d)) {
            char file[336];
            snprintf(file, sizeof file, "%s/%s", dir, e->d_name);
            struct stat info = {};
            stat(file, &info);
            printf("%10ld  %s\n", long(info.st_size), e->d_name);
            ++n;
        }
        closedir(d);
        if (n == 0) printf("the folder %s is empty\n", kCardFolder);
    }
    board::sdDone();
}

void cardPrintLog(int lines) {
    if (!board::sdUse()) {
        printf("no card mounted\n");
        return;
    }
    char file[64];
    path(file, sizeof file, "log.txt");
    FILE* f = fopen(file, "r");
    if (!f) {
        printf("no log on the card\n");
    } else {
        // The tail: roughly 100 bytes a line, then whole lines only.
        fseek(f, 0, SEEK_END);
        const long size = ftell(f), from = size - long(lines) * 100;
        fseek(f, from > 0 ? from : 0, SEEK_SET);
        char line[200];
        if (from > 0) fgets(line, sizeof line, f);  // the rest of a line cut in two
        while (fgets(line, sizeof line, f)) fputs(line, stdout);
        fclose(f);
    }
    board::sdDone();
}

}  // namespace app
