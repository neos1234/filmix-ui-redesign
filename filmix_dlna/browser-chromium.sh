#!/bin/sh
set -eu
# Keep Playwright's private control pipe and use the dedicated browser account.
exec /usr/bin/setpriv --reuid=10001 --regid=10001 --clear-groups "$PLAYWRIGHT_CHROMIUM_EXECUTABLE" "$@"
