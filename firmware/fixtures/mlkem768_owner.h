/* OFF-DEVICE ONLY: the owner's half of ML-KEM-768, for tests and fixture export. Never link from
 * core. Built as a separate library with its own symbol prefix (cmake/deps.cmake). */
#ifndef TOTEM_FIXTURES_MLKEM768_OWNER_H
#define TOTEM_FIXTURES_MLKEM768_OWNER_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int totem_owner_mlkem768_keypair(uint8_t pk[1184], uint8_t sk[2400], const uint8_t dz[64]);
int totem_owner_mlkem768_decaps(uint8_t ss[32], const uint8_t ct[1088], const uint8_t sk[2400]);
void totem_owner_shake256(uint8_t* out, size_t outLen, const uint8_t* in, size_t inLen);

#ifdef __cplusplus
}
#endif

#endif
