#pragma once
#include "lvgl.h"
#include "session.h"

// All calls on the LVGL task. String buffers in the snapshot stay valid until the next frame.
typedef struct {
    void (*send)(mo_action action, int value);
    void (*position)(int pixels, int center_offset);
} mo_driver;

void mo_unbind_volume_swipes(lv_obj_t *face, lv_obj_t *canvas, lv_event_cb_t volume_swipe);
void mo_mount(lv_obj_t *face, lv_obj_t *settings, lv_obj_t *canvas, mo_driver driver);
void mo_frame(const mo_state *state, bool settings_visible, bool subpage);
lv_obj_t *mo_header(lv_obj_t *page, const char *title, lv_obj_t **caption);
const lv_font_t *mo_font(void);
