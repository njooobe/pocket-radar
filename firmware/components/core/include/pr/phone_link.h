// When the Bluetooth link to the phone has to be up.
//
// A link, even an idle one, doubles what the chip draws: the radio wakes for
// every turn of the link, and with a link up the Wi-Fi has to wake at every
// beacon instead of one in three. So unless the user wants it always on,
// Bluetooth rests while nobody needs the phone. It is needed when:
//  - the Wi-Fi does not deliver the aircraft (away from home: the phone has to);
//  - the map follows the phone and its position is not known for where we are
//    now: never told, or told before the Wi-Fi was joined again;
//  - a pairing code is on the display;
//  - the menu is open on the device: that is how one lets the app in;
//  - any of the above was true, or the phone spoke, in the last three minutes;
//  - the device was switched on less than five minutes ago.
// A phone that was connected waits in the background and returns by itself
// when the device calls out again.
#pragma once

#include <cstdint>

namespace pr {

struct PhoneNeeds {
    bool always = false;         // the user wants Bluetooth on all the time
    bool wifiDelivers = false;   // the aircraft are coming from the Wi-Fi
    bool followPhone = false;    // the map is centred on the phone...
    bool positionHolds = false;  // ...and what it said still describes where we are
    bool doorOpen = false;       // the menu is open on the device
    bool pairing = false;        // a pairing code is on the display
};

class PhoneLink {
public:
    static constexpr uint32_t kGraceMs = 3 * 60 * 1000;
    static constexpr uint32_t kStartGraceMs = 5 * 60 * 1000;

    // The phone sent something. May be called from another task than needed().
    void spoke(uint32_t nowMs) { lastMs_ = nowMs | 1; }

    // Called about once a second with the time since power-on: true while
    // Bluetooth has to stay on.
    bool needed(const PhoneNeeds& n, uint32_t nowMs) {
        if (n.always || !n.wifiDelivers || (n.followPhone && !n.positionHolds) || n.doorOpen || n.pairing) {
            lastMs_ = nowMs | 1;
        }
        if (nowMs < kStartGraceMs) return true;
        // Signed: the phone may have spoken after `nowMs` was read, and "a
        // moment in the future" must count as now, not as an age of 49 days.
        const uint32_t last = lastMs_;
        return last != 0 && int32_t(nowMs - last) < int32_t(kGraceMs);
    }

private:
    volatile uint32_t lastMs_ = 0;  // when the phone was last needed or heard; 0 = never
};

}  // namespace pr
