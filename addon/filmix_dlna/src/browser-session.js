import { spawn, execFile } from "node:child_process";
import { promisify } from "node:util";
import { mkdir, mkdtemp, chmod, chown, lstat, rm } from "node:fs/promises";
import { randomBytes } from "node:crypto";
import { connect } from "node:net";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";

const exec = promisify(execFile);
const UID = 10001, GID = 10001;
const MAX_BODY = 8 * 1024 * 1024;

function isRunning(child) {
  return Boolean(child && child.exitCode === null && child.signalCode === null);
}

async function terminate(child) {
  if (!isRunning(child)) return;
  child.kill("SIGTERM");
  for (let i = 0; i < 30 && isRunning(child); i++) await sleep(100);
  if (isRunning(child)) child.kill("SIGKILL");
}

function browserProxy(proxyUrl) {
  if (!proxyUrl) return undefined;
  const url = new URL(proxyUrl);
  return {
    server: url.protocol + "//" + url.host,
    ...(url.username ? { username: decodeURIComponent(url.username) } : {}),
    ...(url.password ? { password: decodeURIComponent(url.password) } : {})
  };
}
export const MANUAL_ACTION = "Filmix: откройте Chromium в веб-интерфейсе дополнения, обновите страницу при необходимости, пройдите проверку и войдите в аккаунт вручную.";
export const CHALLENGE = "Filmix требует проверку Cloudflare. " + MANUAL_ACTION;
export function isChallenge(response) {
  return response.headers.get("cf-mitigated")?.toLowerCase() === "challenge";
}

export class BrowserSession {
  constructor({ baseUrl, proxyUrl, allowUnsandboxed = false, debugStartup = false, log = () => {} }) {
    this.origin = new URL(baseUrl).origin;
    this.proxyUrl = proxyUrl;
    this.allowUnsandboxed = allowUnsandboxed;
    this.debugStartup = debugStartup;
    this.log = log;
    this.context = null;
    this.page = null;
    this.desktop = null;
    this.windowManager = null;
    this.vnc = null;
    this.starting = null;
    this.dir = null;
    this.socketPath = null;
    this.state = "stopped";
    this.checkedAt = null;
    this.challenge = false;
    this.confirmed = false;
  }

  status() {
    return { state: this.state, challenged: this.challenge, confirmed: this.confirmed, checkedAt: this.checkedAt };
  }

  async start() {
    if (this.starting) return this.starting;
    if (this.state === "running" && this.context && [this.desktop, this.windowManager, this.vnc].every(isRunning) && this.page && !this.page.isClosed()) return;
    this.starting = this.launch().finally(() => { this.starting = null; });
    return this.starting;
  }

