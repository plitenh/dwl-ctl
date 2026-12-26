#!/usr/bin/env bash
set -euo pipefail

FLATPAK_STEAM_REF="${FLATPAK_STEAM_REF:-app/com.valvesoftware.Steam/x86_64/stable}"
FLATPAK_FEISHU_REF="${FLATPAK_FEISHU_REF:-}"
RUNTIME_DIR="${XDG_RUNTIME_DIR:-/tmp/dwl-ctl-runtime}"
WAYLAND_DISPLAY="${WAYLAND_DISPLAY:-wayland-0}"
WLR_BACKENDS="${WLR_BACKENDS:-headless}"
STEAM_SMOKE_COMMAND="${STEAM_SMOKE_COMMAND:-sh -c 'echo steam-flatpak-ok'}"
export FLATPAK_STEAM_REF FLATPAK_FEISHU_REF RUNTIME_DIR WAYLAND_DISPLAY WLR_BACKENDS STEAM_SMOKE_COMMAND

run_inner() {
	mkdir -p "$RUNTIME_DIR"
	chmod 700 "$RUNTIME_DIR"
	export XDG_RUNTIME_DIR="$RUNTIME_DIR"
	export WAYLAND_DISPLAY
	export WLR_BACKENDS
	export WLR_LIBINPUT_NO_DEVICES=1
	export XDG_SESSION_TYPE=wayland
	export PATH="/opt/dwl-ctl-wayland/bin:${PATH}"

	command -v dwl >/dev/null || {
		echo "[wayland] dwl not found; PATH=${PATH}" >&2
		ls -l /opt/dwl-ctl-wayland/bin >&2 2>/dev/null || true
		exit 1
	}
	command -v flatpak >/dev/null || {
		echo "[wayland] flatpak not found" >&2
		exit 1
	}

	echo "[wayland] starting dwl on ${WAYLAND_DISPLAY}"
	dwl -s 'sleep 30' >/tmp/dwl.log 2>&1 &
	DWL_PID=$!
	cleanup() {
		kill "$DWL_PID" >/dev/null 2>&1 || true
		wait "$DWL_PID" >/dev/null 2>&1 || true
	}
	trap cleanup EXIT

	for _ in $(seq 1 100); do
		if [[ -S "${XDG_RUNTIME_DIR}/${WAYLAND_DISPLAY}" ]]; then
			break
		fi
		if ! kill -0 "$DWL_PID" >/dev/null 2>&1; then
			echo "[wayland] dwl exited before creating the Wayland socket" >&2
			cat /tmp/dwl.log >&2 || true
			exit 1
		fi
		sleep 0.1
	done

	test -S "${XDG_RUNTIME_DIR}/${WAYLAND_DISPLAY}"
	echo "[wayland] dwl socket is ready"

	if command -v wlr-randr >/dev/null 2>&1; then
		timeout 10 wlr-randr
	fi

	flatpak --version
	flatpak info "$FLATPAK_STEAM_REF" >/dev/null

	echo "[wayland] running Steam Flatpak command on dwl"
	timeout 120 flatpak run --command=sh "$FLATPAK_STEAM_REF" -c "$STEAM_SMOKE_COMMAND"

	if [ -n "$FLATPAK_FEISHU_REF" ]; then
		flatpak info "$FLATPAK_FEISHU_REF" >/dev/null
		echo "[wayland] running Feishu Flatpak command on dwl"
		timeout 120 flatpak run --command=sh "$FLATPAK_FEISHU_REF" -c 'echo feishu-flatpak-ok'
	else
		echo "[wayland] FLATPAK_FEISHU_REF is empty; skipping Feishu"
	fi

	echo "[wayland] dwl + Flatpak smoke passed"
}

if command -v dbus-run-session >/dev/null 2>&1; then
	dbus-run-session -- bash -c "$(declare -f run_inner); run_inner"
else
	run_inner
fi
