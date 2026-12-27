#!/bin/sh
# NOTE: becomes .tmp_update/rgb30.sh
#
# Powkiddy RGB30 on dArkOS. emulationstation.service runs this in place of
# EmulationStation once the boot drop-in is installed (see rgb30/boot-nextui.sh).
# NextUI's card root is /roms/NextUI on dArkOS's EASYROMS partition,
# bind-mounted to /mnt/SDCARD like the other platforms' SD card.

PLATFORM="rgb30"
NEXTUI_ROOT="/roms/NextUI"
SDCARD_PATH="/mnt/SDCARD"
UPDATE_PATH="$SDCARD_PATH/MinUI.zip"
PAKZ_PATH="$SDCARD_PATH/*.pakz"
SYSTEM_PATH="$SDCARD_PATH/.system"
USERDATA_PATH="$SDCARD_PATH/.userdata/$PLATFORM"
LOGS_PATH="$USERDATA_PATH/logs"
INSTALL_LOG="$LOGS_PATH/install.txt"
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"

# Hand the screen to EmulationStation as if NextUI had never started.
fallback_to_emulationstation() {
	cd /home/ark
	umount "$SDCARD_PATH" 2>/dev/null
	exec env -u LD_LIBRARY_PATH PATH=/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin \
		runuser -u ark -- /usr/bin/emulationstation/emulationstation.sh
}

mkdir -p "$SDCARD_PATH"
if ! mountpoint -q "$SDCARD_PATH"; then
	mount --bind "$NEXTUI_ROOT" "$SDCARD_PATH" || fallback_to_emulationstation
fi

cd "$SCRIPT_DIR/$PLATFORM" || fallback_to_emulationstation

# only show splash if either UPDATE_PATH or pakz files exist
SHOW_SPLASH="no"
if [ -f "$UPDATE_PATH" ]; then
	SHOW_SPLASH="yes"
else
	for pakz in $PAKZ_PATH; do
		if [ -e "$pakz" ]; then
			SHOW_SPLASH="yes"
			break
		fi
	done
fi

if [ "$SHOW_SPLASH" = "yes" ]; then
	mkdir -p "$LOGS_PATH"
	echo "install: starting $(date)" > "$INSTALL_LOG"
	LOGO_PATH="logo.png"
	# If the user put a custom logo under /mnt/SDCARD/.media/splash_logo.png, use that instead
	if [ -f "$SDCARD_PATH/.media/splash_logo.png" ]; then
		LOGO_PATH="$SDCARD_PATH/.media/splash_logo.png"
	fi
	SDL_VIDEODRIVER=KMSDRM SDL_VIDEO_EGL_DRIVER=libEGL.so ./show2.elf --mode=daemon --image="$LOGO_PATH" --text="Installing..." --logoheight=128 --progress=-1 >/dev/null 2>&1 &
fi

# generic NextUI package install
for pakz in $PAKZ_PATH; do
	if [ ! -e "$pakz" ]; then continue; fi
	echo "TEXT:Extracting $pakz" > /tmp/show2.fifo 2>/dev/null || true
	unzip -o -d "$SDCARD_PATH" "$pakz" >> "$INSTALL_LOG" 2>&1 || break
	rm -f "$pakz"

	# run postinstall if present
	if [ -f "$SDCARD_PATH/post_install.sh" ]; then
		echo "TEXT:Installing $pakz" > /tmp/show2.fifo 2>/dev/null || true
		sh "$SDCARD_PATH/post_install.sh" >> "$INSTALL_LOG" 2>&1
		rm -f "$SDCARD_PATH/post_install.sh"
	fi
done

# install/update
if [ -f "$UPDATE_PATH" ]; then
	if [ -d "$SYSTEM_PATH/$PLATFORM" ]; then
		echo "TEXT:Updating NextUI" > /tmp/show2.fifo 2>/dev/null || true
	else
		echo "TEXT:Installing NextUI" > /tmp/show2.fifo 2>/dev/null || true
	fi

	# clean replacement for core paths
	rm -rf "$SYSTEM_PATH/$PLATFORM/bin"
	rm -rf "$SYSTEM_PATH/$PLATFORM/lib"
	rm -rf "$SYSTEM_PATH/$PLATFORM/paks/MinUI.pak"

	if unzip -o "$UPDATE_PATH" -d "$SDCARD_PATH" >> "$INSTALL_LOG" 2>&1; then
		rm -f "$UPDATE_PATH"
		# pick up changes to the boot drop-in shipped with the update
		sh "$SCRIPT_DIR/$PLATFORM/boot-nextui.sh" install >> "$INSTALL_LOG" 2>&1
	fi
fi
sync
killall -9 show2.elf > /dev/null 2>&1 || true

LAUNCH_PATH="$SYSTEM_PATH/$PLATFORM/paks/MinUI.pak/launch.sh"
# launch.sh exits 0 after asking systemd to power off or reboot
if [ -f "$LAUNCH_PATH" ]; then
	sh "$LAUNCH_PATH" && exit 0
fi
fallback_to_emulationstation
