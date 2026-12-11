// HTTPS GET with a persistent connection and a body buffer in external RAM.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>

#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "miniz.h"  // the inflater in the chip's ROM
#include "net/net.h"
#include "pr/gzip.h"

namespace net {

namespace {
constexpr char TAG[] = "http";
constexpr size_t kBodyCapSmall = 96 * 1024;   // without PSRAM
}  // namespace

struct HttpEvents {
    static esp_err_t handle(esp_http_client_event_t* e) {
        auto* self = static_cast<HttpSession*>(e->user_data);
        if (e->event_id == HTTP_EVENT_ON_HEADER && e->header_key && e->header_value) {
            if (!strcasecmp(e->header_key, "Retry-After")) {
                snprintf(self->retryAfter_, sizeof self->retryAfter_, "%s", e->header_value);
            } else if (!strcasecmp(e->header_key, "X-RateLimit-Reset")) {
                snprintf(self->rateLimitReset_, sizeof self->rateLimitReset_, "%s", e->header_value);
            } else if (!strcasecmp(e->header_key, "Content-Encoding")) {
                self->gzip_ = !strcasecmp(e->header_value, "gzip");
            }
        }
        if (e->event_id == HTTP_EVENT_ON_DATA && e->data_len > 0) {
            if (self->len_ + size_t(e->data_len) + 1 > self->cap_) {
                self->overflow_ = true;
            } else {
                memcpy(self->buf_ + self->len_, e->data, size_t(e->data_len));
                self->len_ += size_t(e->data_len);
            }
        }
        return ESP_OK;
    }
};

HttpSession::~HttpSession() {
    close();
    heap_caps_free(buf_);
}

void HttpSession::close() {
    if (client_) esp_http_client_cleanup(static_cast<esp_http_client_handle_t>(client_));
    client_ = nullptr;
}

// The answer as the caller takes it: whole, inflated if it came compressed,
// followed by a zero. A compressed answer is about a quarter of the text
// (39 KB of aircraft come as 10): it is inflated into the rest of the buffer.
bool HttpSession::finish(const char*& body, size_t& len) {
    if (!overflow_ && !gzip_) {
        buf_[len_] = 0;
        body = buf_;
        len = len_;
        return true;
    }
    pr::GzipMember m;
    if (!overflow_ && !pr::gzipMember(reinterpret_cast<const uint8_t*>(buf_), len_, m)) {
        ESP_LOGW(TAG, "compressed answer not understood");
        return false;
    }
    // (Not "len_ + m.size + 1 > cap_": a size near 4 GB in a damaged trailer
    // would wrap the sum around. len_ < cap_ always, for the closing zero.)
    if (overflow_ || m.size >= cap_ - len_) {
        ESP_LOGW(TAG, "answer larger than %u bytes: dropped", unsigned(cap_));
        return false;
    }
    // About 11 KB of tables, only while inflating.
    auto* inflater = static_cast<tinfl_decompressor*>(heap_caps_malloc(sizeof(tinfl_decompressor), MALLOC_CAP_SPIRAM));
    if (!inflater) inflater = static_cast<tinfl_decompressor*>(malloc(sizeof(tinfl_decompressor)));
    if (!inflater) return false;
    tinfl_init(inflater);
    auto* out = reinterpret_cast<uint8_t*>(buf_) + len_;
    size_t in = m.deflatedLen, made = m.size;
    const tinfl_status status =
        tinfl_decompress(inflater, m.deflated, &in, out, out, &made, TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    free(inflater);
    if (status != TINFL_STATUS_DONE || made != m.size || esp_rom_crc32_le(0, out, made) != m.crc) {
        ESP_LOGW(TAG, "compressed answer damaged (%d)", int(status));
        return false;
    }
    out[made] = 0;
    body = reinterpret_cast<const char*>(out);
    len = made;
    return true;
}

int HttpSession::get(const char* url, const char*& body, size_t& len) {
    body = "";
    len = 0;
    if (!buf_) {
        buf_ = static_cast<char*>(heap_caps_malloc(wanted_, MALLOC_CAP_SPIRAM));
        cap_ = wanted_;
        if (!buf_) {
            cap_ = wanted_ < kBodyCapSmall ? wanted_ : kBodyCapSmall;
            buf_ = static_cast<char*>(malloc(cap_));
        }
        if (!buf_) return 0;
    }
    // A kept-alive connection may have been closed by the server: retry once on
    // a fresh one. A connection that was fresh already gets no second try, or
    // every stall would cost twice the timeout.
    const int attempts = client_ ? 2 : 1;
    for (int attempt = 0; attempt < attempts; ++attempt) {
        if (!client_) {
            esp_http_client_config_t cfg = {};
            cfg.url = url;
            cfg.event_handler = HttpEvents::handle;
            cfg.user_data = this;
            cfg.crt_bundle_attach = esp_crt_bundle_attach;
            cfg.timeout_ms = 12000;
            cfg.keep_alive_enable = true;
            cfg.buffer_size = 4096;
            cfg.user_agent = "pocket-radar/0.4.0";
            client_ = esp_http_client_init(&cfg);
            if (!client_) return 0;
            esp_http_client_set_header(static_cast<esp_http_client_handle_t>(client_), "Accept-Encoding", "gzip");
        } else {
            esp_http_client_set_url(static_cast<esp_http_client_handle_t>(client_), url);
        }
        len_ = 0;
        overflow_ = gzip_ = false;
        retryAfter_[0] = rateLimitReset_[0] = 0;
        auto h = static_cast<esp_http_client_handle_t>(client_);
        const esp_err_t err = esp_http_client_perform(h);
        if (err == ESP_OK) {
            const int status = esp_http_client_get_status_code(h);
            // Only the body of a 200 is read: another one (a 429, say) is
            // known by its status and headers.
            if (status != 200) return status;
            return finish(body, len) ? status : 0;
        }
        ESP_LOGW(TAG, "GET failed (%s)%s", esp_err_to_name(err), attempt + 1 < attempts ? ", reconnecting" : "");
        close();
    }
    return 0;
}

bool download(const char* url, bool (*sink)(void* ctx, const uint8_t* data, size_t len), void* ctx, uint32_t& total) {
    total = 0;
    esp_http_client_config_t cfg = {};
    cfg.url = url;
    cfg.crt_bundle_attach = esp_crt_bundle_attach;
    cfg.timeout_ms = 15000;
    cfg.buffer_size = 4096;
    // The request line has to fit: a file of a GitHub release is sent from an
    // address of some 900 characters, the default leaves room for 512.
    cfg.buffer_size_tx = 2048;
    cfg.user_agent = "pocket-radar/0.4.0";
    esp_http_client_handle_t h = esp_http_client_init(&cfg);
    if (!h) return false;
    bool ok = false;
    constexpr size_t kChunk = 16 * 1024;
    uint8_t* chunk = static_cast<uint8_t*>(malloc(kChunk));
    esp_err_t err = chunk ? ESP_OK : ESP_ERR_NO_MEM;
    int64_t length = 0;
    int status = 0;
    // Redirections are followed (a release's file is served from another
    // host), each on a new connection: the client does not ask again on the
    // one it already has.
    constexpr int kMaxRedirects = 5;
    for (int redirects = 0; err == ESP_OK; ++redirects) {
        err = esp_http_client_open(h, 0);
        if (err != ESP_OK) break;
        length = esp_http_client_fetch_headers(h);
        status = esp_http_client_get_status_code(h);
        const bool moved = status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
        if (!moved || redirects == kMaxRedirects) break;
        esp_http_client_flush_response(h, nullptr);  // the redirection's own body
        if (esp_http_client_set_redirection(h) != ESP_OK) break;  // no address to go to
        esp_http_client_close(h);
    }
    if (err == ESP_OK) {
        if (status != 200) {
            ESP_LOGW(TAG, "download: the server answered %d", status);
        } else {
            total = length > 0 ? uint32_t(length) : 0;
            uint32_t done = 0;
            for (;;) {
                const int n = esp_http_client_read(h, reinterpret_cast<char*>(chunk), kChunk);
                if (n < 0) {
                    ESP_LOGW(TAG, "download: connection lost after %u bytes", unsigned(done));
                    break;
                }
                if (n == 0) {
                    // The end, if the announced length was reached (or none was announced).
                    ok = esp_http_client_is_complete_data_received(h) || (total == 0 && done > 0);
                    if (!ok) ESP_LOGW(TAG, "download: stopped at %u of %u bytes", unsigned(done), unsigned(total));
                    break;
                }
                done += uint32_t(n);
                if (!sink(ctx, chunk, size_t(n))) break;
            }
        }
    } else {
        ESP_LOGW(TAG, "download: cannot reach the server (%s)", esp_err_to_name(err));
    }
    free(chunk);
    esp_http_client_close(h);
    esp_http_client_cleanup(h);
    return ok;
}

}  // namespace net
