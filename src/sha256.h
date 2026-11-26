#ifndef BG_SHA256_H
#define BG_SHA256_H
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t data[64];
    uint32_t datalen;
} BG_SHA256_CTX;

void bg_sha256_init(BG_SHA256_CTX *ctx);
void bg_sha256_update(BG_SHA256_CTX *ctx, const uint8_t data[], size_t len);
void bg_sha256_final(BG_SHA256_CTX *ctx, uint8_t hash[32]);
void bg_sha256_hex(const uint8_t hash[32], char out[65]);

#endif
