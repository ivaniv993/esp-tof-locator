// The tag's console over its field Wi-Fi (lib/fieldweb), for a phone without
// Web Serial. Same events as SerialConsole ("line", "connect", "disconnect"),
// so tag-link.js works on top of it.
//
//   send(line)  POST /api/cmd; every line the command printed (its reply
//               included) comes back in the answer and is emitted at once.
//   events      polled from /api/events?after=N while connected; a poll that
//               fails marks the link "offline" and is retried.
//
// Extra event: "status" detail: { online } when the link goes up or down.

const POLL_MS = 700;
const RETRY_MS = 2000;
const REQUEST_TIMEOUT_MS = 5000;

async function fetchJson(url, options = {}) {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), REQUEST_TIMEOUT_MS);
  try {
    const response = await fetch(url, { ...options, cache: "no-store", signal: controller.signal });
    if (!response.ok) throw new Error(`HTTP ${response.status}`);
    return await response.json();
  } finally {
    clearTimeout(timer);
  }
}

export class HttpConsole extends EventTarget {
  constructor({ base = "" } = {}) {
    super();
    this.base = base;
    this.running = false;
    this.online = false;
    this.after = null; // number of the last event seen; null = not yet polled
    this.timer = null;
  }

  // The page is served by the tag itself.
  static servedByTag() {
    return location.protocol === "http:" && location.hostname === "192.168.4.1";
  }

  get connected() {
    return this.running;
  }

  async connect() {
    if (this.running) return;
    this.running = true;
    this.dispatchEvent(new Event("connect"));
    this.poll();
  }

  async disconnect() {
    if (!this.running) return;
    this.running = false;
    clearTimeout(this.timer);
    this.setOnline(false);
    this.dispatchEvent(new Event("disconnect"));
  }

  async send(text) {
    if (!this.running) throw new Error("not connected");
    let answer;
    try {
      answer = await fetchJson(`${this.base}/api/cmd`, {
        method: "POST",
        headers: { "Content-Type": "text/plain" },
        body: text,
      });
    } catch (error) {
      this.setOnline(false);
      throw new Error(`тег не відповідає (${error.message})`);
    }
    this.setOnline(true);
    for (const json of answer.lines ?? []) this.emitJson(json);
  }

  setOnline(online) {
    if (online === this.online) return;
    this.online = online;
    this.dispatchEvent(new CustomEvent("status", { detail: { online } }));
  }

  async poll() {
    if (!this.running) return;
    let delay = POLL_MS;
    try {
      const after = this.after ?? 0;
      const answer = await fetchJson(`${this.base}/api/events?after=${after}`);
      // Lines from before the page opened are old news: skip them once.
      if (this.after !== null && answer.last >= after) {
        for (const json of answer.lines ?? []) this.emitJson(json);
      }
      // The tag restarted (numbers began again): start over.
      this.after = answer.last < after ? null : answer.last;
      this.setOnline(true);
    } catch {
      this.setOnline(false);
      delay = RETRY_MS;
    }
    if (this.running) this.timer = setTimeout(() => this.poll(), delay);
  }

  emitJson(json) {
    this.dispatchEvent(new CustomEvent("line", { detail: { text: JSON.stringify(json), json } }));
  }
}
