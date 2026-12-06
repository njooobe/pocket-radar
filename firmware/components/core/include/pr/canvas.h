// RGB565 drawing surface. No platform dependencies: the same code draws on the
// ESP32 framebuffer and in the PC simulator.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "pr/font.h"

namespace pr {

using Color = uint16_t;  // RGB565, native byte order

constexpr Color rgb(uint8_t r, uint8_t g, uint8_t b) {
    return Color(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
constexpr Color hex(uint32_t v) {
    return rgb(uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v));
}

// Blends `fg` over `bg` with alpha 0..255.
inline Color mix(Color bg, Color fg, uint8_t alpha) {
    uint32_t a = (uint32_t(alpha) + 4) >> 3;  // 0..32
    uint32_t b = bg, f = fg;
    b = (b | (b << 16)) & 0x07E0F81F;
    f = (f | (f << 16)) & 0x07E0F81F;
    uint32_t r = ((((f - b) * a) >> 5) + b) & 0x07E0F81F;
    return Color(r | (r >> 16));
}

enum class Align : uint8_t { Left, Center, Right };

// Where a text was drawn: the box around its ink, edges included, in canvas
// pixels (also where they fall outside the canvas).
struct TextBox {
    int x0, y0, x1, y1;
    std::string text;
};

class Canvas {
public:
    Canvas(Color* buffer, int width, int height);

    int width() const { return w_; }
    int height() const { return h_; }
    Color* data() { return buf_; }
    const Color* data() const { return buf_; }

    // Drawing is always limited to the clip rectangle (and to the canvas).
    void setClip(int x, int y, int w, int h);
    void resetClip();
    int clipX0() const { return cx0_; }
    int clipY0() const { return cy0_; }
    int clipX1() const { return cx1_; }  // exclusive
    int clipY1() const { return cy1_; }  // exclusive

    void clear(Color c);
    void copyFrom(const Canvas& other);

    void pixel(int x, int y, Color c);
    void blend(int x, int y, Color c, uint8_t alpha);
    void hline(int x, int y, int w, Color c);
    void vline(int x, int y, int h, Color c);
    void fillRect(int x, int y, int w, int h, Color c);
    void rect(int x, int y, int w, int h, Color c);
    void shade(int x, int y, int w, int h, Color c, uint8_t alpha);  // blend a rectangle toward c

    void line(float x0, float y0, float x1, float y1, Color c, int width = 1);
    void circle(int cx, int cy, int r, Color c);
    void fillCircle(int cx, int cy, int r, Color c);
    void fillTriangle(float x0, float y0, float x1, float y1, float x2, float y2, Color c);

    // Draws an 8-bit alpha mask tinted with `c`. (x, y) is the top-left corner.
    void mask(int x, int y, const uint8_t* alpha, int w, int h, Color c);

    // Draws text with the baseline at `y`. Returns the width in pixels.
    int text(int x, int y, const char* s, Color c, const Font& f = kFontRegular,
             Align align = Align::Left, int scale = 1);
    static int textWidth(const char* s, const Font& f = kFontRegular, int scale = 1);

    // From now on every text also goes in `boxes` (null stops it): for tests
    // that look for text running off the screen or into other text.
    void traceText(std::vector<TextBox>* boxes) { trace_ = boxes; }

private:
    void trace(int x, int top, const char* s, const Font& f, int scale);

    Color* buf_;
    int w_, h_;
    int cx0_, cy0_, cx1_, cy1_;
    std::vector<TextBox>* trace_ = nullptr;
};

// Scanline polygon filler with the even-odd rule: rings added before a fill()
// are filled together, so holes come out right without any special handling.
class PolyFill {
public:
    void clear();
    void moveTo(float x, float y);
    void lineTo(float x, float y);
    void close();
    bool empty() const { return edges_.empty(); }
    // Fills and clears the accumulated rings.
    void fill(Canvas& canvas, Color c);

private:
    struct Edge {
        float y0, y1, x0, dxdy;
    };
    void addEdge(float x0, float y0, float x1, float y1);

    std::vector<Edge> edges_;
    std::vector<uint32_t> active_;
    std::vector<float> xs_;
    float sx_ = 0, sy_ = 0, px_ = 0, py_ = 0;
    bool open_ = false;
};

}  // namespace pr
