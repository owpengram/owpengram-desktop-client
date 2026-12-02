# shellcheck shell=bash
#
# Build log + live LAN progress page, shared by scripts/build-linux.sh and
# scripts/build-mac.sh. Sourced, not run. Works with macOS's bash 3.2.
#
#   owpg_build_log_start <platform> <title> <subtitle>
#
# From that call on, everything the calling script prints (and every command
# it runs) is also written to logs/build-<platform>.log, the script's pid goes
# to logs/build-<platform>.pid, and "EXIT <code> <date>" is appended when the
# script ends. Then tools/build-monitor/build_monitor.py is (re)started in the
# background and serves that log as a live page on http://<this-host>:8090.
# The page keeps showing the result after the build ends; the next build
# restarts it.
#
# Env:
#   OWPENGRAM_BUILD_MONITOR=0        don't start the page (the log is still written)
#   OWPENGRAM_BUILD_MONITOR_PORT=N   port for the page (default 8090)
#
# The page is reachable by anyone on the LAN. It only reads the log, and it
# masks API hashes and other 32-hex tokens before showing a line.

owpg_build_log_finish() {
    echo "EXIT $1 $(date)"
}

owpg_lan_ip() {
    local ip=""
    if command -v ipconfig >/dev/null 2>&1 && [ "$(uname -s)" = "Darwin" ]; then
        ip="$(ipconfig getifaddr en0 2>/dev/null || ipconfig getifaddr en1 2>/dev/null || true)"
    elif command -v hostname >/dev/null 2>&1; then
        ip="$(hostname -I 2>/dev/null | awk '{print $1}')"
    fi
    echo "${ip:-localhost}"
}

owpg_build_monitor_start() {
    local title="$1" subtitle="$2"
    local port="${OWPENGRAM_BUILD_MONITOR_PORT:-8090}"
    local logs_dir="$REPO_ROOT/logs"
    local mon_pid_file="$logs_dir/build-monitor.pid"
    local py
    py="$(command -v python3 || true)"
    if [ -z "$py" ]; then
        echo "[WARN] python3 not found - live build page disabled (log: $OWPG_BUILD_LOG)"
        return 0
    fi
    # One page per checkout: replace the one an earlier build left running
    # (only if that pid really is the monitor - pids get reused).
    if [ -f "$mon_pid_file" ]; then
        local old_pid
        old_pid="$(cat "$mon_pid_file")"
        if ps -p "$old_pid" -o command= 2>/dev/null | grep -q build_monitor.py; then
            kill "$old_pid" 2>/dev/null || true
            sleep 1
        fi
    fi
    # Ignore Ctrl+C in the page process, so stopping a build keeps the page
    # (and the error it shows) up. Python keeps an inherited SIG_IGN.
    ( trap '' INT; exec nohup "$py" "$REPO_ROOT/tools/build-monitor/build_monitor.py" \
        --log "$OWPG_BUILD_LOG" --pid-file "$OWPG_BUILD_PID_FILE" --port "$port" \
        --title "$title" --subtitle "$subtitle" \
        > "$logs_dir/build-monitor.out" 2>&1 < /dev/null ) &
    echo $! > "$mon_pid_file"
    sleep 1
    if kill -0 "$(cat "$mon_pid_file")" 2>/dev/null; then
        echo "Live build page: http://$(owpg_lan_ip):$port  (OWPENGRAM_BUILD_MONITOR=0 to skip)"
    else
        echo "[WARN] Live build page did not start (port $port busy?) - see $logs_dir/build-monitor.out"
        rm -f "$mon_pid_file"
    fi
}

owpg_build_log_start() {
    local platform="$1" title="$2" subtitle="$3"
    local logs_dir="$REPO_ROOT/logs"
    mkdir -p "$logs_dir"
    OWPG_BUILD_LOG="$logs_dir/build-$platform.log"
    OWPG_BUILD_PID_FILE="$logs_dir/build-$platform.pid"
    : > "$OWPG_BUILD_LOG"
    echo "$$" > "$OWPG_BUILD_PID_FILE"
    exec > >(tee -a "$OWPG_BUILD_LOG") 2>&1
    trap 'owpg_build_log_finish $?' EXIT
    echo "START $(date)"
    echo "Build log: $OWPG_BUILD_LOG"
    if [ "${OWPENGRAM_BUILD_MONITOR:-1}" != "0" ]; then
        owpg_build_monitor_start "$title" "$subtitle"
    fi
}
