// HTTPS GET with a persistent connection and a body buffer in external RAM.
#include <cstdio>
#include <cstring>
#include <strings.h>

#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "net/net.h"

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
            cfg.user_agent = "pocket-radar/0.2";
            client_ = esp_http_client_init(&cfg);
            if (!client_) return 0;
        } else {
            esp_http_client_set_url(static_cast<esp_http_client_handle_t>(client_), url);
        }
        len_ = 0;
        overflow_ = false;
        retryAfter_[0] = rateLimitReset_[0] = 0;
        auto h = static_cast<esp_http_client_handle_t>(client_);
        const esp_err_t err = esp_http_client_perform(h);
        if (err == ESP_OK) {
            if (overflow_) {
                ESP_LOGW(TAG, "answer larger than %u bytes: dropped", unsigned(cap_));
                return 0;
            }
            buf_[len_] = 0;
            body = buf_;
            len = len_;
            return esp_http_client_get_status_code(h);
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
    cfg.user_agent = "pocket-radar/0.2";
    esp_http_client_handle_t h = esp_http_client_init(&cfg);
    if (!h) return false;
    bool ok = false;
    constexpr size_t kChunk = 16 * 1024;
    uint8_t* chunk = static_cast<uint8_t*>(malloc(kChunk));
    esp_err_t err = chunk ? esp_http_client_open(h, 0) : ESP_ERR_NO_MEM;
    if (err == ESP_OK) {
        const int64_t length = esp_http_client_fetch_headers(h);
        const int status = esp_http_client_get_status_code(h);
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
