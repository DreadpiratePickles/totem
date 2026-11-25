/* The only door to mlkem-native on the watch: ML-KEM-768 encapsulation and SHA3-256.
 * The library is built without key generation, decapsulation and randombytes (cmake/deps.cmake), so
 * there is nothing here that could open a sealed record and nothing that draws its own randomness. */
#ifndef TOTEM_CRYPTO_MLKEM768_H
#define TOTEM_CRYPTO_MLKEM768_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* FIPS 203 Encaps_internal with the 7.2 encapsulation key check. 0 on success; on any other value
 * ct and ss must not be used. */
int totem_mlkem768_encaps(uint8_t ct[1088], uint8_t ss[32], const uint8_t pk[1184],
                          const uint8_t m[32]);

void totem_sha3_256(uint8_t out[32], const uint8_t* in, size_t len);

#ifdef __cplusplus
}
#endif

#endif
