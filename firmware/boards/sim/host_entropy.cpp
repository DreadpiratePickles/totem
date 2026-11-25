#include "boards/sim/host_entropy.hpp"

#include <unistd.h>
#if defined(__APPLE__)
#include <sys/random.h>
#endif

namespace totem::boards {

bool HostEntropy::fill(uint8_t* out, std::size_t n) {
    // getentropy() refuses more than 256 bytes per call.
    while (n > 0) {
        const std::size_t chunk = n < 256 ? n : 256;
        if (getentropy(out, chunk) != 0) return false;
        out += chunk;
        n -= chunk;
    }
    return true;
}

}  // namespace totem::boards
