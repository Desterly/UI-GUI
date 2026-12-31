# SPDX-License-Identifier: GPL-3.0-or-later
#
# Shows u1-gui on the touchscreen when `[components] gui` selects it.
#
# `lmd` starts `/usr/bin/gui` and checks that its child really is that file, so u1-gui is bind-mounted over it. The
# mount only lives in memory: a restart without the setting brings the stock screen back.
#
# A version that `u1-gui-update` has installed comes first. The one in the firmware is used when there is none, or when
# it does not run.
#
# Ordered after `30-helixscreen.sh`, which removes any mount from that path while HelixScreen is not selected.
if [ "$1" = start ]; then
	U1GUI_PROGRAM=/usr/local/bin/u1-gui
	U1GUI_UPDATE=/oem/apps/u1-gui/u1-gui
	U1GUI_TARGET=/usr/bin/gui
	U1GUI_WPA_CONF=/home/lava/printer_data/gui/wpa_supplicant.conf
	U1GUI_SELECTED=$(/usr/local/bin/extended-config.py get /oem/printer_data/config/extended/extended2.cfg components gui snapmaker 2>/dev/null)

	if [ "$U1GUI_SELECTED" = u1-gui ] && [ -x "$U1GUI_UPDATE" ]; then
		case "$("$U1GUI_UPDATE" --version 2>/dev/null)" in
			"u1-gui "*) U1GUI_PROGRAM=$U1GUI_UPDATE ;;
			*) logger -p user.warn -t "lmd[$$]" -- "$U1GUI_UPDATE does not run, using $U1GUI_PROGRAM" ;;
		esac
	fi

	if [ "$U1GUI_SELECTED" = u1-gui ] && [ -x "$U1GUI_PROGRAM" ] && ! grep -q " $U1GUI_TARGET " /proc/mounts; then
		if mount -o ro --bind "$U1GUI_PROGRAM" "$U1GUI_TARGET"; then
			logger -p user.info -t "lmd[$$]" -- "$U1GUI_PROGRAM bound over $U1GUI_TARGET"
		fi

		# u1-gui connects to the saved networks itself. Doing it here too keeps the printer reachable if the screen
		# does not start. One that already uses the saved networks is left alone.
		U1GUI_ONLINE=
		for U1GUI_PROCESS in /proc/[0-9]*/cmdline; do
			if tr '\0' ' ' < "$U1GUI_PROCESS" 2>/dev/null | grep -q "^[^ ]*wpa_supplicant .*$U1GUI_WPA_CONF"; then
				U1GUI_ONLINE=yes
			fi
		done
		if [ -z "$U1GUI_ONLINE" ]; then
			mkdir -p "${U1GUI_WPA_CONF%/*}"
			if [ ! -e "$U1GUI_WPA_CONF" ]; then
				cp /etc/wpa_supplicant.conf "$U1GUI_WPA_CONF"
				chown lava:lava "$U1GUI_WPA_CONF"
				chmod 600 "$U1GUI_WPA_CONF"
			fi
			killall wpa_supplicant 2>/dev/null
			sleep 1
			wpa_supplicant -B -i wlan0 -c "$U1GUI_WPA_CONF"
		fi
	fi

	unset U1GUI_PROGRAM U1GUI_UPDATE U1GUI_TARGET U1GUI_WPA_CONF U1GUI_SELECTED U1GUI_ONLINE U1GUI_PROCESS
fi
