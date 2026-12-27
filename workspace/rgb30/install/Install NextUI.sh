#!/bin/bash
# NOTE: ships as rgb30/Install NextUI.sh in the base release.
#
# One-time installer, run from EmulationStation > Options > Tools after
# copying this file to the EASYROMS partition's tools folder and the release
# contents to EASYROMS/NextUI. Makes the RGB30 boot straight into NextUI and
# reboots; NextUI then installs itself from MinUI.zip with a progress splash.
#
# Back to dArkOS: NextUI > Tools > Boot dArkOS, or create NextUI/disable-boot
# on the card from a PC.
NEXTUI_ROOT=/roms/NextUI
SHIM="$NEXTUI_ROOT/.tmp_update/rgb30/boot-nextui.sh"

if [ ! -f "$SHIM" ]; then
	if [ ! -f "$NEXTUI_ROOT/MinUI.zip" ]; then
		echo "NextUI not found: extract the release into EASYROMS/NextUI first" >&2
		exit 1
	fi
	# Only the boot shim; the rest installs on the next boot with a splash.
	sudo unzip -o "$NEXTUI_ROOT/MinUI.zip" '.tmp_update/*' -d "$NEXTUI_ROOT" || exit 1
fi

sudo sh "$SHIM" install || exit 1
sync
sudo systemctl reboot
