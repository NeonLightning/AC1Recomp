# Explicit user actions only. Leave the SDK, profiles and game files untouched.
case "${1:-}" in
    --check-for-update|--update|--describe-update)
        if [ "${RECOMPLAUNCHER:-}" = 1 ]; then
            echo "RecompLauncher updates this game." >&2
            exit 2
        fi
        if [ -z "${APPIMAGE:-}" ] || [ ! -f "$APPIMAGE" ]; then
            echo "Run this option on the original AC1Recomp AppImage." >&2
            exit 2
        fi
        image=$APPIMAGE
        case "$1" in
            --check-for-update) set -- --check-for-update ;;
            --describe-update) set -- --describe ;;
            --update) set -- ;;
        esac
        unset APPIMAGE APPIMAGE_EXTRACT_AND_RUN
        exec "$APPDIR/usr/libexec/appimageupdatetool" --appimage-extract-and-run "$@" "$image"
        ;;
esac
