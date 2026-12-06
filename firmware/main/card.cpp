// What lives on the SD card, all in one folder:
//
//   pocket-radar/basemap.prmap   a map with more detail than the one in flash
//   pocket-radar/log.txt         the warnings, kept across restarts
//   pocket-radar/firmware.bin    a new firmware to install (update.cpp)
//
// The device works the same without a card: everything here is optional.
#include <cerrno>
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

namespace app {

namespace {

constexpr char TAG[] = "card";
constexpr long kLogMaxBytes = 256 * 1024;   // then log.txt becomes log.old
constexpr uint32_t kLogEveryMs = 15000;

pr::FileMapSource* s_map = nullptr;

void path(char* out, size_t cap, const char* name) {
    snprintf(out, cap, "%s/%s%s%s", board::kSdRoot, kCardFolder, name[0] ? "/" : "", name);
}

// Called by the board just before the card is unmounted, with the card held.
void beforeUnmount() {
    if (s_map) s_map->close();
    cardFilesUnmounting();
}

// Files left half written by a transfer that never ended (the device was
// switched off): nobody will finish them.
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
        fprintf(f, "---- avvio, firmware %s ----\n", version());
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
    removeLeftovers();
    xTaskCreate(logTask, "cardlog", 4096, nullptr, 1, nullptr);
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

void cardMapClose() {
    if (s_map) s_map->close();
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
    FILE* file = nullptr;
    uint32_t done = 0, total = 0, crc = 0;
    uint32_t lastPrintMs = 0;
    bool writeFailed = false;
};

bool fetchSink(void* ctx, const uint8_t* data, size_t len) {
    auto* job = static_cast<FetchJob*>(ctx);
    if (fwrite(data, 1, len, job->file) != len) {
        job->writeFailed = true;
        return false;
    }
    job->crc = esp_rom_crc32_le(job->crc, data, len);
    job->done += uint32_t(len);
    if (nowMs() - job->lastPrintMs >= 1000) {  // a line a second: the computer shows the progress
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

}  // namespace

bool cardFetch(const char* url, const char* name, const char* expectedCrcHex) {
    if (!plainName(name)) {
        printf("nome non valido: solo lettere, cifre, punto, trattino\n");
        return false;
    }
    if (!net::wifiState().connected) {
        printf("il Wi-Fi non è collegato: il file arriva da lì\n");
        return false;
    }
    char file[80], part[88];
    path(file, sizeof file, name);
    snprintf(part, sizeof part, "%s.part", file);

    // The download goes to a file of its own; the real one is replaced only
    // when everything arrived and the checksum matches.
    if (!board::sdUse()) {
        printf("nessuna scheda montata\n");
        return false;
    }
    char dir[64];
    path(dir, sizeof dir, "");
    mkdir(dir, 0777);
    FetchJob job;
    job.file = fopen(part, "wb");
    board::sdDone();
    if (!job.file) {
        printf("non riesco a scrivere sulla scheda (protetta? piena?)\n");
        return false;
    }
    setvbuf(job.file, nullptr, _IOFBF, 16 * 1024);
    const uint32_t t0 = nowMs();
    bool ok = net::download(url, fetchSink, &job, job.total);
    if (fclose(job.file) != 0) job.writeFailed = true;
    if (job.writeFailed) {
        printf("scrittura sulla scheda fallita dopo %u byte (piena?)\n", unsigned(job.done));
        ok = false;
    } else if (!ok) {
        printf("scaricamento interrotto a %u di %u byte\n", unsigned(job.done), unsigned(job.total));
    }
    if (ok && expectedCrcHex && expectedCrcHex[0]) {
        const uint32_t expected = uint32_t(strtoul(expectedCrcHex, nullptr, 16));
        if (expected != job.crc) {
            printf("il file arrivato non è quello spedito (somma %08x, attesa %08x)\n", unsigned(job.crc), unsigned(expected));
            ok = false;
        }
    }
    if (!ok) {
        unlink(part);
        return false;
    }

    // Swap it in. The map may be the very file being replaced: the interface
    // waits (it draws under this mutex) while the old file is closed and removed.
    {
        std::lock_guard<std::mutex> lock(state().mutex);
        if (s_map) s_map->close();
        unlink(file);
        ok = rename(part, file) == 0;
        askCard(CardRequest::Look);  // the task that draws looks at the card again
    }
    const uint32_t ms = nowMs() - t0;
    if (ok) {
        printf("%s: %u byte in %u.%u s (%u KB/s)\n", name, unsigned(job.done), unsigned(ms / 1000), unsigned(ms % 1000 / 100),
               unsigned(job.done / (ms ? ms : 1)));
    } else {
        printf("non riesco a dare al file il suo nome\n");
    }
    return ok;
}

bool cardRemove(const char* name) {
    if (!plainName(name)) return false;
    char file[80];
    path(file, sizeof file, name);
    std::lock_guard<std::mutex> lock(state().mutex);
    if (s_map) s_map->close();
    const bool ok = unlink(file) == 0;
    askCard(CardRequest::Look);
    return ok;
}

void cardList() {
    if (!board::sdUse()) {
        printf("nessuna scheda montata\n");
        return;
    }
    char dir[64];
    path(dir, sizeof dir, "");
    DIR* d = opendir(dir);
    if (!d) {
        printf("la cartella %s sulla scheda non si apre (%s)\n", kCardFolder, strerror(errno));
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
        if (n == 0) printf("la cartella %s è vuota\n", kCardFolder);
    }
    board::sdDone();
}

void cardPrintLog(int lines) {
    if (!board::sdUse()) {
        printf("nessuna scheda montata\n");
        return;
    }
    char file[64];
    path(file, sizeof file, "log.txt");
    FILE* f = fopen(file, "r");
    if (!f) {
        printf("nessun registro sulla scheda\n");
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
