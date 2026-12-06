// What lives on the SD card, all in one folder:
//
//   pocket-radar/basemap.prmap   a map with more detail than the one in flash
//   pocket-radar/log.txt         the warnings, kept across restarts
//   pocket-radar/firmware.bin    a new firmware to install (update.cpp)
//
// The device works the same without a card: everything here is optional.
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include "app.h"
#include "board/board.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace app {

namespace {

constexpr char TAG[] = "card";
constexpr long kLogMaxBytes = 256 * 1024;   // then log.txt becomes log.old
constexpr uint32_t kLogEveryMs = 15000;

pr::FileMapSource* s_map = nullptr;

void path(char* out, size_t cap, const char* name) {
    snprintf(out, cap, "%s/%s%s%s", board::kSdRoot, kCardFolder, name[0] ? "/" : "", name);
}

// Called by the board just before the card is unmounted.
void beforeUnmount() {
    if (s_map) s_map->close();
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

void logTask(void*) {
    uint32_t cursor = 0;
    bool headerDone = false;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(kLogEveryMs));
        if (!journalPending(cursor) && headerDone) continue;
        if (!board::sdUse()) continue;
        appendLog(cursor, headerDone);
        board::sdDone();
    }
}

}  // namespace

void cardInit() {
    board::sdOnUnmount(beforeUnmount);
    board::sdMount();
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

void cardMapStats(uint32_t& sizeBytes, uint32_t& reads, uint32_t& inMemory) {
    sizeBytes = s_map ? s_map->size() : 0;
    reads = s_map ? s_map->fileReads() : 0;
    inMemory = s_map ? s_map->bytesInMemory() : 0;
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
        printf("sulla scheda non c'è la cartella %s\n", kCardFolder);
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
