#include "port.h"
#include "provision.h"
#include "usb_proxy.h"
#include "muse_passcode_ui.h"
#include "muse_ui.h"
#include "muse_input.h"
#include "muse_link.h"
#include "muse_settings.h"
#include "muse_settings_ui.h"
#include "muse_review.h"
#include "muse_clock.h"
#include "muse_wifi.h"
#include "muse_voice.h"
#include "muse_voice_call.h"
#include "muse_state.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "vm_api.h"
#include <string.h>
#include <time.h>

#ifndef MOSAICO_UTC_OFFSET_MINUTES
#define MOSAICO_UTC_OFFSET_MINUTES 480
#endif

static char *history;
static char caption[MUSE_CAPTION_MAX];
static uint32_t caption_version;
static muse_review_snapshot_t previous;
static bool needs_key, changed;
static char pending[9], proxy[MO_ENDPOINT_SIZE];

// This anchor only drives the display. Never change the TLS or account clock.
// The daily-wake build has its own consumer of this hook and is excluded by CMake.
static portMUX_TYPE time_lock = portMUX_INITIALIZER_UNLOCKED;
static int64_t server_s, received_us;

static void on_server_date(int64_t utc_s)
{
    int64_t now = esp_timer_get_time();
    if (mo_server_minute(utc_s, now, now, 0) < 0) return;
    portENTER_CRITICAL(&time_lock);
    server_s = utc_s;
    received_us = now;
    portEXIT_CRITICAL(&time_lock);
}

void mo_clock_init(void)
{
    vm_api_on_date(on_server_date);
}

static int clock_minute(int64_t now)
{
    static int last_source;
    struct tm local;
    int minute, source;
    if (muse_clock_local(&local)) {
        minute = local.tm_hour * 60 + local.tm_min;
        source = 1;
    } else {
        portENTER_CRITICAL(&time_lock);
        int64_t epoch = server_s, at = received_us;
        portEXIT_CRITICAL(&time_lock);
        minute = mo_server_minute(epoch, at, now, MOSAICO_UTC_OFFSET_MINUTES);
        source = 2;
        if (minute < 0) {
            minute = mo_local_minute(time(NULL), MOSAICO_UTC_OFFSET_MINUTES);
            source = minute < 0 ? 0 : 3;
        }
    }
    if (source != last_source) {
        last_source = source;
        if (minute >= 0) ESP_LOGI("mo_ui", "clock source %s %02d:%02d",
            source == 1 ? "phone" : source == 2 ? "https" : "rtc", minute / 60, minute % 60);
    }
    return minute;
}

static void send(mo_action a, int value)
{
    switch (a) {
    case IMPORT_ACCEPT: case IMPORT_CANCEL:
        if (proxy[0]) mo_proxy_decide(a == IMPORT_ACCEPT, proxy);
        else mo_provision_decide(a == IMPORT_ACCEPT, pending);
        memset(proxy, 0, sizeof proxy);
        memset(pending, 0, sizeof pending);
        break;
    case DIAL:
        if (!muse_voice_in_call() && !muse_input_call()) muse_state_set_caption("%s", "CALL FAILED");
        break;
    case HANGUP:
        if (!mo_end_call()) muse_state_set_caption("%s", "请再点一次结束通话");
        break;
    case PRESS:
        muse_ui_set_swipe_enabled(false);
        muse_input_touch_talk(true);
        break;
    case RELEASE:
        if (value) muse_input_note_touch_tap();
        muse_input_touch_talk(false);
        muse_ui_set_swipe_enabled(true);
        break;
    case OPEN_SETTINGS: muse_ui_goto("settings"); break;
    case PAIRING: muse_ui_goto("settings/bluetooth"); break;
    case NETWORK: muse_ui_goto("settings/wifi"); break;
    case CONNECTION: muse_ui_goto("settings/muse"); break;
    case SDK_KEY:
        muse_ui_goto("settings/muse");
        mo_token_keyboard();
        break;
    case HOME: muse_ui_show_face(); break;
    case BRIGHTER: case DIMMER: muse_settings_set_brightness(value); break;
    case LOUDER: case SOFTER: muse_settings_set_volume(value); break;
    case SPEAKER: muse_settings_set_speaker_on(value != 0); break;
    case SCREEN_TIMEOUT: muse_settings_set_sleep_s(value); break;
    default: break;
    }
}

static mo_phase current_phase(void)
{
    switch (muse_voice_call_view()) {
    case MUSE_VOICE_VIEW_CONNECTING: return DIALING;
    case MUSE_VOICE_VIEW_READY: return CALL_READY;
    case MUSE_VOICE_VIEW_LISTENING: return CALL_HEAR;
    case MUSE_VOICE_VIEW_THINKING: case MUSE_VOICE_VIEW_WORKING: return CALL_WAIT;
    case MUSE_VOICE_VIEW_SPEAKING: return CALL_SPEAK;
    case MUSE_VOICE_VIEW_ENDING: return HANGING_UP;
    default: break;
    }
    if (muse_voice_in_call()) return CALL_READY;
    switch (muse_state_mode(NULL)) {
    case MUSE_MODE_LISTENING: return RECORDING;
    case MUSE_MODE_THINKING: return WAITING;
    case MUSE_MODE_SPEAKING: return REPLY;
    case MUSE_MODE_ERROR: return FAILURE;
    default: return IDLE;
    }
}

