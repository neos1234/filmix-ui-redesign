import { chmod, readFile } from "node:fs/promises";
import { pathToFileURL } from "node:url";

const OPTION_MAP = {
  filmix_base_url: "FILMIX_BASE_URL",
  filmix_login: "FILMIX_LOGIN",
  filmix_password: "FILMIX_PASSWORD",
  public_base_url: "PUBLIC_BASE_URL",
  http_proxy: "HTTP_PROXY_URL",
  api_key: "API_KEY",
  filmix_access_mode: "FILMIX_ACCESS_MODE",
  browser_allow_unsandboxed: "BROWSER_ALLOW_UNSANDBOXED",
  log_level: "LOG_LEVEL"
};

export function applyAddonOptions(options, env) {
  env.PORT = "8099";
  for (const [option, variable] of Object.entries(OPTION_MAP)) {
    if (!Object.hasOwn(options, option)) continue;
    const value = options[option];
    if (typeof value !== "string" && typeof value !== "boolean") {
      throw new Error("Invalid add-on option: " + option);
    }
    env[variable] = String(value);
  }
}

async function start() {
  let options = {};
  try {
    await chmod("/data/options.json", 0o600);
    options = JSON.parse(await readFile("/data/options.json", "utf8"));
  } catch (error) {
    if (error.code !== "ENOENT") {
      // Do not log the JSON document or its values (it contains credentials).
      throw new Error("Cannot read Home Assistant add-on options");
    }
  }
  if (!options || typeof options !== "object" || Array.isArray(options)) {
    throw new Error("Invalid Home Assistant add-on options");
  }
  applyAddonOptions(options, process.env);
  await import("./server.js");
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  await start();
}
