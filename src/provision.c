// USB-only credential import. An RPC cannot approve an import. This worker is
// started only for setup, so the Iris service never borrows crypto stack space.
#include "provision.h"
#include "envelope.h"
#include "identity.h"
#include "ble_server.h"
#include "token_fp.h"
#include "muse_link.h"
#include "esp_iris.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/platform_util.h"
#include <string.h>

#if !CONFIG_ESP_IRIS_TRANSPORT_USB || CONFIG_ESP_IRIS_TRANSPORT_TCP || CONFIG_ESP_IRIS_TRANSPORT_UART || CONFIG_MUSE_MIRROR_IRIS
#error "Credential import requires a local USB-only build with remote touch disabled"
#endif

_Static_assert(MO_TOKEN == IDENTITY_SDK_TOKEN_LEN && TOKEN_FP_HEX_LEN == 9, "Unexpected SDK token format");
enum { SERVICE = 0x4d53, STATUS = 1, BEGIN, SUBMIT, CANCEL };
enum phase { EMPTY, STARTING, READY, CHECKING, PROMPT, APPROVED, CANCELLED, TIMEOUT,
             FAILED, LOCKED, INVALID, SAME, SAVED };
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static struct {
    enum phase phase;
    bool running, permitted;
    uint8_t blocked;
    int64_t until;
    char current[9], proposed[9];
    uint8_t pub[MO_PUBLIC], packet[MO_PACKET];
} flow;

// The SDK status light changes to CONNECTING after Wi-Fi auto-join even
// without a phone account. Inspect the setup radio and account separately.
static uint8_t pairing_block(void)
{
    muse_link_state_t link = muse_link_state();
    if (muse_link_vm_linked() || link == MUSE_LINK_ONLINE) return 'A';
    if (link == MUSE_LINK_CONFIRM || link == MUSE_LINK_PAIRING || ble_server_has_connection()) return 'P';
    if (!muse_link_ble_started() || !ble_server_is_advertising()) return 'B';
    return 0;
}

bool mo_waiting_for_phone(void)
{
    return !pairing_block() && !muse_link_token_stored();
}

static bool unpaired(void)
{
    return !pairing_block();
}

static bool commit(char *token)
{
    if (!muse_link_setup_gate_take(500)) return false;
    bool ok = unpaired() && !muse_link_set_up_or_unreadable() && muse_link_sdk_token_set(token);
    muse_link_setup_gate_give();
    return ok;
}

// Only retain the sealed packet while the user compares the two displays.
// Never accept a second packet for the same temporary key.
static enum phase run_import(psa_key_id_t *key, char token[MO_TOKEN + 1])
{
    uint8_t pub[MO_PUBLIC];
    char fp[9] = {0};
    unsigned length;
    if (!unpaired() || muse_link_set_up_or_unreadable()) return LOCKED;
    if (!mo_new_key(key, pub)) return FAILED;
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&mux);
    if (flow.phase == STARTING) {
        memcpy(flow.pub, pub, sizeof pub);
        flow.until = now + 120000000;
        flow.phase = READY;
    }
    portEXIT_CRITICAL(&mux);

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(50));
        now = esp_timer_get_time();
        portENTER_CRITICAL(&mux);
        enum phase phase = flow.phase;
        bool allowed = flow.permitted;
        bool expired = now >= flow.until;
        portEXIT_CRITICAL(&mux);
        if (phase == CANCELLED) return CANCELLED;
        if (!allowed || !unpaired()) return LOCKED;
        if (expired) return TIMEOUT;
        if (phase == CHECKING) {
            if (!mo_open(*key, pub, flow.packet, token)) return FAILED;
            bool valid = identity_sdk_token_valid(token) && token_fp_parts(token, &length, fp) &&
                         length == MO_TOKEN && strlen(fp) == 8;
            mbedtls_platform_zeroize(token, MO_TOKEN + 1);
            if (!valid) return INVALID;
            portENTER_CRITICAL(&mux);
            if (flow.phase == CHECKING) {
                memcpy(flow.proposed, fp, sizeof fp);
                flow.until = now + 90000000;
                flow.phase = memcmp(fp, flow.current, 8) ? PROMPT : SAME;
            }
            portEXIT_CRITICAL(&mux);
        } else if (phase == APPROVED) {
            if (!mo_open(*key, pub, flow.packet, token)) return FAILED;
            return commit(token) ? SAVED : FAILED;
        } else if (phase == SAME) return SAME;
    }
}

