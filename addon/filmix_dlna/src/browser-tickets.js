import { randomBytes } from "node:crypto";

export class BrowserTickets {
  constructor({ now = Date.now, ttl = 45000 } = {}) {
    this.now = now; this.ttl = ttl; this.ticket = null;
  }
  issue() {
    const value = randomBytes(32).toString("hex");
    this.ticket = { value, expires: this.now() + this.ttl };
    return value;
  }
  consume(value) {
    if (typeof value !== "string" || !/^[0-9a-f]{64}$/.test(value) ||
        this.ticket?.value !== value || this.ticket.expires <= this.now()) return false;
    this.ticket = null;
    return true;
  }
  clear() { this.ticket = null; }
}
