#!/bin/sh
# NOTE: becomes .tmp_update/rgb30/boot-nextui.sh
#
# Switch the RGB30 between booting NextUI and dArkOS's EmulationStation.
# NextUI replaces emulationstation.service's ExecStart through a systemd
# drop-in; removing the drop-in restores dArkOS exactly. No dArkOS file is
# modified, so dArkOS updates can't undo or break the switch.
# Usage (as root): boot-nextui.sh install|uninstall|status
set -eu

DROPIN_DIR=/etc/systemd/system/emulationstation.service.d
DROPIN="$DROPIN_DIR/nextui.conf"

case "${1:-status}" in
	install)
		mkdir -p "$DROPIN_DIR"
		cat > "$DROPIN.new" <<'EOF'
# NextUI in place of EmulationStation. Delete this file to restore dArkOS.
# If the NextUI folder is missing (deleted, or EASYROMS didn't mount) or
# NextUI/disable-boot exists, EmulationStation starts as normal.
[Service]
User=root
WorkingDirectory=-/roms/NextUI
ExecStart=
ExecStart=/bin/sh -c 'if [ -f /roms/NextUI/.tmp_update/rgb30.sh ] && [ ! -f /roms/NextUI/disable-boot ]; then exec /bin/sh /roms/NextUI/.tmp_update/rgb30.sh; fi; cd /home/ark && exec runuser -u ark -- /usr/bin/emulationstation/emulationstation.sh'
# rgb30.sh falls back to EmulationStation in this unit if NextUI can't start,
# so systemd must not restart it on top of that.
Restart=no
EOF
		if cmp -s "$DROPIN.new" "$DROPIN"; then
			rm -f "$DROPIN.new"
		else
			mv "$DROPIN.new" "$DROPIN"
			systemctl daemon-reload
		fi
		echo "NextUI starts at boot"
		;;
	uninstall)
		rm -f "$DROPIN"
		rmdir "$DROPIN_DIR" 2>/dev/null || true
		systemctl daemon-reload
		echo "EmulationStation starts at boot"
		;;
	status)
		[ -f "$DROPIN" ] && echo nextui || echo emulationstation
		;;
	*)
		echo "usage: $0 install|uninstall|status" >&2
		exit 1
		;;
esac
