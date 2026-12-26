#!/bin/sh
# Preserve the private DevTools pipe from Puppeteer, but drop root privileges.
exec /sbin/su-exec filmix-browser env HOME=/data/chromium XDG_CONFIG_HOME=/data/chromium/.config XDG_CACHE_HOME=/data/chromium/.cache /usr/bin/chromium "$@"
