#pragma once
#include "muse_wifi.h"
#include "session.h"

void mo_proxy_init(void);
bool mo_proxy_prompt(const muse_wifi_status_t *wifi, bool covered, char address[MO_ENDPOINT_SIZE]);
void mo_proxy_decide(bool approve, const char *shown);
