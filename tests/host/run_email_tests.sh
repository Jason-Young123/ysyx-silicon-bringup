#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
cc=${CC:-cc}
"$cc" -O2 -Wall -Wextra -Iinclude -DNET_HOST_TEST -DSMTP_HOST_TEST tests/host/test_smtp.c src/smtp.c src/tcp.c src/net_common.c -o "$tmp/smtp"
"$tmp/smtp"
"$cc" -O2 -Wall -Wextra -Iinclude -DWIFI_HOST_TEST tests/host/test_wifi_esp_at.c src/wifi.c -o "$tmp/wifi"
"$tmp/wifi"
