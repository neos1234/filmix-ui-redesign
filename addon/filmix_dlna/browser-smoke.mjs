// Run only on a disposable container with a synthetic local website.
import { createServer } from "node:http";
import assert from "node:assert/strict";
import { once } from "node:events";
import { setTimeout as sleep } from "node:timers/promises";
import { BrowserSession } from "./src/browser-session.js";

let visits = 0;
const fixture = createServer((req, res) => {
  if (req.url === "/blocked") {
    res.writeHead(403, { "cf-mitigated": "challenge" });
    return res.end("fixture challenge");
  }
  if (req.url === "/catalog") {
    assert.match(req.headers.cookie || "", /dle_user_id=fixture/);
    return res.end("fixture catalog");
  }
  if (req.url === "/" && visits++ === 0) {
    res.setHeader("Set-Cookie", ["dle_user_id=fixture; Path=/; Max-Age=3600", "dle_password=fixture; Path=/; Max-Age=3600"]);
  }
  res.setHeader("Content-Type","text/html");
  res.end("<html><title>Fixture</title><p>Local test only</p></html>");
});
fixture.listen(0,"127.0.0.1");
await once(fixture,"listening");
const origin = "http://127.0.0.1:" + fixture.address().port;
const browser = new BrowserSession({ baseUrl: origin, proxyUrl: "", allowUnsandboxed: process.env.SMOKE_UNSANDBOXED === "true", debugStartup: true, log: console.log });
try {
  await browser.start();
  for(let i=0;i<50 && !await browser.authenticated();i++) await sleep(200);
  assert.equal((await browser.confirm()).authenticated,true);
  const vnc = browser.connectDesktop();
  try {
    const [data] = await once(vnc,"data",{ signal: AbortSignal.timeout(10000) });
    assert.match(data.toString(), /^RFB /);
  } finally { vnc.destroy(); }
  assert.equal(await (await browser.request(origin+"/catalog")).text(),"fixture catalog");
  await assert.rejects(browser.request(origin+"/blocked"), /Cloudflare/);
  await assert.rejects(browser.request(origin+"/catalog"), /Cloudflare/);
  await browser.stop();
  await browser.start();
  for (let i=0; i<50 && !await browser.authenticated(); i++) await sleep(200);
  assert.equal((await browser.confirm()).authenticated, true);
  assert.equal(await (await browser.request(origin+"/catalog")).text(), "fixture catalog");
  console.log("Chromium, local VNC desktop, persistent profile and browser session smoke test passed");
} finally {
  await browser.stop();
  fixture.closeAllConnections();
  await new Promise(resolve=>fixture.close(resolve));
}