  async launch() {
    await this.stop();
    this.state = "starting";
    try {
      // Only the browser account owns the persistent browser profile. It does
      // not inherit the add-on environment (API key, Filmix password, etc.).
      const profile = "/data/chromium";
      await mkdir(profile, { recursive: true, mode: 0o700 });
      const info = await lstat(profile);
      if (!info.isDirectory() || info.isSymbolicLink()) throw new Error("Invalid Chromium profile directory");
      await chown(profile, UID, GID);
      await chmod(profile, 0o700);

      await mkdir("/tmp/.X11-unix", { recursive: true, mode: 0o1777 });
      this.dir = await mkdtemp("/tmp/filmix-browser-");
      await chown(this.dir, UID, GID);
      const authority = path.join(this.dir, "Xauthority");
      this.socketPath = path.join(this.dir, "vnc.sock");
      // X11 authentication plus a private AF_UNIX VNC socket. No TCP VNC or
      // remote debugging port is exposed, even with host_network enabled.
      const display = ":88";
      const env = {
        PATH: "/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin", HOME: profile, DISPLAY: display,
        XAUTHORITY: authority, LANG: "C.UTF-8", XDG_RUNTIME_DIR: this.dir,
        XDG_CONFIG_HOME: path.join(profile, ".config"), XDG_CACHE_HOME: path.join(profile, ".cache")
      };
      await exec("xauth", ["-f", authority, "add", display, ".", randomBytes(16).toString("hex")], { uid: UID, gid: GID, env });
      const childOptions = { uid: UID, gid: GID, env, stdio: this.debugStartup ? "inherit" : "ignore" };
      // The desktop stack matches the Ozon Fresh Bridge architecture.
      this.desktop = spawn("Xvfb", [
        display, "-screen", "0", "1366x900x24", "-auth", authority,
        "-nolisten", "tcp", "-noreset"
      ], childOptions);
      this.watchDesktop("desktop", "Xvfb");

      // Wait until an authenticated X11 client can connect to the display.
      for (let i = 0; i < 80; i++) {
        if (!isRunning(this.desktop) || this.state === "error") throw new Error("Xvfb failed to start");
        try {
          await exec("xset", ["q"], { uid: UID, gid: GID, env, timeout: 1000 });
          break;
        } catch {
          if (i === 79) throw new Error("Xvfb display did not become ready");
          await sleep(100);
        }
      }
      this.windowManager = spawn("fluxbox", ["-display", display], childOptions);
      this.watchDesktop("windowManager", "Fluxbox");
      // Scrape the private Xvfb display; expose only an authenticated Ingress
      // viewer through the existing root-owned API and Unix-socket bridge.
      this.vnc = spawn("X0tigervnc", [
        "-display", display, "-rfbport", "-1", "-rfbunixpath", this.socketPath,
        "-rfbunixmode", "0600", "-SecurityTypes", "None", "-AlwaysShared",
        "-SendCutText=0", "-AcceptCutText=0"
      ], childOptions);
      this.watchDesktop("vnc", "TigerVNC");
      for (let i = 0; i < 80; i++) {
        if (![this.desktop, this.windowManager, this.vnc].every(isRunning) || this.state === "error") {
          throw new Error("Desktop services failed to start");
        }
        if (await lstat(this.socketPath).then(s => s.isSocket(), () => false)) break;
        if (i === 79) throw new Error("Local VNC socket did not become ready");
        await sleep(100);
      }

      if (this.debugStartup) process.env.DEBUG ||= "pw:browser";
      const { chromium } = await import("playwright");
      const context = await chromium.launchPersistentContext(profile, {
        executablePath: "/usr/local/bin/filmix-chromium",
        headless: false, chromiumSandbox: !this.allowUnsandboxed, viewport: null,
        env: { ...env, PLAYWRIGHT_CHROMIUM_EXECUTABLE: chromium.executablePath() },
        proxy: browserProxy(this.proxyUrl),
        args: ["--window-size=1366,900", "--window-position=0,0"],
        timeout: 35000
      });
      this.context = context;
      context.on("close", () => {
        if (this.context === context) {
          if (this.state !== "error") this.state = "stopped";
          this.confirmed = false;
        }
      });
      if (![this.desktop, this.windowManager, this.vnc].every(isRunning) || this.state === "error") {
        throw new Error("Desktop services stopped during Chromium launch");
      }
      this.page = context.pages()[0] || await context.newPage();
      const page = this.page;
      page.on("response", response => {
        try {
          if (!response.request().isNavigationRequest() || response.frame() !== page.mainFrame()) return;
          if (new URL(response.url()).origin !== this.origin) return;
          if (response.headers()["cf-mitigated"] === "challenge" || response.status() === 403) {
            this.challenge = true; this.confirmed = false;
          } else if (response.ok()) { this.challenge = false; }
        } catch {}
      });
      page.on("close", () => { this.confirmed = false; });
      this.state = "running";
      // Show the real site. No challenge-solving automation, credential
      // injection, or retries. The user controls the browser through VNC.
      void page.goto(this.origin + "/", { waitUntil: "domcontentloaded", timeout: 25000 }).catch(() => {});
      this.log("Chromium desktop started (Debian / Playwright / Xvfb / Fluxbox)");
    } catch (error) {
      const message = String(error?.message || error);
      this.log("Chromium startup error:", this.debugStartup ? message : message.split("\n")[0]);
      await this.stop();
      this.state = "error";
      throw new Error("Не удалось запустить Chromium. Проверьте журнал дополнения и поддержку изоляции Chromium.");
    }
  }

  watchDesktop(field, label) {
    const child = this[field];
    const failed = () => {
      if (this[field] !== child) return;
      this.log(label + " terminated");
      this.state = "error";
      this.confirmed = false;
      this.context?.close().catch(() => {});
    };
    child.on("error", failed);
    child.on("exit", failed);
  }

  async stop() {
    this.confirmed = false;
    this.challenge = false;
    this.checkedAt = null;
    const { context, desktop, windowManager, vnc, dir } = this;
    this.context = null; this.page = null; this.desktop = null;
    this.windowManager = null; this.vnc = null;
    this.dir = null; this.socketPath = null; this.state = "stopped";
    if (context) await Promise.race([context.close().catch(() => {}), sleep(5000)]);
    await terminate(vnc);
    await terminate(windowManager);
    await terminate(desktop);
    if (dir) await rm(dir, { recursive: true, force: true });
  }

