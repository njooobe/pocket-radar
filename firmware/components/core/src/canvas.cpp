#include "pr/canvas.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <utility>

namespace pr {

// ---------------------------------------------------------------- font ------

uint32_t utf8Next(const char*& s) {
    const unsigned char c = static_cast<unsigned char>(*s);
    if (c == 0) return 0;
    ++s;
    if (c < 0x80) return c;
    int extra = (c >= 0xF0) ? 3 : (c >= 0xE0) ? 2 : (c >= 0xC0) ? 1 : 0;
    uint32_t cp = (extra == 3) ? (c & 0x07) : (extra == 2) ? (c & 0x0F) : (c & 0x1F);
    if (extra == 0) return '?';  // stray continuation byte
    while (extra-- > 0) {
        const unsigned char n = static_cast<unsigned char>(*s);
        if ((n & 0xC0) != 0x80) return '?';
        cp = (cp << 6) | (n & 0x3F);
        ++s;
    }
    return cp;
}

size_t utf8Fit(const char* s, size_t len, size_t cap) {
    if (len <= cap) return len;
    size_t n = cap;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;  // s[n] goes on with a letter
    return n;
}

const Glyph& Font::find(uint32_t cp) const {
    if (cp >= 'a' && cp <= 'z') cp -= 32;
    if (cp >= 32 && cp <= 96) return ascii[cp - 32];
    if (cp >= 123 && cp <= 126) return ascii[65 + (cp - 123)];
    if (cp >= 0xE0 && cp <= 0xFE) cp -= 0x20;  // Latin-1 lowercase -> uppercase
    for (int i = 0; i < extraCount; ++i) {
        if (extraCodes[i] == cp) return extra[i];
    }
    if (cp >= 0xC0 && cp <= 0xDF) {
        // Accented capitals without a glyph of their own fall back to the base letter.
        static const char kBase[] = "AAAAAAACEEEEIIIIDNOOOOOXOUUUUYTS";
        return ascii[kBase[cp - 0xC0] - 32];
    }
    return ascii['?' - 32];
}

// -------------------------------------------------------------- canvas ------

Canvas::Canvas(Color* buffer, int width, int height) : buf_(buffer), w_(width), h_(height) {
    resetClip();
}

void Canvas::setClip(int x, int y, int w, int h) {
    cx0_ = std::max(0, x);
    cy0_ = std::max(0, y);
    cx1_ = std::min(w_, x + w);
    cy1_ = std::min(h_, y + h);
    if (cx1_ < cx0_) cx1_ = cx0_;
    if (cy1_ < cy0_) cy1_ = cy0_;
}

void Canvas::resetClip() {
    cx0_ = 0;
    cy0_ = 0;
    cx1_ = w_;
    cy1_ = h_;
}

void Canvas::clear(Color c) {
    std::fill(buf_, buf_ + size_t(w_) * h_, c);
}

void Canvas::copyFrom(const Canvas& other) {
    if (other.w_ == w_ && other.h_ == h_) {
        std::memcpy(buf_, other.buf_, size_t(w_) * h_ * sizeof(Color));
    }
}

void Canvas::pixel(int x, int y, Color c) {
    if (x >= cx0_ && x < cx1_ && y >= cy0_ && y < cy1_) buf_[y * w_ + x] = c;
}

void Canvas::blend(int x, int y, Color c, uint8_t alpha) {
    if (x >= cx0_ && x < cx1_ && y >= cy0_ && y < cy1_) {
        Color& p = buf_[y * w_ + x];
        p = mix(p, c, alpha);
    }
}

void Canvas::hline(int x, int y, int w, Color c) {
    if (y < cy0_ || y >= cy1_) return;
    int x0 = std::max(x, cx0_), x1 = std::min(x + w, cx1_);
    if (x1 <= x0) return;
    std::fill(buf_ + y * w_ + x0, buf_ + y * w_ + x1, c);
}

void Canvas::vline(int x, int y, int h, Color c) {
    if (x < cx0_ || x >= cx1_) return;
    int y0 = std::max(y, cy0_), y1 = std::min(y + h, cy1_);
    for (int yy = y0; yy < y1; ++yy) buf_[yy * w_ + x] = c;
}

void Canvas::fillRect(int x, int y, int w, int h, Color c) {
    int y0 = std::max(y, cy0_), y1 = std::min(y + h, cy1_);
    for (int yy = y0; yy < y1; ++yy) hline(x, yy, w, c);
}

void Canvas::rect(int x, int y, int w, int h, Color c) {
    if (w <= 0 || h <= 0) return;
    hline(x, y, w, c);
    hline(x, y + h - 1, w, c);
    vline(x, y, h, c);
    vline(x + w - 1, y, h, c);
}

void Canvas::shade(int x, int y, int w, int h, Color c, uint8_t alpha) {
    int x0 = std::max(x, cx0_), x1 = std::min(x + w, cx1_);
    int y0 = std::max(y, cy0_), y1 = std::min(y + h, cy1_);
    for (int yy = y0; yy < y1; ++yy) {
        Color* p = buf_ + yy * w_;
        for (int xx = x0; xx < x1; ++xx) p[xx] = mix(p[xx], c, alpha);
    }
}

namespace {

// Cohen-Sutherland clipping against [xmin, xmax] x [ymin, ymax].
int outcode(float x, float y, float xmin, float ymin, float xmax, float ymax) {
    int code = 0;
    if (x < xmin) code |= 1;
    else if (x > xmax) code |= 2;
    if (y < ymin) code |= 4;
    else if (y > ymax) code |= 8;
    return code;
}

bool clipSegment(float& x0, float& y0, float& x1, float& y1, float xmin, float ymin, float xmax,
                 float ymax) {
    int c0 = outcode(x0, y0, xmin, ymin, xmax, ymax);
    int c1 = outcode(x1, y1, xmin, ymin, xmax, ymax);
    for (int guard = 0; guard < 8; ++guard) {
        if (!(c0 | c1)) return true;
        if (c0 & c1) return false;
        const int c = c0 ? c0 : c1;
        float x = 0, y = 0;
        if (c & 8) {
            x = x0 + (x1 - x0) * (ymax - y0) / (y1 - y0);
            y = ymax;
        } else if (c & 4) {
            x = x0 + (x1 - x0) * (ymin - y0) / (y1 - y0);
            y = ymin;
        } else if (c & 2) {
            y = y0 + (y1 - y0) * (xmax - x0) / (x1 - x0);
            x = xmax;
        } else {
            y = y0 + (y1 - y0) * (xmin - x0) / (x1 - x0);
            x = xmin;
        }
        if (c == c0) {
            x0 = x;
            y0 = y;
            c0 = outcode(x0, y0, xmin, ymin, xmax, ymax);
        } else {
            x1 = x;
            y1 = y;
            c1 = outcode(x1, y1, xmin, ymin, xmax, ymax);
        }
    }
    return false;
}

}  // namespace

void Canvas::line(float fx0, float fy0, float fx1, float fy1, Color c, int width) {
    if (!std::isfinite(fx0) || !std::isfinite(fy0) || !std::isfinite(fx1) || !std::isfinite(fy1)) return;
    const float pad = float(width);
    if (!clipSegment(fx0, fy0, fx1, fy1, cx0_ - pad, cy0_ - pad, cx1_ + pad, cy1_ + pad)) return;
    int x0 = int(std::lround(fx0)), y0 = int(std::lround(fy0));
    const int x1 = int(std::lround(fx1)), y1 = int(std::lround(fy1));
    const int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    const int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    const int off = (width - 1) / 2;
    for (;;) {
        if (width <= 1) pixel(x0, y0, c);
        else fillRect(x0 - off, y0 - off, width, width, c);
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

void Canvas::circle(int cx, int cy, int r, Color c) {
    int x = r, y = 0, err = 1 - r;
    while (x >= y) {
        pixel(cx + x, cy + y, c);
        pixel(cx + y, cy + x, c);
        pixel(cx - y, cy + x, c);
        pixel(cx - x, cy + y, c);
        pixel(cx - x, cy - y, c);
        pixel(cx - y, cy - x, c);
        pixel(cx + y, cy - x, c);
        pixel(cx + x, cy - y, c);
        ++y;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            --x;
            err += 2 * (y - x) + 1;
        }
    }
}

void Canvas::fillCircle(int cx, int cy, int r, Color c) {
    for (int dy = -r; dy <= r; ++dy) {
        const int half = int(std::floor(std::sqrt(float(r * r - dy * dy) + 0.5f)));
        hline(cx - half, cy + dy, 2 * half + 1, c);
    }
}

void Canvas::fillTriangle(float x0, float y0, float x1, float y1, float x2, float y2, Color c) {
    PolyFill f;
    f.moveTo(x0, y0);
    f.lineTo(x1, y1);
    f.lineTo(x2, y2);
    f.close();
    f.fill(*this, c);
}

void Canvas::mask(int x, int y, const uint8_t* alpha, int w, int h, Color c) {
    for (int yy = 0; yy < h; ++yy) {
        for (int xx = 0; xx < w; ++xx) {
            const uint8_t a = alpha[yy * w + xx];
            if (a == 255) pixel(x + xx, y + yy, c);
            else if (a) blend(x + xx, y + yy, c, a);
        }
    }
}

int Canvas::textWidth(const char* s, const Font& f, int scale) {
    int w = 0;
    while (uint32_t cp = utf8Next(s)) w += f.find(cp).adv;
    return w * scale;
}

int Canvas::text(int x, int y, const char* s, Color c, const Font& f, Align align, int scale) {
    const int total = textWidth(s, f, scale);
    if (align == Align::Center) x -= total / 2;
    else if (align == Align::Right) x -= total;
    else x -= scale;  // every glyph has a blank first column: keep ink on the margin
    if (align == Align::Right) x += scale;  // ...and a blank last column on the right
    const int top = y - kFontBaselineRow * scale;
    if (trace_) trace(x, top, s, f, scale);
    int pen = x;
    while (uint32_t cp = utf8Next(s)) {
        const Glyph& g = f.find(cp);
        for (int r = 0; r < kFontRows; ++r) {
            uint16_t bits = g.rows[r];
            for (int col = 0; bits; ++col, bits = uint16_t(bits << 1)) {
                if (bits & 0x8000) {
                    if (scale == 1) pixel(pen + col, top + r, c);
                    else fillRect(pen + col * scale, top + r * scale, scale, scale, c);
                }
            }
        }
        pen += g.adv * scale;
    }
    return total;
}

void Canvas::trace(int x, int top, const char* s, const Font& f, int scale) {
    TextBox box{INT_MAX, INT_MAX, INT_MIN, INT_MIN, s};
    int pen = x;
    while (uint32_t cp = utf8Next(s)) {
        const Glyph& g = f.find(cp);
        for (int r = 0; r < kFontRows; ++r) {
            uint16_t bits = g.rows[r];
            for (int col = 0; bits; ++col, bits = uint16_t(bits << 1)) {
                if (!(bits & 0x8000)) continue;
                box.x0 = std::min(box.x0, pen + col * scale);
                box.x1 = std::max(box.x1, pen + col * scale + scale - 1);
                box.y0 = std::min(box.y0, top + r * scale);
                box.y1 = std::max(box.y1, top + r * scale + scale - 1);
            }
        }
        pen += g.adv * scale;
    }
    if (box.x0 <= box.x1) trace_->push_back(std::move(box));  // blanks leave nothing
}

// ------------------------------------------------------------ polyfill ------

void PolyFill::clear() {
    edges_.clear();
    open_ = false;
}

void PolyFill::addEdge(float x0, float y0, float x1, float y1) {
    if (y0 == y1) return;
    if (y0 > y1) {
        std::swap(x0, x1);
        std::swap(y0, y1);
    }
    edges_.push_back({y0, y1, x0, (x1 - x0) / (y1 - y0)});
}

void PolyFill::moveTo(float x, float y) {
    close();
    sx_ = px_ = x;
    sy_ = py_ = y;
    open_ = true;
}

void PolyFill::lineTo(float x, float y) {
    if (!open_) {
        moveTo(x, y);
        return;
    }
    addEdge(px_, py_, x, y);
    px_ = x;
    py_ = y;
}

void PolyFill::close() {
    if (open_ && (px_ != sx_ || py_ != sy_)) addEdge(px_, py_, sx_, sy_);
    open_ = false;
}

void PolyFill::fill(Canvas& canvas, Color c) {
    close();
    if (edges_.empty()) return;
    std::sort(edges_.begin(), edges_.end(), [](const Edge& a, const Edge& b) { return a.y0 < b.y0; });
    active_.clear();
    size_t next = 0;
    const int yEnd = canvas.clipY1();
    const int x0clip = canvas.clipX0(), x1clip = canvas.clipX1();
    for (int y = canvas.clipY0(); y < yEnd; ++y) {
        const float fy = y + 0.5f;
        while (next < edges_.size() && edges_[next].y0 <= fy) {
            if (edges_[next].y1 > fy) active_.push_back(uint32_t(next));
            ++next;
        }
        xs_.clear();
        size_t keep = 0;
        for (size_t i = 0; i < active_.size(); ++i) {
            const Edge& e = edges_[active_[i]];
            if (e.y1 <= fy) continue;
            active_[keep++] = active_[i];
            xs_.push_back(e.x0 + (fy - e.y0) * e.dxdy);
        }
        active_.resize(keep);
        if (xs_.size() < 2) {
            if (next >= edges_.size() && active_.empty()) break;
            continue;
        }
        std::sort(xs_.begin(), xs_.end());
        for (size_t i = 0; i + 1 < xs_.size(); i += 2) {
            // A pixel is covered when its centre lies in [xa, xb).
            float fa = std::ceil(xs_[i] - 0.5f), fb = std::ceil(xs_[i + 1] - 0.5f);
            if (fb <= x0clip || fa >= x1clip) continue;
            const int xa = fa < x0clip ? x0clip : int(fa);
            const int xb = fb > x1clip ? x1clip : int(fb);
            if (xb > xa) canvas.hline(xa, y, xb - xa, c);
        }
    }
    edges_.clear();
}

}  // namespace pr
