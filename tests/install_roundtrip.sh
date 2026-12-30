#!/bin/sh
# SPDX-FileCopyrightText: 2026 kaktusdev
# SPDX-License-Identifier: GPL-3.0-or-later
#
# install -> paths -> uninstall on a throwaway HOME: every registry entry is
# created, a running GUI is stopped over IPC, and nothing named uykusuz is left
# afterwards. Also --keep-data, --dry-run and the interactive data question.
#
# HOME and every XDG base point into a temporary folder; D-Bus and display
# variables are cleared so nothing reaches the real desktop session.
#
#   sh tests/install_roundtrip.sh ./build/uykusuz
set -u
BIN=${1:?usage: install_roundtrip.sh <uykusuz binary>}
case "$BIN" in /*) ;; *) BIN="$PWD/$BIN" ;; esac
WORK=$(mktemp -d)
GUI_PID=""
cleanup() {
    [ -n "$GUI_PID" ] && kill "$GUI_PID" 2>/dev/null
    rm -rf "$WORK"
}
trap cleanup EXIT
fail=0

mkdir -p "$WORK/home" "$WORK/runtime"
chmod 700 "$WORK/runtime"
export HOME="$WORK/home" XDG_CONFIG_HOME="$WORK/home/.config" \
    XDG_STATE_HOME="$WORK/home/.local/state" XDG_DATA_HOME="$WORK/home/.local/share" \
    XDG_CACHE_HOME="$WORK/home/.cache" XDG_RUNTIME_DIR="$WORK/runtime" \
    QT_QPA_PLATFORM=offscreen LC_ALL=C.UTF-8
unset DBUS_SESSION_BUS_ADDRESS DISPLAY WAYLAND_DISPLAY APPIMAGE

INSTALLED="$HOME/.local/bin/uykusuz"
CONFIG="$XDG_CONFIG_HOME/kaktusdev/uykusuz/config.toml"
STATE="$XDG_STATE_HOME/kaktusdev/uykusuz/state.toml"

check() {   # check <name> <expected> <actual>
    if [ "$2" = "$3" ]; then
        echo "ok   - $1"
    else
        echo "FAIL - $1: expected '$2', got '$3'"
        fail=1
    fi
}

# Everything under the throwaway home whose name mentions the app.
traces() {
    find "$HOME" -iname '*uykusuz*' | sort
}

state_of() {   # state_of <kind>: exists | missing, from `uykusuz paths`
    "$BIN" --lang en paths | awk -v k="$1" '$1 == k { print $2 }'
}

# ---- install ----
"$BIN" --lang en install > "$WORK/install.log" 2>&1
check "install exit code" 0 $?
for k in binary desktop icon metainfo man bash-completion zsh-completion kunye; do
    check "paths after install: $k" exists "$(state_of "$k")"
done
check "installed binary runs" "$("$BIN" --version)" "$("$INSTALLED" --version)"
grep -q "^Exec=\"$INSTALLED\"$" "$HOME/.local/share/applications/uykusuz.desktop"
check ".desktop Exec is the installed path" 0 $?

# Installing from the installed binary does not copy it onto itself.
"$INSTALLED" --lang en install > "$WORK/reinstall.log" 2>&1
check "reinstall exit code" 0 $?
grep -q "^unchanged  $INSTALLED" "$WORK/reinstall.log"
check "reinstall skips the binary copy" 0 $?

# ---- uninstall stops a running GUI and leaves nothing ----
"$INSTALLED" > "$WORK/gui.log" 2>&1 &
GUI_PID=$!
i=0
while [ ! -S "$XDG_RUNTIME_DIR/uykusuz.sock" ] && [ $i -lt 100 ]; do
    sleep 0.1; i=$((i + 1))
done
check "GUI is listening" exists "$(state_of socket)"
mkdir -p "$(dirname "$CONFIG")"
printf 'lang = "tr"\n' > "$CONFIG"
"$BIN" --lang en uninstall --yes > "$WORK/uninstall.log" 2>&1
check "uninstall --yes exit code" 0 $?
# Bounded: a GUI that ignores QUIT is killed after ~5 s (status 137 = FAIL)
# instead of hanging the test.
i=0
while kill -0 "$GUI_PID" 2>/dev/null && [ $i -lt 50 ]; do
    sleep 0.1; i=$((i + 1))
done
kill -KILL "$GUI_PID" 2>/dev/null
wait "$GUI_PID"
check "GUI quit cleanly on QUIT" 0 $?
GUI_PID=""
check "no traces after uninstall --yes" "" "$(traces)"
[ -e "$XDG_CONFIG_HOME/kaktusdev" ] || [ -e "$XDG_STATE_HOME/kaktusdev" ] && v=left || v=gone
check "empty vendor folders removed" gone "$v"
check "paths after uninstall: all missing" "" "$("$BIN" --lang en paths | awk '$2 != "missing"')"

# ---- --keep-data keeps exactly config + state ----
"$BIN" install > /dev/null 2>&1
mkdir -p "$(dirname "$CONFIG")" "$(dirname "$STATE")"
printf 'lang = "hu"\n' > "$CONFIG"
printf 'amount = 3\n' > "$STATE"
"$BIN" --lang en uninstall --keep-data > "$WORK/keep.log" 2>&1
check "uninstall --keep-data exit code" 0 $?
check "--keep-data leaves only the config and state folders" \
    "$(printf '%s\n' "$HOME/.config/kaktusdev/uykusuz" \
        "$HOME/.local/state/kaktusdev/uykusuz" | sort)" "$(traces)"
check "--keep-data keeps config.toml" 'lang = "hu"' "$(cat "$CONFIG")"
check "--keep-data keeps state.toml" 'amount = 3' "$(cat "$STATE")"

# ---- --dry-run changes nothing ----
"$BIN" install > /dev/null 2>&1
before=$(traces)
"$BIN" --lang en uninstall --dry-run > "$WORK/dry.log" 2>&1
check "uninstall --dry-run exit code" 0 $?
check "--dry-run changes nothing" "$before" "$(traces)"
check "--dry-run lists the binary" 1 "$(grep -c "would remove  $INSTALLED\$" "$WORK/dry.log")"

# ---- interactive question: 'n' keeps settings, Enter deletes them ----
printf 'n\n' | "$BIN" --lang en uninstall > "$WORK/ask-n.log" 2>&1
check "answer n: exit code" 0 $?
[ -f "$CONFIG" ] && [ -f "$STATE" ] && k=kept || k=deleted
check "answer n keeps settings" kept "$k"
"$BIN" install > /dev/null 2>&1
mkdir -p "$XDG_CONFIG_HOME/kaktusdev/uykusuz"
echo 'lang = "en"' > "$XDG_CONFIG_HOME/kaktusdev/uykusuz/config.toml"
"$BIN" --lang en uninstall < /dev/null > "$WORK/ask-eof.log" 2>&1
check "no answer: exit code" 0 $?
[ -f "$XDG_CONFIG_HOME/kaktusdev/uykusuz/config.toml" ] && k=kept || k=gone
check "no answer keeps settings" kept "$k"
printf '\n' | "$BIN" --lang en uninstall > "$WORK/ask-enter.log" 2>&1
check "answer Enter: exit code" 0 $?
check "answer Enter deletes settings" "" "$(traces)"

# ---- usage error ----
"$BIN" uninstall --yes --keep-data > /dev/null 2>&1
check "--yes with --keep-data is a usage error" 2 $?

if [ "$fail" != 0 ]; then
    for f in "$WORK"/*.log; do echo "--- $f"; cat "$f"; done
fi
exit "$fail"
