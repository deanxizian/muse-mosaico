#include "panel.h"
#include <stdio.h>
#include <string.h>

LV_FONT_DECLARE(muse_font_cjk_noto_16)
#define FG 0xF3F5FA
#define DIM 0xA6ACBB
#define SLATE 0x191B22
#define RAISED 0x292D37
#define MINT 0x79F5CC
#define MINT_PRESSED 0x43C69A
#define DISABLED_BG 0x303239
#define INK 0x061610
#define GOLD 0xFFCB7A


typedef lv_obj_t widget;
static lv_font_t text_font, action_font, status_font;
static struct {
    mo_session session;
    mo_driver driver;
    mo_state state;
    mo_action push_action, call_action;
    widget *time, *status, *wifi, *charge, *percent;
    widget *hint, *transcript, *words, *primary, *action, *bars[5];
    widget *controls, *dial, *phone, *call_text, *connect, *symbol, *connect_text;
    widget *light, *sound, *screen_time, *speaker, *network, *key;
    widget *sheet, *title, *scroll, *body, *back, *next, *page, *guide;
    widget *transfer, *fingerprint, *heading, *kind, *line1, *line2;
    uint32_t opened, pressed_at, dialed_at, lit_at, connected_at;
    mo_action lit, active;
    bool held;
    bool dialed;
    bool keep_call_frame;
    bool armed;
    int size;
    char page_buffer[PAGE_BYTES + 1];
} ui;

static const lv_font_t *const small = &lv_font_montserrat_16;
static const lv_font_t *const normal = &lv_font_montserrat_20;
static const lv_font_t *const icon = &lv_font_montserrat_24;
static void clicked(lv_event_t *e);
static void primary_event(lv_event_t *e);
static void call_event(lv_event_t *e);
static void feedback(mo_face face);
static void display_sheet(mo_action what);
static void render(const mo_state *s);

const lv_font_t *mo_font(void)
{
    if (!text_font.fallback) {
        text_font = lv_font_montserrat_20;
        text_font.fallback = &muse_font_cjk_noto_16;
    }
    return &text_font;
}

static void show(widget *w, bool visible)
{
    if (lv_obj_is_hidden(w) == visible) lv_obj_set_hidden(w, !visible);
}

static void write_label(widget *w, const char *s)
{
    if (strcmp(lv_label_get_text(w), s) != 0) lv_label_set_text(w, s);
}

static void color(widget *w, uint32_t rgb)
{
    if (!lv_color_eq(lv_obj_get_style_text_color(w, 0), lv_color_hex(rgb)))
        lv_obj_set_style_text_color(w, lv_color_hex(rgb), 0);
}

static void paint(widget *w, uint32_t rgb)
{
    if (!lv_color_eq(lv_obj_get_style_bg_color(w, 0), lv_color_hex(rgb)))
        lv_obj_set_style_bg_color(w, lv_color_hex(rgb), 0);
}

static widget *box(widget *parent, int x, int y, int w, int h, int radius, uint32_t bg)
{
    widget *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(bg), 0);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
    lv_obj_set_scroll_chain_hor(o, true);
    return o;
}

static widget *label(widget *parent, const char *s, const lv_font_t *font, uint32_t rgb,
                     lv_align_t edge, int x, int y)
{
    widget *o = lv_label_create(parent);
    lv_obj_set_style_text_font(o, font, 0);
    lv_obj_set_style_text_color(o, lv_color_hex(rgb), 0);
    lv_label_set_text(o, s);
    lv_obj_set_clickable(o, false);
    lv_obj_align(o, edge, x, y);
    return o;
}

static widget *center(widget *parent, const char *s, const lv_font_t *font, uint32_t rgb)
{
    return label(parent, s, font, rgb, LV_ALIGN_CENTER, 0, 0);
}

static void tappable(widget *o, mo_action action)
{
    lv_obj_set_clickable(o, true);
    lv_obj_add_event_cb(o, clicked, LV_EVENT_CLICKED, (void *)(intptr_t)action);
    lv_obj_set_style_bg_color(o, lv_color_hex(0x363B46), LV_STATE_PRESSED);
}

static widget *button(widget *parent, int x, int y, int w, int h, int round,
                      const char *s, const lv_font_t *font, mo_action action)
{
    widget *o = box(parent, x, y, w, h, round, SLATE);
    tappable(o, action);
    return center(o, s, font, FG);
}

