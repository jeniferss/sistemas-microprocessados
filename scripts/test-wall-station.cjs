const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");

const script = fs.readFileSync("services/wall-station/wall-station.js", "utf8");
let now = 100;
const elements = new Map();
const buttons = ["ARM", "DISARM", "ACK", "TEST"].map((cmd) => ({
  dataset: { cmd },
  disabled: true,
}));
const get = (id) => {
  if (!elements.has(id))
    elements.set(id, { value: "", disabled: false, textContent: "", className: "" });
  return elements.get(id);
};
const context = {
  document: {
    getElementById: get,
    querySelectorAll: () => buttons,
    addEventListener() {},
    visibilityState: "visible",
  },
  navigator: {},
  window: {},
  location: { protocol: "http:" },
  performance: { now: () => now },
  console,
  setInterval() {},
  setTimeout() {
    return 1;
  },
  clearTimeout() {},
};
vm.runInNewContext(
  script +
    "\n globalThis.test = { start() { base='sm/g01/boia01'; phase='connected'; subscribed=true; activated=true; startedAt=clock(); }, receive, render, stop };",
  context
);
const test = context.test;
const snapshot = (seq, state, alarm) =>
  JSON.stringify({
    boot_id: "boot",
    seq,
    uptime_ms: seq * 5000,
    state,
    alarm,
    sensor_ok: true,
    central_ok: true,
    event_count: 0,
    gap_count: 0,
  });
const receive = (seq, state, alarm, topic = "heartbeat") =>
  test.receive("sm/g01/boia01/" + topic, snapshot(seq, state, alarm), { retain: false });
test.start();
receive(1, "DESARMADO", false);
test.render();
assert.equal(buttons[0].disabled, true, "Primeira mensagem não comprova progresso");
assert.equal(get("heroLabel").textContent, "AGUARDANDO CONFIRMAÇÃO");
now += 2000;
receive(2, "DESARMADO", false, "telemetry");
test.render();
assert.equal(buttons[0].disabled, true, "Telemetria de depuração não confirma progresso");
now += 3000;
receive(2, "ALARME", true);
test.render();
assert.equal(get("heroTitle").textContent, "ALARME");
assert.deepEqual(
  buttons.map((b) => b.disabled),
  [true, true, false, true]
);
now += 100;
receive(3, "DESARMADO", false);
test.render();
assert.equal(get("heroTitle").textContent, "DESARMADO");
assert.deepEqual(
  buttons.map((b) => b.disabled),
  [false, true, true, false]
);
now += 100;
receive(4, "VIGIANDO", false);
test.render();
assert.deepEqual(
  buttons.map((b) => b.disabled),
  [true, false, true, true]
);
for (let seq = 5; seq <= 14; seq++) {
  now += 5000;
  receive(seq, "DESARMADO", false);
  test.render();
  assert.equal(get("heroTitle").textContent, "DESARMADO", "Heartbeat mantém comunicação");
}
now += 15000;
receive(15, "DESARMADO", false, "telemetry");
test.render();
assert.equal(get("heroTitle").textContent, "SEM COMUNICAÇÃO", "Perda real é sinalizada");
assert.ok(
  buttons.every((b) => b.disabled),
  "Comandos são bloqueados sem dados atuais"
);
test.receive("sm/g01/boia01/alarm", "1", { retain: true });
test.stop();
test.render();
assert.equal(get("heroTitle").textContent, "ALARME", "Falha não apaga o último alarme");
test.stop(true);
now += 20000;
test.render();
assert.equal(get("heroTitle").textContent, "AGUARDANDO", "Desconexão manual não é falha");
assert.equal(get("heroLabel").textContent, "CENTRAL DESATIVADA");
