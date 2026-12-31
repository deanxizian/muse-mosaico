#pragma once
#include <stdbool.h>
#include <psa/crypto.h>

enum { MO_PUBLIC = 32, MO_TOKEN = 48, MO_PACKET = MO_PUBLIC + 12 + MO_TOKEN + 16 };

bool mo_new_key(psa_key_id_t *id, uint8_t public_key[MO_PUBLIC]);
bool mo_open(psa_key_id_t id, const uint8_t public_key[MO_PUBLIC],
             const uint8_t packet[MO_PACKET], char token[MO_TOKEN + 1]);
