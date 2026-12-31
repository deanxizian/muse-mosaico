// The local Mac helper seals a single credential for a volatile key. The USB
// gateway and its command history only handle public data and ciphertext.
#include "envelope.h"
#include <mbedtls/platform_util.h>

static const uint8_t context[] = "Muse-Mosaico SDK USB v1";

bool mo_new_key(psa_key_id_t *id, uint8_t public_key[MO_PUBLIC])
{
    psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
    size_t n = 0;
    *id = PSA_KEY_ID_NULL;
    if (psa_crypto_init() != PSA_SUCCESS) return false;
    psa_set_key_type(&attr, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_MONTGOMERY));
    psa_set_key_bits(&attr, 255);
    psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_DERIVE);
    psa_set_key_algorithm(&attr, PSA_ALG_ECDH);
    psa_status_t rc = psa_generate_key(&attr, id);
    psa_reset_key_attributes(&attr);
    return rc == PSA_SUCCESS && psa_export_public_key(*id, public_key, MO_PUBLIC, &n) == PSA_SUCCESS &&
           n == MO_PUBLIC;
}

bool mo_open(psa_key_id_t id, const uint8_t public_key[MO_PUBLIC],
             const uint8_t packet[MO_PACKET], char token[MO_TOKEN + 1])
{
    // Wire format: Mac X25519 public key || AES-GCM nonce || ciphertext || tag.
    psa_key_derivation_operation_t op = PSA_KEY_DERIVATION_OPERATION_INIT;
    psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
    psa_key_id_t aes = PSA_KEY_ID_NULL;
    uint8_t secret[32] = {0}, key[32] = {0};
    size_t n = 0;
    bool ok = false;
    const uint8_t *nonce = packet + MO_PUBLIC;
    if (psa_raw_key_agreement(PSA_ALG_ECDH, id, packet, MO_PUBLIC,
                              secret, sizeof secret, &n) != PSA_SUCCESS || n != sizeof secret) goto done;
    if (psa_key_derivation_setup(&op, PSA_ALG_HKDF(PSA_ALG_SHA_256)) != PSA_SUCCESS ||
        psa_key_derivation_input_bytes(&op, PSA_KEY_DERIVATION_INPUT_SALT, public_key, MO_PUBLIC) != PSA_SUCCESS ||
        psa_key_derivation_input_bytes(&op, PSA_KEY_DERIVATION_INPUT_SECRET, secret, n) != PSA_SUCCESS ||
        psa_key_derivation_input_bytes(&op, PSA_KEY_DERIVATION_INPUT_INFO, context, sizeof context - 1) != PSA_SUCCESS ||
        psa_key_derivation_output_bytes(&op, key, sizeof key) != PSA_SUCCESS) goto done;

    psa_set_key_type(&attr, PSA_KEY_TYPE_AES);
    psa_set_key_bits(&attr, 256);
    psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_DECRYPT);
    psa_set_key_algorithm(&attr, PSA_ALG_GCM);
    if (psa_import_key(&attr, key, sizeof key, &aes) != PSA_SUCCESS) goto done;
    ok = psa_aead_decrypt(aes, PSA_ALG_GCM, nonce, 12, packet, MO_PUBLIC,
                          nonce + 12, MO_TOKEN + 16, (uint8_t *)token, MO_TOKEN, &n) == PSA_SUCCESS && n == MO_TOKEN;
done:
    token[MO_TOKEN] = 0;
    if (!ok) mbedtls_platform_zeroize(token, MO_TOKEN);
    mbedtls_platform_zeroize(key, sizeof key);
    mbedtls_platform_zeroize(secret, sizeof secret);
    psa_destroy_key(aes);
    psa_reset_key_attributes(&attr);
    psa_key_derivation_abort(&op);
    return ok;
}
