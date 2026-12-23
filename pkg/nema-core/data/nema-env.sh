# Sourced by nema-launch and the startup script: loads ~/.config/nema/nema.conf and
# turns the older NEMA_* on/off switches into one list, NEMA_DISABLE.
nema_load_config() {
    # shellcheck disable=SC1091
    [ -r "$1/nema.conf" ] && . "$1/nema.conf"
    NEMA_DISABLE="${NEMA_DISABLE:-}"
    [ "${NEMA_PANEL:-}" = 0 ]             && NEMA_DISABLE="$NEMA_DISABLE nema-panel"
    [ "${NEMA_NOTIFICATIONS:-}" = 0 ]     && NEMA_DISABLE="$NEMA_DISABLE notifications"
    [ "${NEMA_DESKTOP_ICONS:-}" = 0 ]     && NEMA_DISABLE="$NEMA_DISABLE desktop-icons"
    [ "${NEMA_NETWORK_APPLET:-}" = 0 ]    && NEMA_DISABLE="$NEMA_DISABLE network-applet"
    [ "${NEMA_VOLUME_APPLET:-}" = 0 ]     && NEMA_DISABLE="$NEMA_DISABLE volume"
    [ "${NEMA_POLKIT:-}" = 0 ]            && NEMA_DISABLE="$NEMA_DISABLE polkit"
    [ "${NEMA_COMPOSITOR:-}" = 0 ]        && NEMA_DISABLE="$NEMA_DISABLE compositor"
    [ "${NEMA_START:-}" = 0 ]             && NEMA_DISABLE="$NEMA_DISABLE nema-start"
    [ "${NEMA_START_RESIDENT:-}" = 0 ]    && NEMA_DISABLE="$NEMA_DISABLE nema-start"
    export NEMA_DISABLE
}
