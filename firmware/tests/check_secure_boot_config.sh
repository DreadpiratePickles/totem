#!/bin/sh
# The security-relevant sdkconfig inputs must contain exactly the options listed here. An exact list,
# because Kconfig has several ways to undo a setting: a later line, "# CONFIG_X is not set", or
# another member of the same choice.
# RSA: the ESP32-S3 ROM verifies Secure Boot v2 with RSA-3072 (RSA-PSS) only. The ECDSA scheme is not
# available on this chip, so an image signed that way would not boot after the eFuses are burned.
# Usage: check_secure_boot_config.sh [firmware-dir]
set -eu
DIR="${1:-$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)}"
bad=0

# Every assignment in a file, both spellings, as NAME=value. Anything else that is not a comment or
# blank is kept too, so it cannot hide.
assignments() {
    tr -d '\r' < "$1" | sed -E 's/^[[:space:]]*#[[:space:]]*CONFIG_([A-Za-z0-9_]+) is not set.*/CONFIG_\1=n/' |
        grep -vE '^[[:space:]]*(#|$)' | sed -E 's/[[:space:]]+$//' || true
}

# expect FILE FILTER <expected on stdin>
expect() {
    want=$(sort)
    got=$(assignments "$DIR/$1" | grep -E "$2" | sort || true)
    if [ "$want" != "$got" ]; then
        printf '%s: security options differ.\nexpected:\n%s\nfound:\n%s\n' "$1" "$want" "$got" >&2
        bad=1
    fi
}

expect security/sdkconfig.release . <<'L'
CONFIG_SECURE_BOOT=y
CONFIG_SECURE_BOOT_V2_ENABLED=y
CONFIG_SECURE_SIGNED_APPS=y
CONFIG_SECURE_SIGNED_APPS_RSA_SCHEME=y
CONFIG_SECURE_BOOT_BUILD_SIGNED_BINARIES=y
CONFIG_SECURE_DISABLE_ROM_DL_MODE=y
CONFIG_SECURE_BOOT_ALLOW_JTAG=n
CONFIG_SECURE_FLASH_ENC_ENABLED=y
CONFIG_SECURE_FLASH_ENCRYPTION_MODE_RELEASE=y
CONFIG_SECURE_FLASH_UART_BOOTLOADER_ALLOW_ENC=n
CONFIG_SECURE_FLASH_UART_BOOTLOADER_ALLOW_DEC=n
CONFIG_SECURE_FLASH_UART_BOOTLOADER_ALLOW_CACHE=n
CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y
CONFIG_BOOTLOADER_APP_ANTI_ROLLBACK=y
L
expect security/sdkconfig.dev . <<'L'
CONFIG_SECURE_BOOT=y
CONFIG_SECURE_BOOT_V2_ENABLED=y
CONFIG_SECURE_SIGNED_APPS_RSA_SCHEME=y
CONFIG_SECURE_FLASH_ENC_ENABLED=y
CONFIG_SECURE_FLASH_ENCRYPTION_MODE_DEVELOPMENT=y
CONFIG_SECURE_BOOT_ALLOW_JTAG=y
L
# The device defaults are read before the release file, so they may not add security options.
expect device/sdkconfig.defaults 'SECURE|BOOTLOADER|EFUSE|JTAG|NVS_SEC|^[^C]|^C[^O]' <<'L'
CONFIG_SECURE_FLASH_ENC_ENABLED=y
CONFIG_SECURE_FLASH_ENCRYPTION_MODE_DEVELOPMENT=y
CONFIG_SECURE_FLASH_UART_BOOTLOADER_ALLOW_DEC=n
CONFIG_SECURE_FLASH_UART_BOOTLOADER_ALLOW_CACHE=n
CONFIG_NVS_SEC_KEY_PROTECT_USING_FLASH_ENC=y
L
exit $bad
