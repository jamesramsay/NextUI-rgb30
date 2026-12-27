#!/bin/sh
# MinUI.pak for Powkiddy RGB30 / Rockchip RK3566 on dArkOS
#
# Runs in place of EmulationStation, as root. NextUI lives in /roms/NextUI on
# the dArkOS EASYROMS partition, which .tmp_update/rgb30.sh bind-mounts to
# /mnt/SDCARD before running this.

export PLATFORM="rgb30"

export SDCARD_PATH="/mnt/SDCARD"
export BIOS_PATH="$SDCARD_PATH/Bios"
export ROMS_PATH="$SDCARD_PATH/Roms"
export SAVES_PATH="$SDCARD_PATH/Saves"
export CHEATS_PATH="$SDCARD_PATH/Cheats"
export SYSTEM_PATH="$SDCARD_PATH/.system/$PLATFORM"
export CORES_PATH="$SYSTEM_PATH/cores"
export USERDATA_PATH="$SDCARD_PATH/.userdata/$PLATFORM"
export SHARED_USERDATA_PATH="$SDCARD_PATH/.userdata/shared"
export LOGS_PATH="$USERDATA_PATH/logs"
export HOOKS_PATH="$USERDATA_PATH/.hooks"
export HOME="$USERDATA_PATH"
LAUNCH_LOG="$LOGS_PATH/launch.txt"

# dArkOS provides SDL2, the Mali EGL/GLES stack and ALSA; bundle only our own libraries.
export PATH="$SYSTEM_PATH/bin:/usr/bin:/bin:/usr/sbin:/sbin:$PATH"
export LD_LIBRARY_PATH="$SYSTEM_PATH/lib:$LD_LIBRARY_PATH"
# Same EGL setting as dArkOS's emulationstation.service.
export SDL_VIDEO_EGL_DRIVER=libEGL.so
export SDL_VIDEODRIVER=KMSDRM

#######################################

if [ -f "/tmp/poweroff" ]; then
	systemctl poweroff
	exit 0
fi
if [ -f "/tmp/reboot" ]; then
	systemctl reboot
	exit 0
fi

#######################################

mkdir -p "$BIOS_PATH"
mkdir -p "$ROMS_PATH"
mkdir -p "$SAVES_PATH"
mkdir -p "$CHEATS_PATH"
mkdir -p "$USERDATA_PATH"
mkdir -p "$LOGS_PATH"
mkdir -p "$HOOKS_PATH"
mkdir -p "$SHARED_USERDATA_PATH/.minui"
echo "launch: starting $(date)" > "$LAUNCH_LOG"

export IS_NEXT="yes"
# Read by the settings app (DeviceInfo).
export DEVICE="rgb30"

# dArkOS input helpers would translate our button presses into keystrokes.
for helper in gptokeyb oga_controls; do
	pkill -f "$helper" > /dev/null 2>&1 || true
done
# ogage handles dArkOS's own hotkeys (volume, brightness); keymon replaces it.
# autosuspend (off by default) would sleep the device behind NextUI's back.
systemctl stop ogage autosuspend > /dev/null 2>&1 || true

# clear shadercache unconditionally, until it properly invalidates itself
rm -rf "$SDCARD_PATH/.shadercache"

#######################################

sh "$SYSTEM_PATH/bin/governor.sh" "auto"

keymon.elf > "$LOGS_PATH/keymon.txt" 2>&1 &
batmon.elf > "$LOGS_PATH/batmon.txt" 2>&1 &

# start fresh, will be populated on the next connect
rm -f "$USERDATA_PATH/.asoundrc"
audiomon.elf > "$LOGS_PATH/audiomon.txt" 2>&1 &

# BT handling
# on by default, disable based on systemval setting
bluetoothon=$(nextval.elf bluetooth | sed -n 's/.*"bluetooth": \([0-9]*\).*/\1/p')
if [ "$bluetoothon" = "0" ]; then
	"$SYSTEM_PATH/etc/bluetooth/bt_init.sh" stop > /dev/null 2>&1 &
else
	"$SYSTEM_PATH/etc/bluetooth/bt_init.sh" start > /dev/null 2>&1 &
fi

