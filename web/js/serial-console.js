// Web Serial line transport for the device's command shell.
//
// Events:
//   "line"       detail: { text, json }  one received line; json is the parsed
//                                         object or null for non-JSON text
//   "connect"    port opened
//   "disconnect" port closed (by us or because the device went away)

export class SerialConsole extends EventTarget {
  constructor({ baudRate = 115200 } = {}) {
    super();
    this.baudRate = baudRate;
    this.port = null;
    this.reader = null;
    this.readLoopDone = null;
    this.encoder = new TextEncoder();
  }

  static supported() {
    return "serial" in navigator;
  }

  get connected() {
    return this.port !== null;
  }

  async connect() {
    if (this.port) return;
    const port = await navigator.serial.requestPort();
    await port.open({ baudRate: this.baudRate });
    this.port = port;
    navigator.serial.addEventListener("disconnect", this.onUsbDisconnect);
    this.readLoopDone = this.readLoop();
    this.dispatchEvent(new Event("connect"));
  }

  async disconnect() {
    if (!this.port) return;
    const port = this.port;
    this.port = null;
    navigator.serial.removeEventListener("disconnect", this.onUsbDisconnect);
    try {
      if (this.reader) await this.reader.cancel();
      await this.readLoopDone;
    } catch {
      // the device may already be gone
    }
    try {
      await port.close();
    } catch {
      // ignore
    }
    this.dispatchEvent(new Event("disconnect"));
  }

  async send(text) {
    if (!this.port || !this.port.writable) throw new Error("not connected");
    const writer = this.port.writable.getWriter();
    try {
      await writer.write(this.encoder.encode(`${text}\n`));
    } finally {
      writer.releaseLock();
    }
  }

  onUsbDisconnect = (event) => {
    if (event.target === this.port || event.port === this.port) this.disconnect();
  };

  async readLoop() {
    const decoder = new TextDecoder();
    let buffer = "";
    while (this.port && this.port.readable) {
      this.reader = this.port.readable.getReader();
      try {
        for (;;) {
          const { value, done } = await this.reader.read();
          if (done) break;
          buffer += decoder.decode(value, { stream: true });
          let newline;
          while ((newline = buffer.indexOf("\n")) >= 0) {
            const text = buffer.slice(0, newline).replace(/\r$/, "");
            buffer = buffer.slice(newline + 1);
            if (text.length > 0) this.emitLine(text);
          }
        }
      } catch {
        // read error (e.g. device reset); the outer loop retries while open
      } finally {
        this.reader.releaseLock();
        this.reader = null;
      }
    }
    // The stream died while we still think we are connected (fatal read
    // error): close properly. Deferred, because disconnect() awaits this loop.
    if (this.port) setTimeout(() => this.disconnect(), 0);
  }

  emitLine(text) {
    let json = null;
    if (text.startsWith("{")) {
      try {
        json = JSON.parse(text);
      } catch {
        json = null;
      }
    }
    this.dispatchEvent(new CustomEvent("line", { detail: { text, json } }));
  }
}
