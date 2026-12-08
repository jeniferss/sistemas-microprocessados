const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");

let now = 1000;
const nodes = new Map();
function element(id) {
  if (!nodes.has(id)) {
    nodes.set(id, {
      value: "",
      textContent: "",
      dataset: {},
      classList: { toggle() {} },
      children: [],
      events: {},
      addEventListener(name, fn) {
        this.events[name] = fn;
      },
      append(...items) {
        this.children.push(...items);
      },
    });
  }
  return nodes.get(id);
}
const script = fs.readFileSync("services/monitoring-dashboard/monitoring-dashboard.js", "utf8");
const instrumented = script.replace(
  /\}\)\(\);\s*$/,
  'globalThis.test = { start() { phase = "connected"; subscribed = true; }, receive, heartbeatFresh, getHealth: () => last, getTelemetry: () => lastTelemetry, stop }; })();'
);
const context = {
  document: {
    getElementById: element,
    createElement: () => element(Symbol()),
    createTextNode: (text) => ({ textContent: text }),
  },
  Date: class extends Date {
    static now() {
      return now;
    }
  },
  location: { protocol: "http:" },
  setInterval() {},
};
vm.runInNewContext(instrumented, context);
const { test } = context;
const health = {
  boot_id: "boot",
  seq: 1,
  uptime_ms: 100,
  state: "DESARMADO",
  alarm: false,
  event_count: 0,
  gap_count: 0,
  sensor_ok: true,
  central_ok: false,
};
const send = (topic, value) =>
  test.receive("sm/g01/boia01/" + topic, JSON.stringify(value), { retain: false });
test.start();
send("heartbeat", health);
assert.equal(test.heartbeatFresh(), true);
send("telemetry", {
  ...health,
  seq: 2,
  a_rms_g: null,
  w_rms_dps: null,
  window_ready: false,
  threshold_a: 0.15,
  threshold_w: 30,
  central_age_ms: null,
  fault: "",
});
assert.equal(test.getTelemetry().threshold_a, 0.15);
now += 12000;
assert.equal(test.heartbeatFresh(), false, "Telemetry must not renew heartbeat freshness");
send("heartbeat", { ...health, seq: 3 });
assert.equal(test.heartbeatFresh(), false, "Frozen acquisition must not renew freshness");
send("heartbeat", { ...health, seq: 4, uptime_ms: 5100 });
assert.equal(test.heartbeatFresh(), true);
assert.equal(test.getTelemetry().threshold_a, 0.15, "Compact heartbeat must preserve telemetry");
test.stop("Erro", "bad");
assert.ok(test.getHealth(), "Falha inesperada mantém estado");
assert.ok(test.getTelemetry(), "Falha inesperada mantém telemetria");
element("disconnect").events.click();
assert.equal(test.getHealth(), null, "Desconexão manual limpa estado");
assert.equal(test.getTelemetry(), null, "Desconexão manual limpa telemetria");
assert.equal(element("raw").textContent, "Aguardando mensagens do ESP32...");
assert.equal(element("thresholdA").value, "");
assert.equal(element("thresholdW").value, "");
