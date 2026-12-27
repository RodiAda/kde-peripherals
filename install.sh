#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"

cmake -B build-user -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$HOME/.local"
cmake --build build-user
cmake --install build-user

echo "Installing the udev rule (needs root) so the daemon can talk to the devices:"
rules=$(sed "s|$HOME/.local/libexec/|/usr/local/libexec/|g" build-user/70-kde-peripherals.rules)
if grep -qF "$HOME" <<< "$rules"; then
    echo "The udev rules still point into your home directory, not installing them" >&2
    exit 1
fi
sudo install -Dm755 -t /usr/local/libexec build-user/kde-peripherals-bind-driver udev/kde-peripherals-has-interface
sudo tee /etc/udev/rules.d/70-kde-peripherals.rules >/dev/null <<< "$rules"
sudo udevadm control --reload
sudo udevadm trigger --subsystem-match=hidraw

systemctl --user daemon-reload
systemctl --user restart peripheralsd.service || true

echo "Installed. Enable Mouse, Keyboard and Gamepad in Configure System Tray -> Entries."
