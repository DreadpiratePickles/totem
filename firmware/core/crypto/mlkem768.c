/* Built into the `mlkem768` library with mlkem-native's own configuration (cmake/deps.cmake). */
#include "core/crypto/mlkem768.h"

#include "mlkem_native.h"
#include "src/fips202/fips202.h"

int totem_mlkem768_encaps(uint8_t ct[1088], uint8_t ss[32], const uint8_t pk[1184],
                          const uint8_t m[32]) {
    return totem_mlkem_enc_derand(ct, ss, pk, m);
}

void totem_sha3_256(uint8_t out[32], const uint8_t* in, size_t len) { mlk_sha3_256(out, in, len); }
