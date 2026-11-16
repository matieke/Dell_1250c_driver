#!/bin/sh
set -eu

if [ "$(id -u)" -ne 0 ]; then
    echo "Please run as root (e.g. sudo ./install.sh)" >&2
    exit 1
fi

for cmd in cc make gs; do
    if ! command -v "$cmd" >/dev/null 2>&1; then
        echo "Missing required tool: $cmd" >&2
        exit 1
    fi
done

make
make install

if command -v systemctl >/dev/null 2>&1 && systemctl is-active --quiet cups; then
    systemctl restart cups
elif command -v service >/dev/null 2>&1; then
    service cups restart || true
fi

echo ""
echo "Dell 1250c Linux driver installed successfully."
echo "Open http://localhost:631 -> Administration -> Add Printer and select 'Dell 1250c HBPLv1'."