# wifi handling: NetworkManager owns wlan0 and keeps saved networks.
# on by default, disable based on systemval setting
wifion=$(nextval.elf wifi | sed -n 's/.*"wifi": \([0-9]*\).*/\1/p')
if [ "$wifion" = "0" ]; then
	nmcli radio wifi off > /dev/null 2>&1 &
else
	nmcli radio wifi on > /dev/null 2>&1 &
fi

#######################################

AUTO_PATH="$USERDATA_PATH/auto.sh"
if [ -f "$AUTO_PATH" ]; then
	"$AUTO_PATH"
fi

# Composable boot hooks (run after auto.sh for backward compatibility)
"$SYSTEM_PATH/bin/run_hooks.sh" boot.d

cd "$(dirname "$0")"

#######################################
# Hook system

parse_hook_cmd() {
	HOOK_CMD="$1"
	HOOK_EMU_PATH=$(echo "$HOOK_CMD" | sed "s/^'\\([^']*\\)'.*/\\1/")
	_remainder=$(echo "$HOOK_CMD" | sed "s/^'[^']*'//")
	if echo "$_remainder" | grep -q "'"; then
		HOOK_TYPE="rom"
		HOOK_ROM_PATH=$(echo "$_remainder" | sed "s/.*'\\([^']*\\)'.*/\\1/")
	else
		HOOK_TYPE="pak"
		HOOK_ROM_PATH=""
	fi
	[ -f /tmp/last.txt ] && HOOK_LAST=$(cat /tmp/last.txt) || HOOK_LAST=""
	export HOOK_CMD HOOK_EMU_PATH HOOK_TYPE HOOK_ROM_PATH HOOK_LAST
}

#######################################

EXEC_PATH="/tmp/nextui_exec"
NEXT_PATH="/tmp/next"
touch "$EXEC_PATH" && sync
crashes=0
crash_window_start=$(date +%s)
while [ -f "$EXEC_PATH" ]; do
	echo "launch: starting nextui.elf $(date)" >> "$LAUNCH_LOG"
	nextui.elf > "$LOGS_PATH/nextui.txt" 2>&1
	EXIT_CODE=$?
	echo "launch: nextui.elf exited $EXIT_CODE $(date)" >> "$LAUNCH_LOG"

	# Three failed starts within a minute: stop instead of looping on a
	# black screen, so dArkOS can take the display back.
	if [ "$EXIT_CODE" -ne 0 ] && [ ! -f "$NEXT_PATH" ]; then
		now=$(date +%s)
		if [ $((now - crash_window_start)) -gt 60 ]; then
			crashes=0
			crash_window_start=$now
		fi
		crashes=$((crashes + 1))
		if [ "$crashes" -ge 3 ]; then
			echo "launch: nextui.elf failed $crashes times, giving up" >> "$LAUNCH_LOG"
			cp "$LOGS_PATH/nextui.txt" "$LOGS_PATH/nextui-crash.txt" 2>/dev/null
			break
		fi
	fi
	# default launched paks to performance, they can change it themselves after launch if they want
	sh "$SYSTEM_PATH/bin/governor.sh" "performance"

	if [ -f "$NEXT_PATH" ]; then
		CMD="$(cat "$NEXT_PATH")"
		parse_hook_cmd "$CMD"
		"$SYSTEM_PATH/bin/run_hooks.sh" pre-launch.d
		eval "$CMD"
		"$SYSTEM_PATH/bin/run_hooks.sh" post-launch.d
		rm -f "$NEXT_PATH"
		# reset to performance when exiting, UI will reset to auto if needed
		sh "$SYSTEM_PATH/bin/governor.sh" "performance"
	fi

	if [ -f "/tmp/poweroff" ]; then
		systemctl poweroff
		exit 0
	fi
	if [ -f "/tmp/reboot" ]; then
		systemctl reboot
		exit 0
	fi
done

# NextUI quit without asking for poweroff (the crash guard above): tear down
# and exit non-zero, so rgb30.sh hands the screen back to EmulationStation.
pkill -f keymon.elf; pkill -f batmon.elf; pkill -f audiomon.elf
systemctl start ogage > /dev/null 2>&1 || true
systemctl is-enabled -q autosuspend 2>/dev/null && systemctl start autosuspend
exit 1