static mo_link link_status(muse_wifi_state_t wifi)
{
    muse_link_state_t l = muse_link_state();
    if (l == MUSE_LINK_PAIRING || l == MUSE_LINK_CONFIRM) return NET_PAIRING;
    if (needs_key) return NET_NEED_KEY;
    if (changed) return NET_REPAIR;
    if (l == MUSE_LINK_BOOT) return NET_BOOT;
    if (l == MUSE_LINK_UNPAIRED || mo_waiting_for_phone()) return NET_PAIR;
    if (wifi == MUSE_WIFI_CONNECTING) return NET_CONNECTING;
    if (wifi != MUSE_WIFI_CONNECTED) return NET_NO_WIFI;
    return l == MUSE_LINK_ONLINE ? NET_ONLINE : l == MUSE_LINK_CONNECTING ? NET_CONNECTING : NET_FAILED;
}

static void refresh_history(void)
{
    muse_review_snapshot_t meta;
    muse_review_snapshot(NULL, 0, &meta);
    if (meta.revision == previous.revision && meta.epoch == previous.epoch &&
        meta.withdrawn == previous.withdrawn && meta.available == previous.available) return;
    if (history) {
        memset(history, 0, MUSE_REVIEW_CAP + 1);
        muse_review_snapshot(history, MUSE_REVIEW_CAP + 1, &meta);
    }
    if (meta.epoch != previous.epoch || meta.withdrawn != previous.withdrawn) {
        // Invalidate any copy that belongs to another account or a withdrawn message.
        memset(caption, 0, sizeof caption);
    }
    previous = meta;
}

void mo_device_mount(lv_obj_t *face, lv_obj_t *settings, lv_obj_t *canvas, void (*position)(int,int))
{
    history = heap_caps_calloc(MUSE_REVIEW_CAP + 1, 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    ESP_LOGI("mo_ui", "boot brightness=%d volume=%d", muse_settings_brightness(), muse_settings_volume());
    mo_provision_init();
    mo_proxy_init();
    mo_mount(face, settings, canvas, (mo_driver){send, position});
    muse_state_set_page(32, 3);
    muse_state_set_cjk_page(22, 3);
    muse_voice_call_set_page(60);
}

void mo_device_update(const char *ble_name, bool settings, bool guarded)
{
    static int64_t last_update, last_identity;
    static bool call_visible;
    static int minute = -1;
    int64_t now = esp_timer_get_time();
    // 25 Hz maximum. Always deliver modal transitions so a held touch is released.
    if (!guarded && !settings && last_update && now - last_update < 30000) return;
    int64_t interval = now - last_update;
    last_update = now;
    if (!last_identity || now - last_identity >= 1000000) {
        last_identity = now;
        needs_key = !muse_link_sdk_token();
        changed = !needs_key && muse_link_sdk_token_changed();
        minute = clock_minute(now);
    }
    muse_wifi_status_t wifi;
    muse_wifi_status(&wifi);
    muse_power_t p = muse_state_power();
    muse_state_caption(caption, sizeof caption, &caption_version);
    refresh_history();
    mo_state s = {
        .link = link_status(wifi.state), .phase = current_phase(), .device = ble_name,
        .guarded = guarded || muse_state_asleep(), .level = muse_state_level(),
        .wifi = wifi.state == MUSE_WIFI_CONNECTED, .speaker = muse_settings_speaker_on(),
        .charging = p.charging, .usb = p.usb, .battery = p.battery_pct, .minute = minute,
        .volume = muse_settings_volume(), .brightness = muse_settings_brightness(),
        .minimum = muse_settings_brightness_min(), .sleep_s = muse_settings_sleep_s(),
        .caption = caption, .reply = previous.available && history ? history : "",
        .revision = previous.revision, .shortened = previous.shortened
    };
    // Only flag long gaps between UI ticks during an active on-screen
    // call. No message, identity, sound level or transcript is logged.
    bool visible = !settings && !s.guarded && s.phase >= DIALING && s.phase < HANGING_UP;
    if (visible && call_visible && interval >= 1500000)
        ESP_LOGW("mo_ui", "call frame gap %u ms", (unsigned)(interval / 1000));
    call_visible = visible;
    bool covered = guarded || muse_passcode_ui_locked_face();
    bool token_prompt = mo_provision_prompt(covered, s.pending_fp);
    bool proxy_prompt = mo_proxy_prompt(&wifi, covered || token_prompt || s.phase >= DIALING ||
                                       s.phase == RECORDING, s.proxy);
    if (token_prompt || proxy_prompt) {
        if (muse_state_asleep()) muse_state_set_asleep(false);
        muse_state_poke();
        s.guarded = true;
    }
    memcpy(pending, s.pending_fp, sizeof pending);
    memcpy(proxy, s.proxy, sizeof proxy);
    mo_frame(&s, settings, muse_settings_ui_in_subpage());
    if (!settings && !s.guarded && (mo_present(&s).caption || muse_state_hint_pending()))
        muse_state_caption_shown();
}