  async authenticated() {
    if (this.state !== "running" || !this.context || !this.page || this.page.isClosed() || this.challenge) return false;
    if (new URL(this.page.url()).origin !== this.origin) return false;
    // Inspect only the presence of Filmix's existing login cookies. Never
    // export cookies or clearance tokens into backend HTTP requests or logs.
    const host = new URL(this.origin).hostname;
    const cookies = await this.context.cookies(this.origin + "/");
    const names = new Set(cookies.filter(c => {
      const domain = c.domain.replace(/^\./, "");
      return (domain === host || (c.domain.startsWith(".") && host.endsWith("." + domain))) &&
        c.value && c.value.toLowerCase() !== "deleted" && (c.expires < 0 || c.expires > Date.now() / 1000);
    }).map(c => c.name));
    return names.has("dle_user_id") && names.has("dle_password");
  }

  async confirm() {
    if (!await this.authenticated()) {
      this.confirmed = false;
      throw new Error(this.challenge ? CHALLENGE : MANUAL_ACTION);
    }
    this.confirmed = true;
    this.checkedAt = new Date().toISOString();
    return { authenticated: true, checkedAt: this.checkedAt, mode: "chromium" };
  }

  async ensureAuthenticated() {
    if (!this.confirmed || !await this.authenticated()) {
      this.confirmed = false;
      throw new Error(this.challenge ? CHALLENGE : MANUAL_ACTION);
    }
  }

  async request(url, options = {}) {
    await this.ensureAuthenticated();
    const target = new URL(url);
    if (target.origin !== this.origin) throw new Error("В режиме Chromium разрешён только настроенный домен Filmix.");
    // Browser-managed Cookie, Origin, User-Agent and Referer headers are
    // deliberately not copied from the server HTTP transport.
    const headers = {};
    for (const [k,v] of new Headers(options.headers || {})) {
      if (["accept", "content-type", "x-requested-with"].includes(k)) headers[k] = v;
    }
    let result;
    try {
      result = await this.page.evaluate(async ({ url, method, headers, body, origin, limit }) => {
        if (location.origin !== origin) throw new Error("Filmix page is not open");
        const response = await fetch(url, {
          method, headers, ...(body == null ? {} : {body}),
          credentials: "same-origin", mode: "same-origin", redirect: "follow",
          signal: AbortSignal.timeout(20000)
        });
        if (new URL(response.url).origin !== origin) throw new Error("Cross-origin redirect");
        const challenge = response.headers.get("cf-mitigated") === "challenge";
        if (challenge || response.status === 403) {
          await response.body?.cancel();
          return { status: response.status, challenge, url: response.url, body: "" };
        }
        const reader = response.body?.getReader();
        const chunks = [];
        let size = 0;
        if (reader) {
          try {
            for (;;) {
              const { done, value } = await reader.read();
              if (done) break;
              if (size + value.length > limit) throw new Error("Response too large");
              chunks.push(value); size += value.length;
            }
          } finally { await reader.cancel().catch(() => {}); }
        }
        const bytes = new Uint8Array(size);
        let offset = 0;
        for (const chunk of chunks) { bytes.set(chunk, offset); offset += chunk.length; }
        let raw = "";
        for (let i = 0; i < bytes.length; i += 32768) raw += String.fromCharCode(...bytes.subarray(i, i + 32768));
        return { status: response.status, challenge, url: response.url, body: btoa(raw) };
      }, { url: target.href, method: options.method || "GET", headers,
        body: options.body == null ? null : String(options.body), origin: this.origin, limit: MAX_BODY });
    } catch {
      this.confirmed = false;
      throw new Error("Запрос Chromium не выполнен. " + MANUAL_ACTION);
    }
    if (result.challenge || result.status === 403) {
      this.challenge = result.challenge;
      this.confirmed = false;
      throw new Error(result.challenge ? CHALLENGE : "Filmix вернул HTTP 403. " + MANUAL_ACTION);
    }
    const response = new Response([204,205,304].includes(result.status) ? null : Buffer.from(result.body, "base64"), { status: result.status });
    Object.defineProperty(response, "url", { value: result.url });
    return response;
  }

  connectDesktop() {
    if (this.state !== "running" || !this.socketPath) throw new Error("Chromium is not running");
    return connect({ path: this.socketPath });
  }
}
