#!/bin/sh
# governor.sh - CPU governor controller for RGB30 (RK3566)
# dArkOS's kernel has no devfreq node for the GPU, so only the CPU is set.
# Usage: governor.sh <mode>
# Modes: auto, performance, powersave

MODE="$1"
[ -z "$MODE" ] && MODE="auto"

CPU_POLICY=/sys/devices/system/cpu/cpufreq/policy0

set_policy() {
	local governor="$1"
	local max_type="$2"  # "max" or "mid"

	[ -f "$CPU_POLICY/scaling_available_frequencies" ] || return 0
	FREQS=$(tr ' ' '\n' < "$CPU_POLICY/scaling_available_frequencies" | grep -v '^$' | sort -n)
	MIN_FREQ=$(echo "$FREQS" | head -1)
	if [ "$max_type" = "mid" ]; then
		COUNT=$(echo "$FREQS" | wc -l)
		MAX_FREQ=$(echo "$FREQS" | sed -n "$(( (COUNT + 1) / 2 ))p")
	else
		MAX_FREQ=$(echo "$FREQS" | tail -1)
	fi

	echo "$governor" > "$CPU_POLICY/scaling_governor" 2>/dev/null || true
	echo "$MIN_FREQ" > "$CPU_POLICY/scaling_min_freq"
	echo "$MAX_FREQ" > "$CPU_POLICY/scaling_max_freq"
}

case "$MODE" in
	auto)
		set_policy "schedutil" "max"
		;;
	performance)
		set_policy "performance" "max"
		;;
	powersave)
		set_policy "conservative" "mid"
		;;
	*)
		echo "governor.sh: unknown mode '$MODE'" >&2
		echo "  Valid modes: auto, performance, powersave" >&2
		exit 1
		;;
esac
