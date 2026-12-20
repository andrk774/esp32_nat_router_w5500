#!/bin/sh
# Stage the router files only. No package installation or activation.
set -eu
umask 077
base=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root=${DESTDIR:-}
if [ -z "$root" ]; then
    [ "$(id -u)" = 0 ] || { echo 'Install as root or use DESTDIR' >&2; exit 1; }
    python3 -I -B -c 'import os, sys; sys.exit(0 if hasattr(os, "unshare") else "Need Python 3.12+")'
    for app in ip nft dnsmasq dhcpcd pppd nsenter sysctl; do
        command -v "$app" >/dev/null || { echo "Missing $app" >&2; exit 1; }
    done
fi
etc=$root/etc/routerbox-os
program=$root/opt/routerbox-os
unit=$root/etc/systemd/system
install -d -m 0700 "$etc"
install -d -m 0755 "$program"
if [ ! -d "$unit" ]; then install -d -m 0755 "$unit"; fi
if [ ! -e "$etc/router.toml" ]; then
    install -m 0600 "$base/router.example.toml" "$etc/router.toml"
fi
install -m 0644 "$base/routerbox_os.py" "$base/routerbox_features.py" "$base/routerbox_monitor.py" \
    "$base/routerbox_dashboard.py" "$base/advanced.example.toml" "$base/monitor.example.toml" \
    "$base/branches.example.toml" "$program/"
install -m 0644 "$base/routerbox-os.service" "$unit/"
echo "Review $etc/router.toml and supply required PPP or wireless credentials. No services started."
