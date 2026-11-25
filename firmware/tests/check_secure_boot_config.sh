#!/bin/sh
# The ESP32-S3 ROM verifies Secure Boot v2 with RSA-3072 (RSA-PSS) only. The ECDSA scheme is not
# available on this chip, so an image signed that way would not boot after the eFuses are burned.
set -eu
DIR="$(CDPATH= cd -- "$(dirname "$0")/../security" && pwd)"
for f in sdkconfig.release sdkconfig.dev; do
    grep -qx 'CONFIG_SECURE_BOOT_V2_ENABLED=y' "$DIR/$f" || { echo "$f: Secure Boot v2 is off" >&2; exit 1; }
    grep -qx 'CONFIG_SECURE_SIGNED_APPS_RSA_SCHEME=y' "$DIR/$f" || { echo "$f: RSA scheme is not set" >&2; exit 1; }
    if grep -q '^CONFIG_SECURE_SIGNED_APPS_ECDSA' "$DIR/$f"; then
        echo "$f: ECDSA scheme is set" >&2
        exit 1
    fi
done
grep -qx 'CONFIG_SECURE_BOOT_ALLOW_JTAG=n' "$DIR/sdkconfig.release" || { echo "release allows JTAG" >&2; exit 1; }
