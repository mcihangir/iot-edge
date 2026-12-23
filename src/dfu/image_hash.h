/**
 * SPDX-License-Identifier: Apache-2.0
 * @file image_hash.h
 * @brief Streaming image digest for the H563ZI staging reader.
 * @author Mehmet Cihangir
 * @date 2026-12-21
 */
#pragma once
#include <stdint.h>
#include <stddef.h>

/** @brief SHA-256 state for a single staged image, FIPS 180-4. */
struct image_hash {
    uint32_t h[8];
    uint32_t bytes;
    uint8_t block[64];
};
/**
 * @brief Initialize the SHA-256 state.
 * @param ctx Digest state.
 */
void image_hash_init(struct image_hash *ctx);
/**
 * @brief Feed a fragment into the running digest.
 * @param ctx Digest state.
 * @param data Input bytes.
 * @param n Byte count.
 */
void image_hash_add(struct image_hash *ctx, const uint8_t *data, size_t n);
/**
 * @brief Apply final padding and emit a big-endian digest.
 * @param ctx Digest state.
 * @param out Output storage.
 */
void image_hash_end(struct image_hash *ctx, uint8_t out[32]);
