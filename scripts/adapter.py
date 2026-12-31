"""Attach our view to the pinned SDK during CMake configure, leaving its checkout clean."""
from pathlib import Path
import sys
from side_chat import SELECT_CHAT, SESSION_EDITS, CALL_EDITS

source, dest = map(Path, sys.argv[1:])
dest.mkdir(parents=True, exist_ok=True)

def generate(file, edits, appendix="", transform=None, folder=source):
    body = (folder / file).read_text()
    for old, new in edits:
        if body.count(old) != 1:
            raise SystemExit(f"Unexpected SDK revision in {file} at {old!r}")
        body = body.replace(old, new)
    if transform:
        body = transform(body)
    out = dest / file
    out.parent.mkdir(parents=True, exist_ok=True)
    body += appendix
    if not out.exists() or out.read_text() != body:
        out.write_text(body)

# The pinned SDK declares vm_api_on_date() for all profiles but compiles its
# definition, storage and HTTPS dispatch only for the timer-wake profile.
# Include just those three blocks. No daily-wake tasks or auth changes.
def enable_date_callback(body):
    for anchor in ("static void (*s_date_hook)(int64_t);", "void vm_api_on_date(void (*hook)(int64_t date_s)) {",
                   "        void (*hook)(int64_t) = s_date_hook;"):
        begin = "#if CONFIG_HOMEHUB_DAILY_WAKE\n" + anchor
        if body.count(begin) != 1:
            raise SystemExit(f"Unexpected date callback guard near {anchor}")
        body = body.replace(begin, "#if CONFIG_HOMEHUB_DAILY_WAKE || MO_DISPLAY_CLOCK\n" + anchor)
    return body

generate("vm_api.c", [('#include "vm_api.h"', '#include "vm_api.h"\n#define MO_DISPLAY_CLOCK 1')],
         transform=enable_date_callback, folder=source.parents[1] / "main")

# Apply both defaults before the board initializes display and audio drivers.
# Volume and brightness are per-session. An explicit speaker mute still persists.
generate("boards/board_esp_mosaico.c", [
    ('#include "muse_settings.h"', '#include "muse_settings.h"\n#include "defaults.h"'),
    ('{0x51, (uint8_t[]){0xFF}, 1, 0},', '{0x51, (uint8_t[]){MO_BOOT_BRIGHTNESS * 255 / 100}, 1, 0},'),
])

generate("muse_chat_session.cpp", SESSION_EDITS)
generate("muse_voice_call.cpp", CALL_EDITS)
generate("muse_settings.c", [
    ('    load_chat();', SELECT_CHAT),
    ('if (!id || !session_id_ok(id)) {', 'if (!id || !id[0] || !session_id_ok(id)) {'),
    ('#include "muse_settings.h"', '#include "muse_settings.h"\n#include "defaults.h"\n#include "muse_chat_priv.h"\nvoid mo_clock_init(void);'),
    ("esp_err_t muse_settings_init(void)\n{", "esp_err_t muse_settings_init(void)\n{\n    mo_clock_init();"),
    (".volume = CONFIG_MUSE_DEFAULT_VOLUME,", ".volume = MO_BOOT_VOLUME,"),
    (".brightness = 100,", ".brightness = MO_BOOT_BRIGHTNESS,"),
    ('    load_u8("volume", &s.volume);', '    s.volume = MO_BOOT_VOLUME;'),
    ('    load_u8("bright", &s.brightness);', '    s.brightness = MO_BOOT_BRIGHTNESS;'),
])

# The left control can only end a call. An event arriving late in idle
# must never be interpreted as a new talk-button press.
generate("muse_input.c", [
    ('bool muse_input_call(void)\n{', """bool mo_end_call(void);
bool mo_end_call(void)
{
    if (!muse_voice_in_call()) return true;
    muse_input_event_t ev = { .type = MUSE_PTT_END_CALL, .epoch = muse_input_call_epoch(),
                              .at_us = esp_timer_get_time() };
    return s_queue && xQueueSend(s_queue, &ev, pdMS_TO_TICKS(20)) == pdTRUE;
}

bool muse_input_call(void)
{""")
])

# Preserve the SDK's mic event, listener and flush ordering, including
# non-LVGL pictures. Restrict our indicator to this board's 480 px panel.
capture_include = ('#include "muse_mic_ring.h"', '#include "muse_mic_ring.h"\n#include "capture.h"')
generate("muse_mic_ring.c", [
    capture_include,
    ('    /* Each row is at most two short runs', """    if (s_ring_w == 480 && s_ring_h == 480) {
        mo_capture_paint(dst, stride, x, y, w, rows, true);
        return;
    }
    /* Each row is at most two short runs""")
])

