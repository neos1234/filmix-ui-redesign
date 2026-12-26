#!/bin/sh
set -eu
cd /app
exec node src/start-addon.js
