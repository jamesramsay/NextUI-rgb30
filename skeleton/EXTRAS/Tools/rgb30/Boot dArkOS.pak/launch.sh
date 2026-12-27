#!/bin/sh
# Stop booting into NextUI and reboot to dArkOS's EmulationStation.
# EmulationStation > Options > Tools > Install NextUI switches back.
sh "$SDCARD_PATH/.tmp_update/rgb30/boot-nextui.sh" uninstall
# NetworkManager keeps NextUI's Wi-Fi off switch across reboots.
nmcli radio wifi on > /dev/null 2>&1
sync
touch /tmp/reboot
