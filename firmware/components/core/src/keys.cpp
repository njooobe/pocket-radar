#include "pr/keys.h"

namespace pr {

namespace {

constexpr int kDebounceTicks = 3;       // 30 ms
constexpr int kLongTicks = 50;          // 0.5 s
constexpr int kPowerTicks = 300;        // 3 s
constexpr int kChordTicks = 8;          // a side key waits 80 ms for the other one...
constexpr int kRepeatDelayTicks = 60;   // ...and held, it repeats after 0.6 s...
constexpr int kRepeatEveryTicks = 25;   // ...every 0.25 s
constexpr uint16_t kHeldBefore = 0xFFFF;  // down since before the start: never counted

constexpr int kOk = 1;
constexpr KeyEvent kShort[3] = {KeyEvent::Left, KeyEvent::Ok, KeyEvent::Right};

}  // namespace

void KeyReader::begin(bool left, bool ok, bool right) {
    const bool raw[3] = {left, ok, right};
    for (int i = 0; i < 3; ++i) {
        b_[i] = Button();
        b_[i].down = raw[i];
        b_[i].longSent = b_[i].powerSent = true;
        b_[i].heldTicks = kHeldBefore;
    }
}

bool KeyReader::idle() const {
    for (const Button& b : b_) {
        if (b.down || b.changeTicks != 0) return false;
    }
    return true;
}

int KeyReader::tick(bool left, bool ok, bool right, KeyEvent out[kMaxEvents]) {
    const bool raw[3] = {left, ok, right};
    int n = 0;
    for (int i = 0; i < 3; ++i) {
        Button& b = b_[i];
        if (raw[i] != b.down) {
            if (++b.changeTicks >= kDebounceTicks) {
                b.down = raw[i];
                b.changeTicks = 0;
                if (b.down) {
                    b.heldTicks = 0;
                    b.longSent = b.powerSent = false;
                    b.chord = false;
                    b.pending = i != kOk;  // a side key acts in a moment, unless the other joins it
                } else if (i == kOk) {
                    if (!b.longSent) out[n++] = KeyEvent::Ok;  // OK acts on release, unless it was a long press
                } else if (b.pending) {  // a tap shorter than the wait for the other key
                    b.pending = false;
                    out[n++] = kShort[i];
                }
            }
            continue;
        }
        b.changeTicks = 0;
        if (!b.down) continue;
        if (b.heldTicks < kHeldBefore) ++b.heldTicks;
        if (i == kOk) {
            if (!b.longSent && b.heldTicks >= kLongTicks) {
                b.longSent = true;
                out[n++] = KeyEvent::OkLong;
            }
            if (!b.powerSent && b.heldTicks >= kPowerTicks) {
                b.powerSent = true;
                out[n++] = KeyEvent::PowerHold;
            }
        } else if (!b.pending && !b.chord && b.heldTicks != kHeldBefore && b.heldTicks >= kRepeatDelayTicks &&
                   (b.heldTicks - kRepeatDelayTicks) % kRepeatEveryTicks == 0) {
            out[n++] = kShort[i];
        }
    }
    // The side keys: together they are one key of their own, and then they
    // say nothing else; alone, each acts once the other can no longer join it.
    Button& l = b_[0];
    Button& r = b_[2];
    if (l.pending && r.pending) {
        l.pending = r.pending = false;
        l.chord = r.chord = true;
        out[n++] = KeyEvent::Sides;
    }
    for (int i = 0; i < 3; i += 2) {
        if (b_[i].pending && b_[i].heldTicks >= kChordTicks) {
            b_[i].pending = false;
            out[n++] = kShort[i];
        }
    }
    return n;
}

}  // namespace pr
