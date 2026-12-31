#pragma once
#include "panel.h"

void mo_clock_init(void);
bool mo_end_call(void);
void mo_device_mount(lv_obj_t *face, lv_obj_t *settings, lv_obj_t *canvas,
                     void (*position)(int, int));
void mo_device_update(const char *ble_name, bool settings, bool guarded);
lv_obj_t *mo_settings_home(void);
void mo_token_keyboard(void);
