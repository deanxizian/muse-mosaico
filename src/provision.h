#pragma once
#include <stdbool.h>

void mo_provision_init(void);
bool mo_waiting_for_phone(void);
// These run on the LVGL task. A pending request owns the display until it expires.
bool mo_provision_prompt(bool covered, char fp[9]);
void mo_provision_decide(bool accept, const char *displayed);
