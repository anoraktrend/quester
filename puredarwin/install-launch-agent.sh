#!/bin/bash
# Install Quester as a launchd job on PureDarwin, so it gets the session
# environment from the job instead of from a shell.
#
#   ./install-launch-agent.sh             render, install, load
#   ./install-launch-agent.sh --start     ... and start it now
#   ./install-launch-agent.sh --print     show the rendered plist, write nothing
#   ./install-launch-agent.sh --remove    unload and delete it
#
# Then, any time:  launchctl start net.helltop.quester
#                  launchctl stop  net.helltop.quester
#
# PureDarwin has no usable per-user GUI domain (`launchctl bootstrap gui/501`
# fails with "Input/output error", and `launchctl setenv` from an ssh session
# says "Socket is not connected"), so the agent is loaded in the system domain
# with `launchctl load -F` and the job drops to the console user through its
# UserName key.  launchd skips a plist it finds world-writable or owned by a
# non-root user ("Dubious ownership on file (skipping)"), hence the chown/chmod.
# Quester itself also derives these defaults (src/main.cpp), so this is an
# override, not a requirement.
set -u

LABEL="net.helltop.quester"
TEMPLATE="$(dirname "$0")/net.helltop.quester.plist.in"
TARGET="/Library/LaunchAgents/$LABEL.plist"
BIN="${QUESTER_BIN:-/Applications/Quester.app/Contents/MacOS/quester}"

MODE=install
[ $# -gt 0 ] && case "$1" in
    --print)  MODE=print ;;
    --remove) MODE=remove ;;
    --start)  MODE=install_start ;;
    -h|--help) sed -n '2,20p' "$0"; exit 0 ;;
    *) echo "unknown option: $1" >&2; exit 2 ;;
esac

as_root() {
    if [ "$(id -u)" = 0 ]; then "$@"
    elif command -v sudo >/dev/null 2>&1; then sudo "$@"
    else echo "need root to write $TARGET" >&2; return 1; fi
}

if [ "$MODE" = remove ]; then
    as_root launchctl remove "$LABEL" 2>/dev/null
    as_root launchctl unload -F "$TARGET" 2>/dev/null
    as_root rm -f "$TARGET"
    echo "removed $TARGET"
    exit 0
fi

[ -r "$TEMPLATE" ] || { echo "no template at $TEMPLATE" >&2; exit 1; }
[ -x "$BIN" ] || echo "warning: no executable at $BIN (pass QUESTER_BIN=/path)" >&2

# The console user's own variables: the job must run as the account that owns
# the desktop, or Quester's library and presets land in another HOME.
USER_NAME="${SUDO_USER:-$(id -un)}"
USER_ID="$(id -u "$USER_NAME")"
USER_GROUP="$(id -gn "$USER_NAME")"
# PureDarwin keeps accounts in directoryservice, not in /etc/passwd: the file is
# world-readable but holds only the stock entries.  users.passwd is the flat
# export of the local users and it is readable without root, so take the home
# directory from there when the passwd file does not know the account.
USER_HOME="$(awk -F: -v u="$USER_NAME" '$1==u && $6 != "" {print $6; exit}' \
    /etc/passwd /var/db/dslocal/nodes/Default/users.passwd 2>/dev/null)"
if [ -z "$USER_HOME" ] && [ -d "/Users/$USER_NAME" ]; then
    USER_HOME="/Users/$USER_NAME"
fi
# Only trust $HOME when this really is the invoking account: through sudo it is
# the target's (/var/root), which would put Quester's library in root's home.
if [ -z "$USER_HOME" ] && [ "$(id -un)" = "$USER_NAME" ]; then
    USER_HOME="$HOME"
fi
[ -n "$USER_HOME" ] || { echo "cannot resolve the home directory for $USER_NAME" >&2; exit 1; }

# launchd gives a job no HOME of its own, so every path here is resolved now.
RUNTIME_DIR="/var/run/user/$USER_ID"
WAYLAND_DISPLAY="${WAYLAND_DISPLAY:-}"
if [ -z "$WAYLAND_DISPLAY" ]; then
    # PureDarwin's compositor runs in the console user's runtime dir, which is
    # not necessarily the one that owns the session, and /var/run/user/<other>
    # is not readable by this uid - a glob there expands to nothing.  Test the
    # standard libwayland names by path instead: traverse (x) is enough for that.
    for candidate in "$RUNTIME_DIR" /var/run/user/0 /var/run/user; do
        for name in wayland-0 wayland-1 wayland-2; do
            if [ -S "$candidate/$name" ]; then
                WAYLAND_DISPLAY="$candidate/$name"
                break 2
            fi
        done
    done
fi
[ -n "$WAYLAND_DISPLAY" ] || echo "warning: no Wayland socket found; the job will start but draw no window" >&2

LOG_DIR="$USER_HOME/Library/Logs/Quester"
LOG_PATH="$LOG_DIR/launchd.log"
mkdir -p "$LOG_DIR" 2>/dev/null || LOG_PATH="/tmp/$LABEL.log"

render() {
    sed -e "s|@USER@|$USER_NAME|g" \
        -e "s|@GROUP@|$USER_GROUP|g" \
        -e "s|@HOME@|$USER_HOME|g" \
        -e "s|@RUNTIME_DIR@|$RUNTIME_DIR|g" \
        -e "s|@WAYLAND_DISPLAY@|$WAYLAND_DISPLAY|g" \
        -e "s|@QUESTER_BIN@|$BIN|g" \
        -e "s|@LOG_PATH@|$LOG_PATH|g" \
        "$TEMPLATE"
}

if [ "$MODE" = print ]; then
    render
    exit 0
fi

STAGED="/tmp/$LABEL.plist.$$"
render > "$STAGED" || { echo "rendering failed" >&2; rm -f "$STAGED"; exit 1; }

# Replace, then load: launchd keeps the env of an already-loaded job, so a
# reload is the only way a changed plist takes effect.
as_root launchctl remove "$LABEL" 2>/dev/null
as_root launchctl unload -F "$TARGET" 2>/dev/null
as_root cp "$STAGED" "$TARGET" || { rm -f "$STAGED"; exit 1; }
rm -f "$STAGED"
as_root chown root:wheel "$TARGET"
as_root chmod 644 "$TARGET"
# The log path is created above, as root when this runs through sudo; the job
# runs as the console user, and launchd writes the file as that user too.
as_root chown "$USER_NAME:$USER_GROUP" "$LOG_DIR" "$LOG_PATH" 2>/dev/null
as_root launchctl load -F "$TARGET"

echo "installed $TARGET"
echo "  user=$USER_NAME uid=$USER_ID group=$USER_GROUP home=$USER_HOME"
echo "  wayland=$WAYLAND_DISPLAY  bin=$BIN  log=$LOG_PATH"
as_root launchctl list | grep -i quester \
    || echo "  (not listed: PD ships no plutil, so re-run with --print and check the XML)"

if [ "$MODE" = install_start ]; then
    as_root launchctl start "$LABEL"
    sleep 3
    if ps -Ao pid,uid,comm | awk -v u="$USER_ID" '$3 ~ /quester$/ && $2 == u {found=1} END {exit !found}'; then
        echo "started (window should be on the Argon desktop; log: $LOG_PATH)"
    else
        echo "did not start; last log lines:"; tail -5 "$LOG_PATH" 2>&1
    fi
else
    echo "start it with:  launchctl start $LABEL"
fi
