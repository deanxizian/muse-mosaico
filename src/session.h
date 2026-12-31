#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

enum { MO_ENDPOINT_SIZE = 24 };
bool mo_socks_endpoint(const uint8_t data[6], char host[16], uint16_t *port);

typedef enum {
    NET_BOOT, NET_NEED_KEY, NET_PAIR, NET_PAIRING, NET_REPAIR,
    NET_NO_WIFI, NET_CONNECTING, NET_ONLINE, NET_FAILED
} mo_link;

typedef enum {
    IDLE, RECORDING, WAITING, REPLY, FAILURE, DIALING, CALL_READY, CALL_HEAR,
    CALL_WAIT, CALL_SPEAK, HANGING_UP
} mo_phase;

typedef enum {
    NONE, SETUP, NETWORK, OPEN_SETTINGS, HOME, SDK_KEY, BRIGHTER, DIMMER,
    LOUDER, SOFTER, SPEAKER, SCREEN_TIMEOUT, PRESS, RELEASE, READ_LAST, CLOSE_TEXT,
    PREV_TEXT, NEXT_TEXT, CONNECTION, PAIRING, DIAL, HANGUP, IMPORT_ACCEPT, IMPORT_CANCEL
} mo_action;

typedef struct {
    mo_link link;
    mo_phase phase;
    bool wifi, charging, usb, speaker, guarded;
    int brightness, minimum, volume, sleep_s, battery;
    int minute; // local minutes since midnight, -1 until synchronized
    float level;
    const char *device, *caption, *reply;
    uint32_t revision;
    bool shortened;
    char pending_fp[9], proxy[MO_ENDPOINT_SIZE];
} mo_state;

typedef struct {
    bool down, reading;
    uint32_t revision;
    size_t offset;
} mo_session;

typedef struct {
    const char *status, *button, *hint;
    mo_action action, call;
    bool live, caption, voice;
} mo_face;

enum { PAGE_BYTES = 960 };
mo_face mo_present(const mo_state *s);
mo_action mo_touch(mo_session *m, const mo_state *s, bool down);
void mo_session_sync(mo_session *m, const mo_state *s);
int mo_local_minute(int64_t unix_s, int utc_offset_min);
int mo_server_minute(int64_t server_s, int64_t since_us, int64_t now_us, int offset_min);
int mo_adjust(mo_action what, const mo_state *s);
size_t mo_boundary(const char *text, size_t start);
size_t mo_previous(const char *text, size_t start);
const char *mo_detail(const char *text);
const char *mo_menu(const char *text);
const char *mo_chinese(const char *msg);