generate("muse_ui.c", [
    capture_include,
    ('    for (int y = a->y1; ring && y <= a->y2; y++) {', """    if (ring && s_w == 480 && s_h == 480) {
        mo_capture_paint(base, (int)stride, a->x1, a->y1, w, lv_area_get_height(a),
                         cf == LV_COLOR_FORMAT_RGB565_SWAPPED);
        return;
    }
    for (int y = a->y1; ring && y <= a->y2; y++) {"""),
    ('    for (int k = 0; k < RING_SLABS; k++) {', """    if (s_w == 480 && s_h == 480) {
        lv_area_t mic = { MO_MIC_X - MO_MIC_R, MO_MIC_Y - MO_MIC_R,
                          MO_MIC_X + MO_MIC_R - 1, MO_MIC_Y + MO_MIC_R - 1 };
        lv_obj_invalidate_area(scr, &mic);
        return;
    }
    for (int k = 0; k < RING_SLABS; k++) {"""),
    ("bool enabled = s_swipe_enabled && !s_touch_talk_down && !s_volume_swiping;", "bool enabled = false;"),
    ("s_ndots = s_tv ? latest + (s_home ? 3 : 2) : 0;", "s_ndots = 0; (void)latest;"),
    ("lv_tileview_set_tile(s_tv, s_face, muse_board->epaper ? LV_ANIM_OFF : LV_ANIM_ON);",
     "lv_tileview_set_tile(s_tv, s_face, LV_ANIM_OFF);"),
    ('#include "muse_ui.h"', '#include "muse_ui.h"\n#include "port.h"'),
    ("    build_overlays();", """    build_overlays();
    mo_unbind_volume_swipes(s_face, s_canvas, on_volume_swipe);
    mo_device_mount(s_face, mo_settings_home(), s_canvas, move_muse);
    lv_obj_set_style_text_font(s_pair_title, mo_font(), 0);
    lv_obj_set_style_text_font(s_pair_hint, mo_font(), 0);
    lv_obj_set_style_text_font(s_pair_code, mo_font(), 0);"""),
    ("    sync_card();   /* a keypad opened since", """    mo_device_update(s_name, lv_tileview_get_tile_active(s_tv) == s_settings,
                     muse_ui_card_shown() || s_image_dsc.data || muse_passcode_ui_covering());
    sync_card();   /* a keypad opened since"""),
    ("    update_status(mode, now);\n}\n\n#define MODE_WATCH_MS", "}\n\n#define MODE_WATCH_MS"),
    ("const char *shown = muse_lang_menu(code), *shown_hint = muse_lang_menu(hint);",
     "const char *shown = mo_chinese(code), *shown_hint = mo_chinese(hint);"),
    ("lv_label_set_text(s_pair_title, muse_lang_menu(title));", "lv_label_set_text(s_pair_title, mo_chinese(title));"),
])
def settings_ui(body):
    """Share Mosaico's header, font and navigation with the SDK's form handlers."""
    def splice(start, end, content):
        nonlocal body
        if body.count(start) != 1:
            raise SystemExit(f"Unexpected settings layout at {start}")
        a = body.index(start)
        b = body.index(end, a + len(start))
        body = body[:a] + content + body[b:]

    splice("/* Every Settings font carries", "static lv_obj_t *note(", """
static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text)
{
    (void)font;
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, mo_font(), 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, text);
    return l;
}

static void set_text(lv_obj_t *l, const char *text)
{
    if (strcmp(lv_label_get_text(l), text)) lv_label_set_text(l, text);
}

""")
    splice("/* A label's font with", "/* A 172 px", "")
    splice("static void on_gesture(", "static void on_back(", """
static void catch_swipes(lv_obj_t *p)
{
    lv_obj_remove_flag(p, LV_OBJ_FLAG_GESTURE_BUBBLE);
}

""")
    splice('    char text[48];\n    snprintf(text, sizeof(text), "%s%s", back ?', '    if (back) {', """
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(p, lv_color_hex(0), 0);
    lv_obj_t *hit = back ? mo_header(p, title, NULL) : NULL;
""")
    splice("static lv_obj_t *back_button(", "static void build_text_page(", "")
    splice("    lv_obj_t *back = back_button(s_text);", "    const lv_font_t *font =", """
    lv_obj_t *back = mo_header(s_text, "", &s_text_title);
    lv_obj_set_clickable(back, true);
    lv_obj_add_event_cb(back, on_back, LV_EVENT_CLICKED, NULL);
    lv_obj_set_width(s_text_title, 350);
    lv_label_set_long_mode(s_text_title, LV_LABEL_LONG_MODE_DOTS);

""")
    # Move destructive actions away from the proxy controls.
    splice('    button(list, "Change password",', '    row(list, NULL, "Configure Proxy"', "")
    splice('    s_proxy_status = note(list, "Cloud connections', '    show(s_proxy);', """
    s_proxy_status = note(list, "");
    button(list, "Change password", COLOR_ACCENT, on_saved_pass, NULL);
    s_forget_armed_us = 0;
    button(list, "Forget network", COLOR_DANGER, on_saved_forget, &s_forget_lbl);
""")
    for prefix in ("Muse remembers up to", "Pair with the Muse app to use", "When on, Muse is visible"):
        splice('    note(list, "' + prefix, '\n', "")
    # Place the connection test and the active credential before optional overrides.
    splice('    row(list, NULL, "Server", &s_muse_host', '\n}', """
    button(list, "Test connection", COLOR_ACCENT, on_muse_test, NULL);
    row(list, NULL, "SDK token", &s_muse_sdk_token, on_muse_sdk_token, NULL);
    row(list, NULL, "Server", &s_muse_host, on_muse_host, NULL);
    row(list, NULL, "VM ID", &s_muse_vm, on_muse_vm, NULL);
    row(list, NULL, "Device token", &s_muse_token, on_muse_token, NULL);""")
    for old, new in (("0x3a3358", "0x292D37"), ("0x2a2345", "0x292D37")):
        body = body.replace(old, new)
    return body