widget *mo_header(widget *page, const char *title, widget **caption)
{
    widget *hit = box(page, 24, 20, 52, 52, 26, SLATE);
    center(hit, LV_SYMBOL_LEFT, normal, FG);
    lv_obj_set_style_bg_color(hit, lv_color_hex(RAISED), LV_STATE_PRESSED);
    widget *text = label(page, title, mo_font(), FG, LV_ALIGN_TOP_LEFT, 94, 34);
    if (caption) *caption = text;
    return hit;
}

// Keep digits in fixed columns on the status row and the call timer.
static bool tabular_digits(const lv_font_t *font, lv_font_glyph_dsc_t *g,
                           uint32_t code, uint32_t next)
{
    const lv_font_t *base = font == &status_font ? icon : normal;
    if (!base->get_glyph_dsc(base, g, code, next)) return false;
    if ((code >= '0' && code <= '9') || (font == &status_font && code == '-')) {
        int column = font == &status_font ? 16 : 14;
        g->ofs_x += (column - (int)g->adv_w) / 2;
        g->adv_w = column;
    }
    return true;
}

static bool connected(mo_phase phase)
{
    return phase >= CALL_READY && phase <= CALL_SPEAK;
}

enum { STATUS_Y = 46 };

static void build_status(widget *root)
{
    // Leave the middle of the row clear for the capture indicator.
    status_font = *icon;
    status_font.get_glyph_dsc = tabular_digits;
    int top = STATUS_Y - status_font.line_height / 2;
    ui.time = label(root, "", &status_font, FG, LV_ALIGN_TOP_LEFT, 31, top);
    ui.wifi = label(root, LV_SYMBOL_WIFI, normal, FG, LV_ALIGN_TOP_LEFT, 114, STATUS_Y - 11);
    ui.status = label(root, "", mo_font(), DIM, LV_ALIGN_TOP_MID, 0, STATUS_Y - 12);

    // Right-align the percentage. The charging symbol only uses the space
    // on its left, so connecting USB never shifts the text or the gear.
    widget *power = box(root, 312, top, 88, status_font.line_height, 0, 0);
    lv_obj_set_flex_flow(power, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(power, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(power, 5, 0);
    ui.charge = center(power, LV_SYMBOL_CHARGE, small, DIM);
    ui.percent = center(power, "", &status_font, FG);

    // The gear shares the same visual weight as Wi-Fi. Keep a generous
    // touch area and show its circular background only while pressed.
    widget *settings = box(root, 404, STATUS_Y - 30, 60, 60, 30, 0);
    tappable(settings, OPEN_SETTINGS);
    center(settings, LV_SYMBOL_SETTINGS, icon, FG);
}

static void render_status(const mo_state *s, const mo_face *face)
{
    char buf[24];
    bool synced = s->minute >= 0 && s->minute < 1440;
    if (synced) snprintf(buf, sizeof buf, "%02d:%02d", s->minute / 60, s->minute % 60);
    write_label(ui.time, synced ? buf : "--:--");
    color(ui.time, synced ? FG : DIM);
    color(ui.wifi, s->wifi ? FG : 0x616774);
    write_label(ui.status, face->status);
    color(ui.status, s->link == NET_NO_WIFI || s->link == NET_FAILED ? GOLD : DIM);

    int power = s->battery > 100 ? 100 : s->battery;
    if (power >= 0) snprintf(buf, sizeof buf, "%d%%", power);
    write_label(ui.percent, power >= 0 ? buf : s->usb ? LV_SYMBOL_USB : "--");
    show(ui.charge, s->charging && power >= 0);
}

static void build_face(widget *parent, widget *canvas)
{
    // Keep the original renderer and cover the SDK's generic touch controls.
    widget *root = box(parent, 0, 0, 480, 480, 0, 0);
    lv_obj_set_clickable(root, true);
    lv_obj_set_event_bubble(root, true);
    lv_obj_set_parent(canvas, root);
    lv_obj_align(canvas, LV_ALIGN_CENTER, 0, -18);

    build_status(root);

    ui.hint = label(root, "", mo_font(), DIM, LV_ALIGN_BOTTOM_MID, 0, -108);
    ui.transcript = box(root, 24, 270, 432, 100, 24, SLATE);
    tappable(ui.transcript, READ_LAST);
    ui.words = center(ui.transcript, "", mo_font(), FG);
    lv_obj_set_width(ui.words, 384);
    lv_obj_set_style_text_line_space(ui.words, 5, 0);
    lv_obj_set_style_text_align(ui.words, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(ui.words, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(ui.words, 80);
    lv_obj_align(ui.words, LV_ALIGN_CENTER, 0, 0);
    show(ui.transcript, false);

    // Two equal hit targets. Positions, type baselines and icon centres
    // stay fixed during press, capture, acknowledgement, and call changes.
    enum { left = 24, top = 386, gap = 16, width = (480 - 2 * left - gap) / 2, height = 70 };
    ui.controls = box(root, left, top, 2 * width + gap, height, 0, 0);
    ui.dial = box(ui.controls, 0, 0, width, height, height / 2, SLATE);
    ui.primary = box(ui.controls, width + gap, 0, width, height, height / 2, SLATE);
    lv_obj_set_clickable(ui.dial, true);
    lv_obj_set_press_lock(ui.dial, true);
    lv_obj_set_clickable(ui.primary, true);
    lv_obj_set_press_lock(ui.primary, true);
    lv_obj_add_event_cb(ui.dial, call_event, LV_EVENT_ALL, NULL);
    lv_obj_add_event_cb(ui.primary, primary_event, LV_EVENT_ALL, NULL);
    ui.phone = label(ui.dial, LV_SYMBOL_CALL, normal, MINT, LV_ALIGN_CENTER, -40, 0);
    ui.call_text = label(ui.dial, "语音通话", mo_font(), FG, LV_ALIGN_CENTER, 16, 0);
    action_font = *mo_font();
    action_font.get_glyph_dsc = tabular_digits;
    ui.action = label(ui.primary, "按住留言", &action_font, FG, LV_ALIGN_CENTER, 16, 0);
    lv_obj_set_style_text_letter_space(ui.call_text, 1, 0);
    lv_obj_set_style_text_letter_space(ui.action, 1, 0);
    for (int i = 0; i < 5; ++i)
        ui.bars[i] = box(ui.primary, width / 2 - 51 + i * 5, 30, 3, 10, 2, MINT);

    // For onboarding or no connection, a separate control owns its own
    // touch sequence. It can never turn into a note beneath a held finger.
    ui.connect = box(root, 120, top, 240, height, height / 2, SLATE);
    lv_obj_set_clickable(ui.connect, true);
    lv_obj_set_style_bg_color(ui.connect, lv_color_hex(RAISED), LV_STATE_PRESSED);
    lv_obj_add_event_cb(ui.connect, primary_event, LV_EVENT_ALL, NULL);
    ui.symbol = label(ui.connect, LV_SYMBOL_REFRESH, normal, MINT, LV_ALIGN_CENTER, -48, 0);
    ui.connect_text = label(ui.connect, "", mo_font(), FG, LV_ALIGN_CENTER, 16, 0);
    show(ui.connect, false);
}

static widget *adjustment(widget *root, int y, const char *name, const char *glyph,
                          mo_action minus, mo_action plus)
{
    widget *row = box(root, 24, y, 432, 72, 22, SLATE);
    lv_obj_set_clickable(row, true);
    label(row, glyph, normal, MINT, LV_ALIGN_LEFT_MID, 20, 0);
    label(row, name, mo_font(), FG, LV_ALIGN_LEFT_MID, 56, 0);
    widget *a = button(row, 212, 10, 52, 52, 26, LV_SYMBOL_MINUS, small, minus);
    widget *b = button(row, 368, 10, 52, 52, 26, LV_SYMBOL_PLUS, small, plus);
    paint(lv_obj_get_parent(a), RAISED);
    paint(lv_obj_get_parent(b), RAISED);
    return label(row, "", normal, FG, LV_ALIGN_CENTER, 100, 0);
}

static widget *card(widget *root, int x, int y, const char *title, mo_action action)
{
    widget *o = box(root, x, y, 210, 86, 22, SLATE);
    tappable(o, action);
    label(o, title, mo_font(), DIM, LV_ALIGN_TOP_LEFT, 18, 11);
    if (action == NETWORK || action == CONNECTION)
        label(o, LV_SYMBOL_RIGHT, small, DIM, LV_ALIGN_RIGHT_MID, -16, 0);
    else
        label(o, action == SPEAKER ? LV_SYMBOL_VOLUME_MAX : LV_SYMBOL_REFRESH,
              small, DIM, LV_ALIGN_TOP_RIGHT, -16, 15);
    return label(o, "", mo_font(), FG, LV_ALIGN_BOTTOM_LEFT, 18, -13);
}

static void build_settings(widget *tile)
{
    widget *root = box(tile, 0, 0, 480, 480, 0, 0);
    lv_obj_set_clickable(root, true);
    tappable(mo_header(root, "设置", NULL), HOME);
    widget *pair = box(root, 322, 20, 134, 52, 26, SLATE);
    tappable(pair, PAIRING);
    label(pair, LV_SYMBOL_BLUETOOTH, normal, MINT, LV_ALIGN_LEFT_MID, 18, 0);
    label(pair, "蓝牙配对", mo_font(), FG, LV_ALIGN_LEFT_MID, 46, 0);
    ui.light = adjustment(root, 90, "屏幕亮度", LV_SYMBOL_EYE_OPEN, DIMMER, BRIGHTER);
    ui.sound = adjustment(root, 172, "音量", LV_SYMBOL_VOLUME_MAX, SOFTER, LOUDER);
    ui.speaker = card(root, 24, 254, "扬声器", SPEAKER);
    ui.screen_time = card(root, 246, 254, "自动息屏", SCREEN_TIMEOUT);
    ui.network = card(root, 24, 350, "Wi-Fi", NETWORK);
    ui.key = card(root, 246, 350, "Muse 账号", CONNECTION);
}

static void build_reader(widget *parent)
{
    ui.sheet = box(parent, 0, 0, 480, 480, 0, 0);
    lv_obj_set_clickable(ui.sheet, true);
    tappable(mo_header(ui.sheet, "", &ui.title), CLOSE_TEXT);
    ui.page = label(ui.sheet, "", small, MINT, LV_ALIGN_TOP_RIGHT, -32, 35);
    ui.scroll = box(ui.sheet, 24, 88, 432, 296, 20, SLATE);
    lv_obj_set_scrollable(ui.scroll, true);
    lv_obj_set_clickable(ui.scroll, true);
    lv_obj_set_scroll_dir(ui.scroll, LV_DIR_VER);
    lv_obj_set_style_pad_all(ui.scroll, 20, 0);
    lv_obj_set_scrollbar_mode(ui.scroll, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_bg_color(ui.scroll, lv_color_hex(MINT), LV_PART_SCROLLBAR);
    ui.body = label(ui.scroll, "", mo_font(), FG, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_width(ui.body, 388);
    lv_label_set_long_mode(ui.body, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_line_space(ui.body, 9, 0);
    ui.back = lv_obj_get_parent(button(ui.sheet, 24, 399, 210, 56, 28, "上一段", mo_font(), PREV_TEXT));
    ui.next = lv_obj_get_parent(button(ui.sheet, 246, 399, 210, 56, 28, "下一段", mo_font(), NEXT_TEXT));
    ui.guide = lv_obj_get_parent(button(ui.sheet, 24, 399, 432, 56, 28, "连接设置", mo_font(), CONNECTION));
    show(ui.sheet, false);
}

static void allow_save(lv_event_t *event)
{
    (void)event;
    // Require a new touch after the user has had time to see the prompt.
    ui.armed = (ui.state.pending_fp[0] || ui.state.proxy[0]) && lv_tick_elaps(ui.opened) >= 600;
}

static void build_transfer(void)
{
    widget *p = ui.transfer = box(lv_layer_top(), 0, 0, 480, 480, 0, 0x0D1016);
    lv_obj_set_clickable(p, true);
    lv_obj_set_scroll_chain_hor(p, false);
    lv_obj_set_gesture_bubble(p, false);
    label(p, LV_SYMBOL_USB "   USB   /   MUSE", small, MINT, LV_ALIGN_TOP_MID, 0, 46);
    ui.heading = label(p, "从 Mac 导入 SDK 令牌", mo_font(), FG, LV_ALIGN_TOP_MID, 0, 92);
    widget *key = box(p, 40, 144, 400, 115, 23, SLATE);
    ui.kind = label(key, "令牌指纹", mo_font(), DIM, LV_ALIGN_TOP_MID, 0, 16);
    ui.fingerprint = label(key, "", &lv_font_montserrat_32, MINT, LV_ALIGN_TOP_MID, 0, 54);
    ui.line1 = label(p, "请核对 Mac 上的指纹", mo_font(), FG, LV_ALIGN_TOP_MID, 0, 281);
    ui.line2 = label(p, "保存后将自动重启", mo_font(), DIM, LV_ALIGN_TOP_MID, 0, 315);
    button(p, 40, 372, 176, 68, 34, "取消", mo_font(), IMPORT_CANCEL);
    widget *save = button(p, 232, 372, 208, 68, 34, "确认保存", mo_font(), IMPORT_ACCEPT);
    paint(lv_obj_get_parent(save), MINT);
    color(save, INK);
    lv_obj_add_event_cb(lv_obj_get_parent(save), allow_save, LV_EVENT_PRESSED, NULL);
    show(p, false);
}

void mo_unbind_volume_swipes(widget *face, widget *canvas, lv_event_cb_t volume_swipe)
{
    // The SDK attaches this one callback to two different hit targets.
    // Leave avatar taps, the reader, and scrolling settings pages intact.
    if (!volume_swipe) return;
    lv_obj_remove_event_cb(face, volume_swipe);
    lv_obj_remove_event_cb(canvas, volume_swipe);
}

void mo_mount(widget *face, widget *settings, widget *canvas, mo_driver driver)
{
    ui.driver = driver;
    build_face(face, canvas);
    build_settings(settings);
    build_reader(face);
    build_transfer();
}

static bool has_reply(const mo_state *s)
{
    return s->reply && *s->reply && s->link != NET_PAIR && s->link != NET_NEED_KEY &&
           s->link != NET_REPAIR && s->link != NET_PAIRING;
}

static void display_sheet(mo_action what)
{
    const mo_state *s = &ui.state;
    bool help = what == SETUP;
    if (!help && !has_reply(s)) return;
    bool answer = !help;
    ui.session.reading = answer;
    const char *src = answer ? s->reply : "";
    if (what == NEXT_TEXT) ui.session.offset = mo_boundary(src, ui.session.offset);
    else if (what == PREV_TEXT) ui.session.offset = mo_previous(src, ui.session.offset);
    else ui.session.offset = 0;
    size_t start = ui.session.offset, end = mo_boundary(src, start);
    bool pages = start || src[end];
    char page[32] = "";
    if (answer) {
        memset(ui.page_buffer, 0, sizeof ui.page_buffer);
        memcpy(ui.page_buffer, src + start, end - start);
        write_label(ui.body, ui.page_buffer);
        size_t here = 0;
        unsigned i = 0, n = 0;
        while (src[here]) {
            ++n;
            if (here == start) i = n;
            here = mo_boundary(src, here);
        }
        if (pages) snprintf(page, sizeof page, "%u / %u", i, n);
    } else {
        write_label(ui.body, "1    在手机 Muse 的设置里打开设备，进入开发者模式，开启允许社区设备。\n\n"
                             "2    打开蓝牙，点设备页右上角的 +，选择首页显示的设备名。\n\n"
                             "3    核对配对提示，连接 Wi-Fi。绑定后，日常对话只需要主机联网。");
    }
    write_label(ui.title, help ? "首次配对" : answer && s->shortened ? "回复（节选）" : "完整回复");
    write_label(ui.page, page);
    show(ui.back, pages && start > 0);
    show(ui.next, pages && src[end]);
    show(ui.guide, help);
    lv_obj_set_height(ui.scroll, pages || help ? 296 : 364);
    show(ui.sheet, true);
    lv_obj_update_layout(ui.scroll);
    lv_obj_scroll_to_y(ui.scroll, 0, LV_ANIM_OFF);
}

static void clicked(lv_event_t *e)
{
    mo_action a = (mo_action)(intptr_t)lv_event_get_user_data(e);
    if (a == IMPORT_ACCEPT || a == IMPORT_CANCEL) {
        if ((ui.state.pending_fp[0] || ui.state.proxy[0]) && (a == IMPORT_CANCEL || ui.armed)) {
            ui.armed = false;
            ui.driver.send(a, 0);
        }
        return;
    }
    if (ui.state.guarded || ui.session.down || ui.state.pending_fp[0] || ui.state.proxy[0]) return;
    switch (a) {
    case READ_LAST:
        if (ui.state.phase >= DIALING || ui.state.phase == RECORDING || ui.state.phase == WAITING ||
            !has_reply(&ui.state) || !mo_present(&ui.state).caption ||
            mo_chinese(ui.state.caption) != ui.state.caption) break;
        display_sheet(READ_LAST); break;
    case NEXT_TEXT: case PREV_TEXT:
        if (ui.session.reading && has_reply(&ui.state)) display_sheet(a);
        break;
    case CLOSE_TEXT:
        memset(ui.page_buffer, 0, sizeof ui.page_buffer);
        ui.session.reading = false;
        show(ui.sheet, false);
        write_label(ui.body, "");
        break;
    default:
        if (a == CONNECTION) show(ui.sheet, false);
        ui.driver.send(a, mo_adjust(a, &ui.state)); break;
    }
}

// A quick tap can begin and end inside one display refresh. Hold the
// acknowledgement for a few frames, independent of transport latency.
static void feedback(mo_face f)
{
    if (ui.lit && !ui.held && lv_tick_elaps(ui.lit_at) >= 200) ui.lit = NONE;
    if (ui.dialed && (f.call != DIAL ||
                      lv_tick_elaps(ui.dialed_at) >= 1200 ||
                      (ui.state.caption && !strcmp(ui.state.caption, "CALL FAILED"))))
        ui.dialed = false;

    // A single owner determines both hit targets, colours and labels. The
    // whole 70 px row fits in one of this board's 120-line draw buffers.
    mo_action active = NONE;
    if (f.live) active = HANGUP;
    else if (ui.dialed) active = DIAL;
    else if (f.voice && (f.call == NONE || ui.session.down)) active = PRESS;
    else if (ui.lit == PRESS || ui.lit == DIAL) active = ui.lit;
    if (ui.active != active) {
        ui.active = active;
        lv_obj_invalidate(ui.controls);
    }
    bool left = active == DIAL || active == HANGUP, right = active == PRESS;
    bool left_unavailable = right, right_unavailable = left;
    lv_obj_set_state(ui.dial, LV_STATE_DISABLED, right || f.call == NONE || ui.dialed);
    // Keep delivery of the held note's release even while recording.
    lv_obj_set_state(ui.primary, LV_STATE_DISABLED, !ui.session.down && (left || f.action == NONE));
    uint32_t left_bg = ui.lit == HANGUP && f.live ? MINT_PRESSED : MINT;

    paint(ui.dial, left ? left_bg : left_unavailable ? DISABLED_BG : SLATE);
    color(ui.call_text, left ? INK : left_unavailable ? DIM : FG);
    color(ui.phone, left ? INK : left_unavailable ? DIM : MINT);
    paint(ui.primary, right ? MINT : right_unavailable ? DISABLED_BG : SLATE);
    color(ui.action, right ? INK : right_unavailable ? DIM : FG);
    for (int i = 0; i < 5; ++i)
        paint(ui.bars[i], right ? INK : right_unavailable ? DIM : MINT);
}

static void light_action(mo_action a)
{
    ui.lit = a;
    ui.lit_at = lv_tick_get();
    ui.held = true;
    feedback(mo_present(&ui.state));
}

static void lift_action(bool lost)
{
    ui.held = false;
    if (lost) ui.lit = NONE;
    feedback(mo_present(&ui.state));
}

// Bind the intent on touch down and recheck at click. A remote hangup
// beneath a finger must never turn that touch into a new call.
static void call_event(lv_event_t *e)
{
    lv_event_code_t type = lv_event_get_code(e);
    if (type == LV_EVENT_PRESSED) {
        ui.call_action = ui.state.guarded || ui.session.down ? NONE : mo_present(&ui.state).call;
        if (ui.call_action != NONE) light_action(ui.call_action);
    } else if (type == LV_EVENT_RELEASED || type == LV_EVENT_PRESS_LOST) {
        lift_action(type == LV_EVENT_PRESS_LOST);
        if (type == LV_EVENT_PRESS_LOST) ui.call_action = NONE;
    } else if (type == LV_EVENT_CLICKED) {
        mo_action a = ui.call_action;
        ui.call_action = NONE;
        if (a == NONE || ui.state.guarded || ui.session.down || a != mo_present(&ui.state).call) return;
        if (a == DIAL) {
            if (ui.dialed) return;
            ui.dialed = true;
            ui.dialed_at = lv_tick_get();
        }
        ui.driver.send(a, 0);
    }
}

static void release_talk(void)
{
    if (mo_touch(&ui.session, &ui.state, false) != RELEASE) return;
    // A short tap in the note area must never dial.
    ui.driver.send(RELEASE, lv_tick_elaps(ui.pressed_at) < 250);
}

static void primary_event(lv_event_t *e)
{
    lv_event_code_t type = lv_event_get_code(e);
    if (type == LV_EVENT_PRESSED) {
        mo_face face = mo_present(&ui.state);
        bool note = lv_event_get_current_target(e) == ui.primary;
        ui.push_action = NONE;
        if (ui.state.guarded || note != face.voice) return;
        ui.push_action = face.action;
        if (note && mo_touch(&ui.session, &ui.state, true) == PRESS) {
            light_action(PRESS);
            ui.pressed_at = lv_tick_get();
            ui.driver.send(PRESS, 0);
        }
    } else if (type == LV_EVENT_RELEASED || type == LV_EVENT_PRESS_LOST) {
        if (ui.session.down) lift_action(type == LV_EVENT_PRESS_LOST);
        release_talk();
        if (type == LV_EVENT_PRESS_LOST) ui.push_action = NONE;
    } else if (type == LV_EVENT_CLICKED && !ui.state.guarded) {
        mo_action a = ui.push_action;
        ui.push_action = NONE;
        if (a != mo_present(&ui.state).action || a == PRESS || a == NONE) return;
        if (a == SETUP) display_sheet(a);
        else ui.driver.send(a, 0);
    }
}

static void render_settings(const mo_state *s)
{
    char buf[32];
    snprintf(buf, sizeof buf, "%d%%", s->brightness);
    write_label(ui.light, buf);
    snprintf(buf, sizeof buf, "%d%%", s->volume);
    write_label(ui.sound, buf);
    snprintf(buf, sizeof buf, "%d 秒", s->sleep_s);
    write_label(ui.screen_time, s->sleep_s ? buf : "常亮");
    write_label(ui.speaker, s->speaker ? "已开启" : "静音");
    color(ui.speaker, s->speaker ? MINT : DIM);
    write_label(ui.network, s->wifi ? "已连接" : "未连接");
    color(ui.network, s->wifi ? MINT : GOLD);
    write_label(ui.key, s->link == NET_NEED_KEY ? "设置令牌" : s->link == NET_ONLINE ? "专属旁聊" : "未连接");
    color(ui.key, s->link == NET_ONLINE ? MINT : GOLD);
}

static void render(const mo_state *s)
{
    mo_face f = mo_present(s);
    char buf[32];
    render_status(s, &f);

    show(ui.controls, f.voice);
    show(ui.connect, !f.voice);
    if (f.voice) {
        feedback(f);
        // While the SDK closes the stream, keep the last on-screen caption
        // and timer together. The mic indicator and touch guards stay live.
        if (s->phase == HANGING_UP && ui.keep_call_frame) return;
        write_label(ui.call_text, f.live ? "结束通话" : "语音通话");
        if (connected(s->phase)) {
            unsigned seconds = lv_tick_elaps(ui.connected_at) / 1000u;
            snprintf(buf, sizeof buf, "%02u:%02u", seconds / 60, seconds % 60);
            write_label(ui.action, buf);
        } else {
            write_label(ui.action, ui.dialed ? "正在拨号" : f.button);
        }
        static const int wave[] = {8, 16, 22, 14, 8};
        bool metering = s->phase == RECORDING || connected(s->phase);
        float level = s->level > 0 ? (s->level < 1 ? s->level : 1) : 0;
        for (int i = 0; i < 5; ++i) {
            int h = wave[i];
            if (metering) h = 4 + 2 * (int)(h * (0.08f + 0.55f * level));
            if (lv_obj_get_style_height(ui.bars[i], 0) != h) {
                lv_obj_set_height(ui.bars[i], h);
                lv_obj_set_y(ui.bars[i], 35 - h / 2);
            }
        }
    } else if (strcmp(lv_label_get_text(ui.connect_text), f.button)) {
        write_label(ui.connect_text, f.button);
        write_label(ui.symbol, f.action == SDK_KEY ? LV_SYMBOL_EDIT : f.action == SETUP ?
                    LV_SYMBOL_BLUETOOTH : f.action == NETWORK ? LV_SYMBOL_WIFI : LV_SYMBOL_REFRESH);
        lv_point_t extent;
        lv_text_get_size(&extent, f.button, mo_font(), 0, 0, 200, LV_TEXT_FLAG_NONE);
        lv_obj_align(ui.symbol, LV_ALIGN_CENTER, -extent.x / 2 - 6, 0);
    }
    bool compact = f.caption;
    int size = compact ? 210 : *f.hint ? 280 : 300;
    if (ui.size != size) {
        ui.driver.position(size, compact ? -78 : *f.hint ? -34 : -18);
        ui.size = size;
    }
    show(ui.hint, *f.hint && !compact);
    show(ui.transcript, compact);
    const char *words = compact ? mo_chinese(s->caption) : "";
    if (strcmp(lv_label_get_text(ui.words), words) != 0) {
        lv_point_t bounds;
        lv_text_get_size(&bounds, words, mo_font(), 0, 5, 384, LV_TEXT_FLAG_NONE);
        lv_obj_set_height(ui.words, bounds.y < 80 ? bounds.y : 80);
        write_label(ui.words, words);
    }
    write_label(ui.hint, f.hint);
}

void mo_frame(const mo_state *s, bool settings_visible, bool subpage)
{
    bool close = ui.session.reading && ui.session.revision != s->revision;
    close |= ui.state.link != s->link || s->guarded || s->phase == RECORDING ||
             s->phase >= DIALING || settings_visible || (ui.session.reading && !has_reply(s));
    if (ui.state.phase >= DIALING && s->phase < DIALING) {
        // A fast hang-up must not leave the new dial button highlighted.
        ui.lit = NONE;
        ui.held = false;
    }
    if (s->guarded || settings_visible || !mo_present(s).voice) {
        ui.dialed = false;
        ui.lit = NONE;
        ui.held = false;
        ui.call_action = NONE;
    } else if (ui.call_action && ui.call_action != mo_present(s).call) {
        ui.call_action = NONE;
        ui.held = false;
    }
    if ((s->guarded || settings_visible || !mo_present(s).voice) && ui.session.down) {
        release_talk();
        ui.push_action = NONE;
    }
    mo_session_sync(&ui.session, s);
    if (close && !lv_obj_is_hidden(ui.sheet)) {
        memset(ui.page_buffer, 0, sizeof ui.page_buffer);
        show(ui.sheet, false);
        write_label(ui.body, "");
        ui.session.reading = false;
    }
    if (strcmp(ui.state.pending_fp, s->pending_fp) || strcmp(ui.state.proxy, s->proxy)) {
        ui.armed = false;
        ui.opened = lv_tick_get();
        bool proxy = s->proxy[0] != 0;
        write_label(ui.heading, proxy ? "为当前 Wi-Fi 设置代理" : "从 Mac 导入 SDK 令牌");
        write_label(ui.kind, proxy ? "SOCKS5" : "令牌指纹");
        lv_obj_set_style_text_font(ui.fingerprint, proxy ? &lv_font_montserrat_24 : &lv_font_montserrat_32, 0);
        write_label(ui.fingerprint, proxy ? s->proxy : s->pending_fp);
        write_label(ui.line1, proxy ? "请核对地址和端口" : "请核对 Mac 上的指纹");
        write_label(ui.line2, proxy ? "测试通过后保存并重新连接" : "保存后将自动重启");
        show(ui.transfer, proxy || s->pending_fp[0] != 0);
    }
    bool refresh = s->brightness != ui.state.brightness || s->volume != ui.state.volume ||
                   s->sleep_s != ui.state.sleep_s || s->speaker != ui.state.speaker ||
                   s->link != ui.state.link || s->wifi != ui.state.wifi;
    if (connected(s->phase) && !connected(ui.state.phase)) ui.connected_at = lv_tick_get();
    if (s->phase != HANGING_UP)
        ui.keep_call_frame = s->phase >= DIALING;
    if (settings_visible || s->guarded || s->link != NET_ONLINE || s->revision != ui.state.revision)
        ui.keep_call_frame = false;
    ui.state = *s;
    // The SDK owns the parent page's visibility. Keep the controls populated
    // behind subpages so returning never exposes an old menu or blank frame.
    if (refresh || (settings_visible && !subpage)) render_settings(s);
    if (!settings_visible) render(s);
}
