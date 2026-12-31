// Only synthetic, fixed bytes are accepted. Tests use the production PSA code.
#include "envelope.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    psa_key_id_t id;
    uint8_t local[MO_PUBLIC], packet[MO_PACKET];
    char token[MO_TOKEN+1];
    assert(mo_new_key(&id, local));
    for (size_t i = 0; i < sizeof local; ++i) printf("%02x", local[i]);
    puts("");
    fflush(stdout);
    for (size_t i = 0; i < sizeof packet; ++i) assert(scanf("%2hhx", &packet[i]) == 1);
    assert(mo_open(id, local, packet, token));
    assert(strlen(token) == MO_TOKEN && strspn(token,"!") == MO_TOKEN);
    assert(mo_open(id, local, packet, token)); // second opening after confirmation
    packet[MO_PACKET-1] ^= 1;
    assert(!mo_open(id, local, packet, token));
    for (size_t i = 0; i < sizeof token; ++i) assert(token[i] == 0);
    assert(psa_destroy_key(id) == PSA_SUCCESS);
    packet[MO_PACKET-1] ^= 1;
    assert(mo_new_key(&id, local));
    assert(!mo_open(id, local, packet, token)); // a fresh import cannot use an old packet
    assert(psa_destroy_key(id) == PSA_SUCCESS);
    puts("CryptoKit to PSA round trip, altered data, buffer clearing, and fresh-key checks passed.");
    return 0;
}
