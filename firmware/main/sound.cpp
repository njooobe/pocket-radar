// The few sounds the device makes: short chimes made of sine notes, computed
// while they play (nothing is stored).
#include <cmath>

#include "app.h"
#include "board/board.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

namespace app {

namespace {

struct Note {
    uint16_t hz;  // 0 = pause
    uint16_t ms;
};

// Notes of the scale used below.
constexpr uint16_t C6 = 1047, E6 = 1319, G6 = 1568, A6 = 1760, C7 = 2093;

constexpr Note kStart[] = {{C6, 90}, {E6, 90}, {G6, 140}};
constexpr Note kOverhead[] = {{E6, 140}, {C6, 220}};
constexpr Note kEmergency[] = {{A6, 120}, {0, 70}, {A6, 120}, {0, 70}, {A6, 120}, {0, 260},
                               {A6, 120}, {0, 70}, {A6, 120}, {0, 70}, {A6, 120}};
constexpr Note kPreview[] = {{C7, 120}};

QueueHandle_t s_queue = nullptr;

// One note with soft edges, so that it does not click.
void play(const Note& note, float gain) {
    constexpr int kRate = board::kSpeakerRate;
    constexpr int kEdge = kRate * 8 / 1000;  // 8 ms up, 8 ms down
    const int total = kRate * note.ms / 1000;
    static int16_t buf[256];
    const float step = 2.0f * float(M_PI) * note.hz / kRate;
    float phase = 0;
    for (int done = 0; done < total;) {
        const int n = total - done < 256 ? total - done : 256;
        for (int i = 0; i < n; ++i, ++done) {
            float env = 1.0f;
            if (done < kEdge) env = float(done) / kEdge;
            else if (total - done < kEdge) env = float(total - done) / kEdge;
            buf[i] = note.hz ? int16_t(std::sin(phase) * env * gain * 30000.0f) : 0;
            phase += step;
            if (phase > 2.0f * float(M_PI)) phase -= 2.0f * float(M_PI);
        }
        board::speakerWrite(buf, size_t(n));
    }
}

void task(void*) {
    for (;;) {
        Chime chime;
        if (xQueueReceive(s_queue, &chime, portMAX_DELAY) != pdTRUE) continue;
        uint8_t volume;
        {
            std::lock_guard<std::mutex> lock(state().mutex);
            volume = state().settings.volume;
        }
        if (volume == 0 || !board::speakerStart()) continue;
        // Loudness is heard on a curve: the square keeps the low settings low.
        const float gain = (volume / 100.0f) * (volume / 100.0f);
        const Note* notes = kPreview;
        size_t count = sizeof kPreview / sizeof kPreview[0];
        switch (chime) {
            case Chime::Start: notes = kStart; count = sizeof kStart / sizeof kStart[0]; break;
            case Chime::Overhead: notes = kOverhead; count = sizeof kOverhead / sizeof kOverhead[0]; break;
            case Chime::Emergency: notes = kEmergency; count = sizeof kEmergency / sizeof kEmergency[0]; break;
            case Chime::Preview: break;
        }
        for (size_t i = 0; i < count; ++i) play(notes[i], gain);
        if (uxQueueMessagesWaiting(s_queue) == 0) board::speakerStop();
    }
}

}  // namespace

void soundInit() {
    if (!board::speakerFitted()) return;
    s_queue = xQueueCreate(4, sizeof(Chime));
    xTaskCreate(task, "sound", 4096, nullptr, 3, nullptr);
}

void soundPlay(Chime chime) {
    if (s_queue) xQueueSend(s_queue, &chime, 0);  // called with the state mutex held: never waits
}

bool soundFitted() {
    return board::speakerFitted();
}

}  // namespace app
