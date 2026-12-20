// Request/reply on top of the serial console: run("set olat 50.45") sends
// the command and resolves with its {"type":"reply"} line (rejects on
// ok:false or when no reply comes in time).

const REPLY_TIMEOUT_MS = 3000;

export function createRunner(serial, sendCommand) {
  return function run(command) {
    const name = command.split(/\s+/)[0];
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        serial.removeEventListener("line", onLine);
        reject(new Error(`немає відповіді на «${command}»`));
      }, REPLY_TIMEOUT_MS);
      const onLine = (event) => {
        const { json } = event.detail;
        if (!json || json.type !== "reply" || json.cmd !== name) return;
        clearTimeout(timer);
        serial.removeEventListener("line", onLine);
        if (json.ok === false) reject(new Error(`«${command}»: ${json.err ?? "помилка"}`));
        else resolve(json);
      };
      serial.addEventListener("line", onLine);
      sendCommand(command);
    });
  };
}
