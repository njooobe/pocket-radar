// The list of the files the device keeps on its SD card and where to download
// them from: one text file on the project's pages, read by the device and by
// the app. The files change (a new map, later more) without a new firmware or
// a new app: the list says what there is.
//
//   pocket-radar-data 1
//   # name format size crc32 url
//   basemap.prmap 2 22269652 4f0c1a2b https://.../basemap.prmap
//
// The first line names the list and its version. Then a file a line: the name
// it has on the card, the version of its format, its size in bytes, its CRC-32
// (eight hexadecimal digits) and where it is. Lines that are empty or start
// with '#' are skipped, and so is what a line has after the address: a newer
// list stays readable. A file may be there in more than one format, for
// firmware of different ages: each takes the one it reads.
#pragma once

#include <cstddef>
#include <cstdint>

#include "pr/protocol.h"

namespace pr {

constexpr int kDataListVersion = 1;
// Where the list is: the file data/files.txt of the project, as its pages serve it.
constexpr char kDataListUrl[] = "https://raw.githubusercontent.com/njooobe/pocket-radar/main/data/files.txt";
constexpr size_t kDataListMaxBytes = 4096;  // the list itself: a line a file

// The files the device looks for in the list: the name each has on the card,
// and the format of it this firmware reads.
enum class DataFile : uint8_t { Map, Aircraft, Relief, Count };
struct DataFileInfo {
    const char* name;
    uint16_t format;
};
const DataFileInfo& dataFileInfo(DataFile file);

// What the list says of the files on the card, for the screens.
enum class DataNews : uint8_t {
    Unknown,   // nobody has looked (or the card changed since)
    Checking,  // the list is being read
    UpToDate,
    New,       // at least a file is missing, or is not the one of the list
    NoAnswer,  // the list did not come
};
constexpr size_t kDataUrlMax = 159;

struct DataEntry {
    char name[proto::kFileNameField + 1] = {};
    uint16_t format = 0;
    uint32_t size = 0;
    uint32_t crc = 0;
    char url[kDataUrlMax + 1] = {};
};

// The files of a list, at most `cap` of them. Lines that are not as they
// should be are left out. -1 when the text is not a list this code reads.
int parseDataList(const char* text, size_t len, DataEntry* out, int cap);

// The entry for the file `name` in the format `format`, or nullptr. (The last
// one, should a list repeat it.)
const DataEntry* pickData(const DataEntry* list, int count, const char* name, uint16_t format);

// What the device remembers of the files it put on the card, to tell an old
// one from the one in the list without reading it all again: a line a file,
// "name size crc32". Checked when a file comes in, written after it.
struct DataRecord {
    char name[proto::kFileNameField + 1] = {};
    uint32_t size = 0;
    uint32_t crc = 0;
};
int parseDataRecords(const char* text, size_t len, DataRecord* out, int cap);
// Writes the records as text; returns its length (without the final zero), 0 when `cap` is too small.
size_t formatDataRecords(const DataRecord* records, int count, char* out, size_t cap);
// Puts (name, size, crc) among the records, in place of the one with that name
// if there is one. Returns the new count; a full list drops its first.
int rememberData(DataRecord* records, int count, int cap, const char* name, uint32_t size, uint32_t crc);
// Takes the record of `name` away (the file was removed). Returns the new count.
int forgetData(DataRecord* records, int count, const char* name);
// The checksum the device wrote down for the file `name`, when it is of a file
// of that size. False: nothing is known of the file that is there.
bool recordedCrc(const DataRecord* records, int count, const char* name, uint32_t size, uint32_t& crc);

// Whether the card has the file an entry describes: a file of that size, and,
// if the device remembers what it put there, with that checksum. A file that
// came by another way (copied with a computer) is told by its size alone.
// `sizeOnCard` < 0: no such file.
bool dataIsCurrent(const DataEntry& entry, int64_t sizeOnCard, const DataRecord* records, int count);

}  // namespace pr