static void import_task(void *arg)
{
    (void)arg;
    psa_key_id_t key = PSA_KEY_ID_NULL;
    char token[MO_TOKEN + 1] = {0};
    enum phase result = run_import(&key, token);
    mbedtls_platform_zeroize(token, sizeof token);
    psa_destroy_key(key);
    portENTER_CRITICAL(&mux);
    memset(flow.pub, 0, sizeof flow.pub);
    memset(flow.packet, 0, sizeof flow.packet);
    memset(flow.proposed, 0, sizeof flow.proposed);
    flow.phase = result;
    flow.running = false;
    portEXIT_CRITICAL(&mux);
    vTaskDelete(NULL);
}

static esp_err_t transfer(const esp_iris_rpc_request_t *rq, uint8_t *out,
                          size_t cap, size_t *len, void *ctx)
{
    unsigned method = (uintptr_t)ctx;
    bool launch = false;
    if (cap < 9 + MO_PUBLIC || rq->payload_size != (method == SUBMIT ? MO_PACKET : 0))
        return ESP_ERR_INVALID_SIZE;
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&mux);
    bool permitted = flow.permitted;
    if (permitted && method == BEGIN && !flow.running && flow.phase != SAVED) {
        launch = flow.running = true;
        flow.phase = STARTING;
    } else if (permitted && method == SUBMIT && flow.phase == READY && now < flow.until) {
        memcpy(flow.packet, rq->payload, MO_PACKET);
        flow.phase = CHECKING;
    } else if (method == CANCEL && flow.running && flow.phase != APPROVED) {
        flow.phase = CANCELLED;
    }
    out[0] = permitted ? flow.phase : LOCKED;
    memcpy(out + 1, permitted && flow.current[0] ? flow.current : "--------", 8);
    if (!permitted) out[1] = flow.blocked ? flow.blocked : 'I';
    *len = 9;
    if (out[0] == READY) {
        memcpy(out + 9, flow.pub, MO_PUBLIC);
        *len += MO_PUBLIC;
    } else if (out[0] == PROMPT) {
        memcpy(out + 9, flow.proposed, 8);
        *len += 8;
    }
    portEXIT_CRITICAL(&mux);
    if (launch && xTaskCreate(import_task, "mo_import", 16384, NULL, 4, NULL) != pdPASS) {
        portENTER_CRITICAL(&mux);
        flow.running = false;
        out[0] = flow.phase = FAILED;
        portEXIT_CRITICAL(&mux);
    }
    return ESP_OK;
}

void mo_provision_init(void)
{
    for (uintptr_t method = STATUS; method <= CANCEL; ++method) {
        esp_err_t err = esp_iris_rpc_register(SERVICE, method, transfer, (void *)method);
        if (err != ESP_OK) {
            ESP_ERROR_CHECK_WITHOUT_ABORT(err);
            return;
        }
    }
}

bool mo_provision_prompt(bool covered, char fp[9])
{
    static bool initialized;
    uint8_t reason = covered ? 'U' : pairing_block();
    if (!reason && muse_link_token_stored()) reason = 'T';
    bool permit = !reason;
    if (permit && !initialized) {
        char current[9] = {0};
        unsigned n;
        muse_link_sdk_token_fp(&n, current);
        portENTER_CRITICAL(&mux);
        memcpy(flow.current, current, sizeof current);
        portEXIT_CRITICAL(&mux);
        initialized = true;
    }
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&mux);
    flow.blocked = reason;
    flow.permitted = permit;
    bool pending = permit && flow.phase == PROMPT && now < flow.until;
    if (pending) memcpy(fp, flow.proposed, 9);
    portEXIT_CRITICAL(&mux);
    return pending;
}

void mo_provision_decide(bool accept, const char *displayed)
{
    int64_t now = esp_timer_get_time();
    bool allowed = unpaired();
    portENTER_CRITICAL(&mux);
    if (flow.phase == PROMPT && !memcmp(displayed, flow.proposed, 9)) {
        flow.phase = accept && allowed && flow.permitted && now < flow.until ? APPROVED : CANCELLED;
    }
    portEXIT_CRITICAL(&mux);
}
