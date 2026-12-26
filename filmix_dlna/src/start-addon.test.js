import test from "node:test";
import assert from "node:assert/strict";
import { applyAddonOptions } from "./start-addon.js";

test("Debian entrypoint preserves static proxy and existing options", () => {
  const env = { FILMIX_BASE_URL: "https://existing.example" };
  applyAddonOptions({
    http_proxy: "http://192.0.2.1:10808",
    filmix_login: "test",
    filmix_password: "example password",
    api_key: "fixture",
    filmix_access_mode: "chromium",
    browser_allow_unsandboxed: false,
    arbitrary_key: "ignored"
  }, env);
  assert.deepEqual(env, {
    PORT: "8099", FILMIX_BASE_URL: "https://existing.example",
    HTTP_PROXY_URL: "http://192.0.2.1:10808",
    FILMIX_LOGIN: "test", FILMIX_PASSWORD: "example password",
    API_KEY: "fixture", FILMIX_ACCESS_MODE: "chromium",
    BROWSER_ALLOW_UNSANDBOXED: "false"
  });
});

test("entrypoint rejects malformed option values without logging their contents", () => {
  assert.throws(() => applyAddonOptions({ api_key: {} }, {}), /Invalid add-on option: api_key/);
});