palette = {
    "TEXT": ("f2efff", "F3F5FA"), "DIM": ("8b84a8", "A6ACBB"),
    "CARD": ("1a1530", "191B22"), "CARD_PRESSED": ("2e2552", "292D37"),
    "ACCENT": ("a77dff", "79F5CC"), "OK": ("6ff0bf", "79F5CC"),
    "WARN": ("ffb45c", "FFCB7A"), "DANGER": ("ff5c5c", "FF827F"),
}
colors = [(f"#define COLOR_{k} 0x{a}", f"#define COLOR_{k} 0x{b}") for k,(a,b) in palette.items()]

# Translate the UI literals at build time. Never run SSIDs or typed data through a dictionary.
from menu_zh import translate

generate("muse_settings_ui.c", colors + [
    ('#include "muse_settings_ui.h"', '#include "muse_settings_ui.h"\n#include "panel.h"'),
    ("s_list_w = chord < list_w ? chord : list_w;", """(void)chord; (void)list_w;
    s_list_w = 432; s_list_top = 90; s_row_h = 64; s_radius = 22;
    s_pad = 18; s_gap = 10; s_value_w = 215; s_menu_factor = 1.0;"""),
    ("s_font_label = &label_fb;", "s_font_label = mo_font();"),
    ("s_font_value = &value_fb;", "s_font_value = mo_font();"),
    ("lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_OFF);\n    *list_out = list;",
     """lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_bg_color(list, lv_color_hex(COLOR_ACCENT), LV_PART_SCROLLBAR);
    lv_obj_set_style_width(list, 3, LV_PART_SCROLLBAR);
    *list_out = list;"""),
    ("lv_obj_set_style_text_font(s_text_ta, settings_font(&lv_font_montserrat_16), LV_PART_TEXTAREA_PLACEHOLDER);",
     "lv_obj_set_style_text_font(s_text_ta, mo_font(), LV_PART_TEXTAREA_PLACEHOLDER);"),
    ("T(muse_link_state_name(muse_link_state()))", "mo_menu(muse_link_state_name(muse_link_state()))"),
    ("T(muse_chat_state_name(h.state))", "mo_menu(muse_chat_state_name(h.state))"),
    ("strlcpy(buf, muse_chat_state_name(h.state),", "strlcpy(buf, mo_menu(muse_chat_state_name(h.state)),"),
    ('sdk_fp[0] ? "Set, %u chars\\n%s" : "Set, %u chars", sdk_len, sdk_fp',
     'sdk_fp[0] ? "%u  /  %s" : "%u", sdk_len, sdk_fp'),
    # Keep the custom panel inside the SDK's own page. A back tap switches
    # visibility synchronously, with no old menu visible for a frame.
    ('    s_home = page(tile, "Settings", false, &list);',
     '    s_home = page(tile, "Settings", false, &list);\n    lv_obj_set_hidden(list, true);'),
    ('w.ssid, w.detail);\n        break;\n    case MUSE_WIFI_CONNECTED:',
     'w.ssid, mo_menu(w.detail));\n        break;\n    case MUSE_WIFI_CONNECTED:'),
    ('w.ssid, w.detail);\n        break;\n    }\n    set_text(s_wifi_status,',
     'w.ssid, mo_menu(w.detail));\n        break;\n    }\n    set_text(s_wifi_status,'),
    ('mo_menu(muse_chat_state_name(h.state)), h.detail);',
     'mo_menu(muse_chat_state_name(h.state)), mo_detail(h.detail));'),
], """
lv_obj_t *mo_settings_home(void)
{
    return s_home;
}

void mo_token_keyboard(void)
{
    if (s_current == s_muse) on_muse_sdk_token(NULL);
}
""", lambda body: translate(settings_ui(body)))
