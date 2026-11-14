#!/bin/sh
# SimSealer.hpp must not compile into a release image.
set -eu
ROOT="$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)"
SRC="$ROOT/firmware/tests/security/release_includes_sim_sealer.cpp"
if g++ -std=c++20 -DTOTEM_RELEASE -I "$ROOT/firmware" -c "$SRC" -o /tmp/totem_sim_sealer_release.o 2>/tmp/totem_sim_sealer_release.err
then
  echo "SimSealer compiled under TOTEM_RELEASE" >&2
  exit 1
fi
grep -q "SimSealer must not" /tmp/totem_sim_sealer_release.err
