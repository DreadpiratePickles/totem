#!/bin/sh
# Checks the sdkconfig files as ESP-IDF will read them: the last assignment of an option wins.
# The ESP32-S3 ROM verifies Secure Boot v2 with RSA-3072 (RSA-PSS) only. The ECDSA scheme is not
# available on this chip, so an image signed that way would not boot after the eFuses are burned.
# Usage: check_secure_boot_config.sh [security-dir]
set -eu
DIR="${1:-$(CDPATH= cd -- "$(dirname "$0")/../security" && pwd)}"
bad=0
# want FILE OPTION VALUE: set exactly once, to VALUE.
want() {
    n=$(grep -c "^CONFIG_$2=" "$DIR/$1" || true)
    if [ "$n" != 1 ] || ! grep -qx "CONFIG_$2=$3" "$DIR/$1"; then
        echo "$1: CONFIG_$2 must be set once, to $3" >&2
        bad=1
    fi
}
# never FILE PREFIX: not enabled under any name starting with PREFIX.
never() {
    if grep -q "^CONFIG_$2[A-Z0-9_]*=y" "$DIR/$1"; then
        echo "$1: CONFIG_$2* must not be enabled" >&2
        bad=1
    fi
}
for f in sdkconfig.release sdkconfig.dev; do
    want "$f" SECURE_BOOT_V2_ENABLED y
    want "$f" SECURE_SIGNED_APPS_RSA_SCHEME y
    never "$f" SECURE_SIGNED_APPS_ECDSA
done
R=sdkconfig.release
for o in SECURE_BOOT SECURE_SIGNED_APPS SECURE_BOOT_BUILD_SIGNED_BINARIES SECURE_DISABLE_ROM_DL_MODE \
    SECURE_FLASH_ENC_ENABLED SECURE_FLASH_ENCRYPTION_MODE_RELEASE BOOTLOADER_APP_ROLLBACK_ENABLE \
    BOOTLOADER_APP_ANTI_ROLLBACK; do
    want $R $o y
done
for o in SECURE_BOOT_ALLOW_JTAG SECURE_FLASH_UART_BOOTLOADER_ALLOW_ENC SECURE_FLASH_UART_BOOTLOADER_ALLOW_DEC \
    SECURE_FLASH_UART_BOOTLOADER_ALLOW_CACHE; do
    want $R $o n
done
never $R SECURE_FLASH_ENCRYPTION_MODE_DEVELOPMENT
never $R SECURE_BOOT_INSECURE
never $R SECURE_BOOT_ALLOW_
exit $bad
