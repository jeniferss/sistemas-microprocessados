const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");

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
const handlers = {};
const client = {
  on(name, fn) {
    handlers[name] = fn;
  },
  end() {},
};
const context = {
  document: {
    getElementById: element,
    createElement: () => element(Symbol()),
    createTextNode: (text) => ({ textContent: text }),
  },
  location: { protocol: "file:" },
  mqtt: { connect: () => client },
  setInterval() {},
};
vm.runInNewContext(
  fs.readFileSync("services/monitoring-dashboard/monitoring-dashboard.js", "utf8"),
  context
);
element("user").value = "painel";
element("password").value = "wrong";
element("connectionForm").events.submit({ preventDefault() {} });
handlers.error(Object.assign(new Error("Bad username or password"), { code: 4 }));
handlers.close();
assert.match(element("connectionError").textContent, /usuário ou senha/i);
element("connectionForm").events.submit({ preventDefault() {} });
handlers.error(Object.assign(new Error("Not authorized"), { code: 5 }));
assert.match(element("connectionError").textContent, /não autorizada/i);
element("connectionForm").events.submit({ preventDefault() {} });
handlers.error(new Error("WebSocket error"));
assert.match(element("connectionError").textContent, /broker e a rede/i);
element("connectionForm").events.submit({ preventDefault() {} });
client.subscribe = (_topic, _options, callback) => callback(null, [{ qos: 0 }]);
handlers.connect();
assert.equal(element("connectionError").textContent, "");
