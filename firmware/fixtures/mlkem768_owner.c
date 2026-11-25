#include "fixtures/mlkem768_owner.h"

#include "mlkem_native.h"
#include "src/fips202/fips202.h"

int totem_owner_mlkem768_keypair(uint8_t pk[1184], uint8_t sk[2400], const uint8_t dz[64]) {
    return totem_owner_mlkem_keypair_derand(pk, sk, dz);
}

int totem_owner_mlkem768_decaps(uint8_t ss[32], const uint8_t ct[1088], const uint8_t sk[2400]) {
    return totem_owner_mlkem_dec(ss, ct, sk);
}

void totem_owner_shake256(uint8_t* out, size_t outLen, const uint8_t* in, size_t inLen) {
    mlk_shake256(out, outLen, in, inLen);
}
