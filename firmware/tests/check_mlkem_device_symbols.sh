#!/bin/sh
# usage: check_mlkem_device_symbols.sh <nm> <device lib> <owner lib>
# The ML-KEM library the firmware links can encapsulate and nothing else.
set -eu
NM=$1
DEVICE=$("$NM" "$2" 2>/dev/null)
OWNER=$("$NM" "$3" 2>/dev/null)

# The patterns must mean something: the owner's library has what the device's must lack.
echo "$OWNER" | grep -Eq 'totem_owner_mlkem_dec$'
echo "$OWNER" | grep -Eq 'totem_owner_mlkem_keypair'
echo "$DEVICE" | grep -Eq 'totem_mlkem_enc_derand'

if echo "$DEVICE" | grep -Ei 'keypair|keygen|_dec$|indcpa_dec|randombytes'; then
  echo "the device ML-KEM build contains more than encapsulation" >&2
  exit 1
fi
