#!/bin/sh
# Bluetooth for the RGB30 through dArkOS's own services: bluez
# (bluetooth.service) and BlueALSA (bluealsa.service, bluealsad).
# Usage: bt_init.sh start|stop|restart

start() {
	# dArkOS's audio watcher rewrites ~/.asoundrc for its own frontend;
	# NextUI's audiomon handles Bluetooth audio routing instead.
	systemctl stop watchforbtaudio > /dev/null 2>&1 || true
	rfkill unblock bluetooth 2>/dev/null || true
	systemctl start bluetooth
	systemctl start bluealsa
}

stop() {
	systemctl stop watchforbtaudio > /dev/null 2>&1 || true
	systemctl stop bluealsa
	systemctl stop bluetooth
}

case "$1" in
	start)
		start
		;;
	stop)
		stop
		;;
	restart)
		stop
		start
		;;
	*)
		echo "Usage: $0 {start|stop|restart}"
		exit 1
		;;
esac
