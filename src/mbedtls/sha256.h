#pragma once
// Kindle: real SHA-256 through OpenSSL's libcrypto (linked for HTTPS). The
// simulator's stub XOR-folded the input, which was harmless while nothing
// compared digests; firmware 2.1.0rc derives bookmark ids from SHA-256
// (BookmarkUtil.cpp, bookmark sync), and those must match other devices.

#include <openssl/sha.h>

#include <cstddef>
#include <cstdint>

struct mbedtls_sha256_context {
  SHA256_CTX ctx;
  int is224;
};

inline void mbedtls_sha256_init(mbedtls_sha256_context *ctx) {
  if (ctx) {
    ctx->is224 = 0;
    SHA256_Init(&ctx->ctx);
  }
}

inline int mbedtls_sha256_starts(mbedtls_sha256_context *ctx, int is224) {
  if (!ctx) return -1;
  ctx->is224 = is224;
  return (is224 ? SHA224_Init(&ctx->ctx) : SHA256_Init(&ctx->ctx)) == 1 ? 0 : -1;
}

inline int mbedtls_sha256_update(mbedtls_sha256_context *ctx, const unsigned char *input, size_t ilen) {
  if (!ctx || (!input && ilen)) return -1;
  return (ctx->is224 ? SHA224_Update(&ctx->ctx, input, ilen) : SHA256_Update(&ctx->ctx, input, ilen)) == 1 ? 0
                                                                                                           : -1;
}

inline int mbedtls_sha256_finish(mbedtls_sha256_context *ctx, unsigned char output[32]) {
  if (!ctx || !output) return -1;
  return (ctx->is224 ? SHA224_Final(output, &ctx->ctx) : SHA256_Final(output, &ctx->ctx)) == 1 ? 0 : -1;
}

inline void mbedtls_sha256_free(mbedtls_sha256_context *) {}

// One-shot form (mbedtls 3.x signature).
inline int mbedtls_sha256(const unsigned char *input, size_t ilen, unsigned char output[32], int is224) {
  mbedtls_sha256_context ctx;
  mbedtls_sha256_init(&ctx);
  if (mbedtls_sha256_starts(&ctx, is224) != 0 || mbedtls_sha256_update(&ctx, input, ilen) != 0) return -1;
  return mbedtls_sha256_finish(&ctx, output);
}
