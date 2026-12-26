#!/bin/sh
# Preserve the private DevTools pipe from Puppeteer, but drop root privileges.
exec su-exec filmix-browser /usr/bin/chromium "$@"
