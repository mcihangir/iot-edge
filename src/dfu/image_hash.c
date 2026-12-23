/**
 * SPDX-License-Identifier: Apache-2.0
 * @file image_hash.c
 * @brief Fixed-memory SHA-256 for checking the MCUboot digest TLV.
 * @author Mehmet Cihangir
 * @date 2026-12-21
 */
#include "image_hash.h"
#include <string.h>
#include <zephyr/sys/byteorder.h>

/* FIPS 180-4 section 4.2.2. Keep the schedule in a 16-word ring. */
static const uint32_t k[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};

/**
 * @brief Rotate a 32-bit word right.
 * @param x Input word.
 * @param n Bit count.
 * @return Rotated word.
 */
static uint32_t rotate(uint32_t x, int n)
{
    return (x >> n) | (x << (32 - n));
}

/**
 * @brief Process the next 512-bit SHA-256 block.
 * @param ctx Digest state.
 */
static void compress_block(struct image_hash *ctx)
{
    uint32_t w[16], *s = ctx->h;
    uint32_t a=s[0], b=s[1], c=s[2], d=s[3], e=s[4], f=s[5], g=s[6], h=s[7];
    for (int i = 0; i < 64; i++) {
        int j = i & 15;
        if (i < 16) {
            w[j] = sys_get_be32(ctx->block + i * 4);
        } else {
            uint32_t x = w[(i - 15) & 15], y = w[(i - 2) & 15];
            w[j] += (rotate(x,7) ^ rotate(x,18) ^ (x >> 3)) + w[(i - 7) & 15] +
                    (rotate(y,17) ^ rotate(y,19) ^ (y >> 10));
        }
        uint32_t t = h + (rotate(e,6) ^ rotate(e,11) ^ rotate(e,25)) + ((e & f) ^ (~e & g)) + k[i] + w[j];
        uint32_t u = (rotate(a,2) ^ rotate(a,13) ^ rotate(a,22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g;
        g = f;
        f = e;
        e = d + t;
        d = c;
        c = b;
        b = a;
        a = t + u;
    }
    s[0] += a;
    s[1] += b;
    s[2] += c;
    s[3] += d;
    s[4] += e;
    s[5] += f;
    s[6] += g;
    s[7] += h;
}

/**
 * @brief Initialize the SHA-256 state.
 * @param ctx Digest state.
 */
void image_hash_init(struct image_hash *ctx)
{
    *ctx = (struct image_hash){ .h = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                                      0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19} };
}

/**
 * @brief Feed a fragment into the running digest.
 * @param ctx Digest state.
 * @param data Input bytes.
 * @param n Byte count.
 */
void image_hash_add(struct image_hash *ctx, const uint8_t *data, size_t n)
{
    while (n) {
        size_t pos = ctx->bytes % 64;
        size_t take = n < 64 - pos ? n : 64 - pos;
        memcpy(ctx->block + pos, data, take);
        ctx->bytes += take;
        data += take;
        n -= take;
        if (pos + take == 64) {
            compress_block(ctx);
        }
    }
}

/**
 * @brief Apply final padding and emit a big-endian digest.
 * @param ctx Digest state.
 * @param out Output storage.
 */
void image_hash_end(struct image_hash *ctx, uint8_t out[32])
{
    uint8_t pad[64] = {0x80};
    uint8_t length[8];
    sys_put_be64((uint64_t)ctx->bytes * 8, length);
    image_hash_add(ctx, pad, 64 - ((ctx->bytes + 8) % 64));
    image_hash_add(ctx, length, 8);
    for (unsigned i = 0; i < 8; i++) {
        sys_put_be32(ctx->h[i], out + i * 4);
    }
}
