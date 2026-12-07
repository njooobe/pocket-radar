// The three keys: from the state of their lines, looked at a hundred times a
// second, to what was pressed. Portable, so that the tests can press keys too.
#pragma once

#include <cstdint>

namespace pr {

enum class KeyEvent : uint8_t {
    Left,
    Ok,
    Right,
    OkLong,     // OK held for half a second
    Sides,      // both side keys together
    PowerHold,  // OK held for three seconds
};

class KeyReader {
public:
    static constexpr int kTickMs = 10;
    static constexpr int kMaxEvents = 3;  // a tick tells at most one thing for each key

    // The keys already down at the start (the one that woke the device) say
    // nothing until they have been let go.
    void begin(bool left, bool ok, bool right);
    // One tick, with the lines as they are now (true: pressed). Writes what
    // was pressed into `out` and returns how many they are.
    int tick(bool left, bool ok, bool right, KeyEvent out[kMaxEvents]);
    // Every key up and steady: nothing more comes until a line changes.
    bool idle() const;

private:
    struct Button {
        bool down = false;
        uint8_t changeTicks = 0;
        uint16_t heldTicks = 0;
        bool longSent = false;
        bool powerSent = false;
        bool pending = false;  // a side key down, not told yet: the other one may still join it
        bool chord = false;    // down as one of the two together: it says nothing more until it is up
    };
    Button b_[3];  // left, OK, right
};

}  // namespace pr
