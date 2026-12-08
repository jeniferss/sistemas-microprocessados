const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");

const nodes = new Map();
function element(id) {
  if (!nodes.has(id)) nodes.set(id, { value: "", textContent: "", disabled: false, className: "" });
  return nodes.get(id);
}
const handlers = {};
const client = {
  connected: false,
  on(name, fn) {
    handlers[name] = fn;
  },
  end() {},
};
const context = {
  document: {
    getElementById: element,
    querySelectorAll: () => [],
    addEventListener() {},
    visibilityState: "visible",
  },
  navigator: {},
  window: {},
  location: { protocol: "file:" },
  performance: { now: () => 100 },
  mqtt: { connect: () => client },
  setInterval() {},
  setTimeout() {},
  clearTimeout() {},
};
vm.runInNewContext(fs.readFileSync("services/wall-station/wall-station.js", "utf8"), context);
element("host").value = "example.org";
element("port").value = "80";
element("proto").value = "ws";
element("user").value = "central";
element("password").value = "wrong";
element("prefix").value = "sm/g01/boia01";
element("path").value = "/mqtt";
context.connect();
handlers.error(
  Object.assign(new Error("Connection refused: Bad username or password"), { code: 4 })
);
handlers.close();
assert.match(element("connectionError").textContent, /usuário ou senha/i);
handlers.error(Object.assign(new Error("Not authorized"), { code: 5 }));
assert.match(element("connectionError").textContent, /não autorizada/i);
handlers.error(new Error("WebSocket error"));
assert.match(element("connectionError").textContent, /broker e a rede/i);
client.connected = true;
client.subscribe = (_topic, _options, callback) => callback(null, [{ qos: 0 }]);
handlers.connect();
assert.equal(element("connectionError").textContent, "");
