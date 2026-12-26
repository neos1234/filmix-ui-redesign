#!/usr/bin/with-contenv bashio
set -e

export PORT=8099
export FILMIX_BASE_URL="$(bashio::config 'filmix_base_url')"
export FILMIX_LOGIN="$(bashio::config 'filmix_login')"
export FILMIX_PASSWORD="$(bashio::config 'filmix_password')"
export PUBLIC_BASE_URL="$(bashio::config 'public_base_url')"
export HTTP_PROXY_URL="$(bashio::config 'http_proxy')"
export API_KEY="$(bashio::config 'api_key')"
export FILMIX_ACCESS_MODE="$(bashio::config 'filmix_access_mode')"
export BROWSER_ALLOW_UNSANDBOXED="$(bashio::config 'browser_allow_unsandboxed')"
export LOG_LEVEL="$(bashio::config 'log_level')"

if [ -f /data/options.json ]; then chmod 600 /data/options.json; fi

cd /app
exec node src/server.js
