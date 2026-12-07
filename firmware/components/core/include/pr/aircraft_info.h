// What an aircraft is, beyond what its transponder says: the name of its type,
// its engines and its weight, from the four letters of the type; the airline,
// from the three letters its callsign starts with. Read from the tables in
// pocket-radar/aircraft.prair on the SD card (tools/aircraft/FORMAT.md), which
// the device holds whole in memory.
#pragma once

#include <cstddef>
#include <cstdint>

namespace pr {

constexpr uint16_t kAircraftFormatVersion = 1;  // the one this reader reads

class AircraftInfo {
public:
    // The tables, which must stay where they are while this object is used.
    // False (and nothing is known) when they are not tables this code reads.
    bool open(const uint8_t* data, size_t size);
    void close() { data_ = nullptr; }
    bool ok() const { return data_ != nullptr; }

    struct Type {
        const char* name = "";  // "AIRBUS A-321neo"
        char kind = 0;          // L landplane, S seaplane, A amphibian, H helicopter, G gyrocopter, T tiltrotor
        char engines = 0;       // '0'-'8', or 'C' (two coupled to one propeller)
        char engineKind = 0;    // J jet, T turboprop or turboshaft, P piston, E electric, R rocket
        char weight = 0;        // L light, M medium, H heavy, J super
    };
    // The type with that designator ("A21N"); 0 in a field says "not known".
    bool type(const char* designator, Type& out) const;

    // The airline a callsign belongs to ("ITY894": three letters, then the
    // flight's number), or nullptr: a registration used as a callsign names nobody.
    const char* airline(const char* callsign) const;

private:
    const uint8_t* find(uint32_t offset, uint32_t count, size_t recordSize, const char* key, size_t keyLen) const;
    const char* text(uint32_t offset) const;

    const uint8_t* data_ = nullptr;
    uint32_t types_ = 0, typesAt_ = 0, operators_ = 0, operatorsAt_ = 0, textAt_ = 0, textSize_ = 0;
};

}  // namespace pr
