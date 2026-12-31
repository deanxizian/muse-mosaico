// Wi-Fi proxy proposals are USB-only and require a fresh tap. There is no
// RPC for approval, credential access, selecting an SSID, or changing accounts.
#include "usb_proxy.h"
#include "esp_iris.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "muse_link.h"
#include "network_proxy.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#if !CONFIG_ESP_IRIS_TRANSPORT_USB || CONFIG_ESP_IRIS_TRANSPORT_TCP || CONFIG_ESP_IRIS_TRANSPORT_UART || CONFIG_MUSE_MIRROR_IRIS
#error "USB setup must be local with remote touch disabled"
#endif

enum { SERVICE = 0x4d53, STATUS = 5, OFFER = 6 };
enum stage { IDLE_PROXY, ASK, TESTING, SAVING, SAVED, CANCELLED, EXPIRED,
             WIFI_CHANGED, BLOCKED, UNREACHABLE, SAVE_ERROR, INVALID, EXISTING, SAME };

static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static struct {
    enum stage state;
    int64_t until;
    bool eligible;
    char network[MUSE_SSID_MAX + 1], selected[MUSE_SSID_MAX + 1];
    char endpoint[MO_ENDPOINT_SIZE];
    uint8_t packet[6]; // IPv4 followed by big-endian port
} request;

static void publish(enum stage state)
{
    portENTER_CRITICAL(&lock);
    request.state = state;
    portEXIT_CRITICAL(&lock);
}

static bool same_wifi(void)
{
    muse_wifi_status_t wifi;
    muse_wifi_status(&wifi);
    return wifi.state == MUSE_WIFI_CONNECTED && !strcmp(wifi.ssid, request.selected);
}

static enum stage apply(void)
{
    if (!same_wifi()) return WIFI_CHANGED;
    network_proxy_config_t proposal = {.type = NETWORK_PROXY_SOCKS5}, saved = {0};
    if (!mo_socks_endpoint(request.packet, proposal.host, &proposal.port)) return INVALID;
    if (!network_proxy_valid(&proposal)) return INVALID;
    int result = muse_link_wifi_proxy_get(request.selected, &saved);
    bool prior = saved.type != NETWORK_PROXY_OFF;
    bool same = network_proxy_equal(&saved, &proposal);
    network_proxy_wipe(&saved, sizeof saved);
    if (result != 0) return SAVE_ERROR;
    // Never silently replace a different, possibly authenticated proxy.
    if (prior && !same) return EXISTING;
    // This is a SOCKS CONNECT to the SDK endpoint only. Do not send an API
    // request, an SDK token, or account data during this connectivity check.
    int fd = network_proxy_open(&proposal, "api.muse.ai", 443, 7000);
    if (fd < 0) return UNREACHABLE;
    close(fd);
    if (!same_wifi()) return WIFI_CHANGED;
    if (same) return SAME;
    result = muse_link_wifi_proxy_get(request.selected, &saved);
    prior = saved.type != NETWORK_PROXY_OFF;
    network_proxy_wipe(&saved, sizeof saved);
    if (result != 0 || prior) return EXISTING;
    if (!muse_link_wifi_proxy_set(request.selected, &proposal)) return SAVE_ERROR;
    publish(SAVING);
    for (int i = 0; i < 150; i++) {
        vTaskDelay(pdMS_TO_TICKS(100));
        result = muse_link_wifi_proxy_get(request.selected, &saved);
        same = !result && network_proxy_equal(&saved, &proposal);
        network_proxy_wipe(&saved, sizeof saved);
        if (result != 1) return same ? SAVED : SAVE_ERROR;
    }
    return SAVE_ERROR;
}

static void apply_task(void *arg)
{
    (void)arg;
    publish(apply());
    vTaskDelete(NULL);
}

static esp_err_t proxy_rpc(const esp_iris_rpc_request_t *rq, uint8_t *out,
                           size_t cap, size_t *len, void *ctx)
{
    bool offer = (uintptr_t)ctx == OFFER;
    if (cap < 1 || rq->payload_size != (offer ? 6 : 0)) return ESP_ERR_INVALID_SIZE;
    char endpoint[MO_ENDPOINT_SIZE] = {0};
    if (offer) {
        char host[16];
        uint16_t port;
        if (!mo_socks_endpoint(rq->payload, host, &port)) {
            *len = 1;
            out[0] = INVALID;
            return ESP_OK;
        }
        snprintf(endpoint, sizeof endpoint, "%s:%u", host, (unsigned)port);
    }
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&lock);
    if (request.state == ASK && now >= request.until) request.state = EXPIRED;
    bool busy = request.state >= ASK && request.state <= SAVING;
    if (offer && !busy && request.eligible) {
        memcpy(request.packet, rq->payload, sizeof request.packet);
        memcpy(request.endpoint, endpoint, sizeof endpoint);
        memcpy(request.selected, request.network, sizeof request.selected);
        request.until = now + 90000000;
        request.state = ASK;
    }
    out[0] = offer && (busy || !request.eligible) ? BLOCKED : request.state;
    *len = 1;
    portEXIT_CRITICAL(&lock);
    return ESP_OK;
}

void mo_proxy_init(void)
{
    for (uintptr_t method = STATUS; method <= OFFER; method++)
        ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_rpc_register(SERVICE, method, proxy_rpc, (void *)method));
}

bool mo_proxy_prompt(const muse_wifi_status_t *wifi, bool covered, char address[MO_ENDPOINT_SIZE])
{
    bool eligible = !covered && wifi->state == MUSE_WIFI_CONNECTED && wifi->ssid[0] &&
                    muse_link_token_stored() && muse_link_state() != MUSE_LINK_CONFIRM;
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&lock);
    request.eligible = eligible;
    if (eligible) memcpy(request.network, wifi->ssid, sizeof request.network);
    if (request.state == ASK) {
        if (now >= request.until) request.state = EXPIRED;
        else if (!eligible || strcmp(request.selected, wifi->ssid)) request.state = WIFI_CHANGED;
    }
    bool pending = request.state == ASK;
    if (pending) memcpy(address, request.endpoint, MO_ENDPOINT_SIZE);
    portEXIT_CRITICAL(&lock);
    return pending;
}

void mo_proxy_decide(bool approve, const char *shown)
{
    bool start = false;
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&lock);
    if (request.state == ASK && !strcmp(shown, request.endpoint)) {
        start = approve && request.eligible && now < request.until;
        request.state = start ? TESTING : CANCELLED;
    }
    portEXIT_CRITICAL(&lock);
    if (start && xTaskCreate(apply_task, "mo_proxy", 8192, NULL, 4, NULL) != pdPASS)
        publish(SAVE_ERROR);
}
