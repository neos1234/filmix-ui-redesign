import test from "node:test";
import assert from "node:assert/strict";
import { BrowserSession, isChallenge } from "./browser-session.js";
import { BrowserTickets } from "./browser-tickets.js";
import { FilmixAuthClient } from "./filmix-auth.js";

const origin = "https://filmix.example";
function session() {
  const b = new BrowserSession({ baseUrl: origin });
  b.state = "running";
  b.context = {
    cookies: async () => ["dle_user_id", "dle_password"].map(name =>
      ({ name, value: "fixture", domain: "filmix.example", expires: -1 }))
  };
  b.page = {
    isClosed: () => false, url: () => origin + "/",
    evaluate: async (_fn, args) => ({ status: 200, challenge: false, url: args.url, body: Buffer.from("ok").toString("base64") })
  };
  return b;
}

test("single-use viewer ticket expires and a new ticket replaces it", () => {
  let now = 100;
  const t = new BrowserTickets({ now: () => now, ttl: 10 });
  const a = t.issue(), b = t.issue();
  assert.equal(t.consume(a), false);
  assert.equal(t.consume(b), true);
  assert.equal(t.consume(b), false);
  const c = t.issue(); now += 10;
  assert.equal(t.consume(c), false);
});

test("browser requests require confirmation and only use the configured origin", async () => {
  const b = session();
  await assert.rejects(b.request(origin), /войдите/);
  assert.equal((await b.confirm()).authenticated, true);
  await assert.rejects(b.request("https://other.example/"), /домен/);
  const response = await b.request(origin + "/catalog");
  assert.equal(await response.text(), "ok");
});

test("browser keeps browser-managed headers private", async () => {
  const b = session(); await b.confirm();
  b.page.evaluate = async (_fn, args) => {
    assert.deepEqual(args.headers, { "accept":"application/json" });
    return { status: 200, challenge: false, url: args.url, body: "" };
  };
  await b.request(origin, { headers: {
    Accept: "application/json", Cookie: "secret", Origin: origin,
    "User-Agent":"test", Referer:origin
  }});
});

test("challenge invalidates browser confirmation and stops further requests", async () => {
  const b = session(); await b.confirm();
  let requests = 0;
  b.page.evaluate = async () => { requests++; return { status:403, challenge:true }; };
  await assert.rejects(b.request(origin), /Cloudflare/);
  await assert.rejects(b.request(origin), /Cloudflare/);
  assert.equal(requests, 1);
  assert.equal(b.confirmed, false);
});

test("legacy HTTP challenge is reported without adopting challenge cookies", async () => {
  const r = new Response("challenge", { status:403, headers:{"cf-mitigated":"challenge","set-cookie":"cf_clearance=fixture"} });
  assert.equal(isChallenge(r), true);
  const client = new FilmixAuthClient({baseUrl:origin, login:"x", password:"y",fetchImpl: async()=>r});
  await assert.rejects(client.authenticate(), /Cloudflare/);
  assert.equal(client.cookieHeader, "");
});
