"use strict";
/** Controls the wall station's MQTT connection, alarm, audio and heartbeat. */
const $ = (id) => document.getElementById(id),
  put = (id, t) => ($(id).textContent = t);
const STALE = 12000,
  LOST = 15000,
  HB = 2000,
  states = [
    "CALIBRANDO",
    "DESARMADO",
    "ESTABILIZANDO",
    "VIGIANDO",
    "SUSPEITA",
    "ALARME",
    "FALHA",
  ];
let client = null,
  base = "",
  phase = "idle",
  subscribed = false,
  activated = false,
  status = null,
  last = null,
  progressAt = 0,
  progressCount = 0,
  startedAt = 0,
  knownAlarm = false,
  seenAlarm = false,
  ackPending = null,
  ackTimer = 0,
  lastHb = 0,
  lastHbSent = 0,
  audioCtx = null,
  osc = null,
  gain = null,
  soundMode = "",
  lastTone = 0,
  toneHigh = false,
  wakeLock = null;
const clock = () => performance.now();
/**
 * Checks whether a value is an unsigned 32-bit integer.
 *
 * @param {*} v Value to check.
 * @return {boolean} Whether the value is a valid unsigned integer.
 */
function uint(v) {
  return Number.isInteger(v) && v >= 0 && v <= 0xffffffff;
}
/**
 * Compares wrapping unsigned 32-bit counters.
 *
 * @param {number} a Candidate counter.
 * @param {number} b Previous counter.
 * @return {boolean} Whether the candidate is ahead.
 */
function ahead(a, b) {
  const d = (a - b) >>> 0;
  return d > 0 && d < 0x80000000;
}
/**
 * Checks the fields required for trustworthy telemetry.
 *
 * @param {*} d Parsed telemetry.
 * @return {boolean} Whether the telemetry is valid.
 */
function valid(d) {
  return (
    d &&
    typeof d.boot_id === "string" &&
    d.boot_id.length > 0 &&
    uint(d.seq) &&
    uint(d.uptime_ms) &&
    states.includes(d.state) &&
    typeof d.alarm === "boolean" &&
    typeof d.sensor_ok === "boolean" &&
    typeof d.central_ok === "boolean" &&
    uint(d.event_count) &&
    uint(d.gap_count)
  );
}
/** @return {number} Milliseconds since the last confirmed progress. */
function age() {
  return progressAt ? clock() - progressAt : Infinity;
}
/** @return {boolean} Whether fresh telemetry and a subscription are available. */
function ready() {
  return (
    phase === "connected" &&
    subscribed &&
    progressCount >= 2 &&
    status !== "offline" &&
    age() < STALE
  );
}
/** @return {boolean} Whether the audio context is running. */
function audioReady() {
  return audioCtx?.state === "running";
}
/** @return {boolean} Whether the station can send a healthy heartbeat. */
function hbReady() {
  return ready() && audioReady() && document.visibilityState === "visible";
}
/** @return {string} MQTT WebSocket URL from the connection form. */
function endpoint() {
  let h = $("host").value.trim();
  if (h.includes(":") && !h.startsWith("[")) h = "[" + h + "]";
  return `${$("proto").value}://${h}:${$("port").value}${$("path").value.trim()}`;
}
/** Resets freshness tracking without clearing the last known alarm. */
function resetFresh() {
  progressAt = 0;
  progressCount = 0;
  lastHbSent = 0;
  status = null;
  startedAt = clock();
}
/**
 * Updates the connection phase and associated controls.
 *
 * @param {string} p New connection phase.
 */
function setPhase(p) {
  phase = p;
  const active = p !== "idle";
  for (const id of ["proto", "host", "port", "user", "password", "prefix", "path"])
    $(id).disabled = active;
  $("activate").disabled = active;
  $("disconnect").disabled = !active;
  render();
}
/** Attempts to unlock audio in response to a user gesture. */
async function unlock() {
  try {
    if (!audioCtx) {
      const AC = window.AudioContext || window.webkitAudioContext;
      if (!AC) throw Error("Web Audio não suportado");
      audioCtx = new AC();
      audioCtx.onstatechange = () => {
        if (!audioReady()) stopSound();
        render();
      };
    }
    await audioCtx.resume();
  } catch {}
  render();
}
/** Requests a screen wake lock while the station is active and visible. */
async function keepAwake() {
  if (!activated || document.visibilityState !== "visible" || !navigator.wakeLock || wakeLock)
    return;
  try {
    wakeLock = await navigator.wakeLock.request("screen");
    wakeLock.addEventListener("release", () => {
      wakeLock = null;
    });
  } catch {}
}
/** Stops any active sound and vibration. */
function stopSound() {
  if (osc) {
    try {
      osc.stop();
    } catch {}
    try {
      osc.disconnect();
      gain.disconnect();
    } catch {}
    osc = null;
    gain = null;
  }
  soundMode = "";
  if (navigator.vibrate) navigator.vibrate(0);
}
/**
 * Plays a short tone when audio is available.
 *
 * @param {number} freq     Frequency in hertz.
 * @param {number} duration Duration in seconds.
 */
function tone(freq, duration) {
  if (!audioReady()) return;
  const o = audioCtx.createOscillator(),
    g = audioCtx.createGain(),
    t = audioCtx.currentTime;
  o.frequency.value = freq;
  o.type = "sine";
  g.gain.setValueAtTime(0.0001, t);
  g.gain.exponentialRampToValueAtTime(0.22, t + 0.025);
  g.gain.setValueAtTime(0.22, t + duration - 0.04);
  g.gain.exponentialRampToValueAtTime(0.0001, t + duration);
  o.connect(g).connect(audioCtx.destination);
  o.start(t);
  o.stop(t + duration + 0.02);
  o.onended = () => {
    o.disconnect();
    g.disconnect();
  };
}
/** @return {boolean} Whether the station has a communication or sensor fault. */
function technical() {
  return (
    activated &&
    (phase !== "connected" ||
      !subscribed ||
      status === "offline" ||
      (progressAt ? age() >= LOST : clock() - startedAt >= LOST) ||
      (last && (last.state === "FALHA" || !last.sensor_ok)))
  );
}
/** Selects and schedules the alarm or technical fault sound. */
function sound() {
  const now = clock();
  const mode = knownAlarm ? "alarm" : technical() ? "fault" : "";
  if (!audioReady() || !mode) {
    if (soundMode) stopSound();
    return;
  }
  if (mode !== soundMode) {
    stopSound();
    soundMode = mode;
    lastTone = -Infinity;
    toneHigh = false;
  }
  if (mode === "alarm") {
    if (now - lastTone >= 400) {
      lastTone = now;
      toneHigh = !toneHigh;
      tone(toneHigh ? 880 : 1320, 0.36);
      if (navigator.vibrate) navigator.vibrate(300);
    }
  } else if (now - lastTone >= 3000) {
    lastTone = now;
    tone(660, 0.2);
    if (navigator.vibrate) navigator.vibrate(150);
  }
}
/** Updates the station display and command availability. */
function render() {
  const now = clock(),
    a = age(),
    live = ready(),
    lost =
      activated &&
      (phase !== "connected" ||
        !subscribed ||
        status === "offline" ||
        (progressAt ? a >= LOST : now - startedAt >= LOST));
  let title = "AGUARDANDO",
    kind = "";
  if (knownAlarm) {
    title = "ALARME";
    kind = "alarm";
  } else if (lost) {
    title = "SEM COMUNICAÇÃO";
    kind = "warn";
  } else if (activated && last && (last.state === "FALHA" || !last.sensor_ok)) {
    title = "FALHA DO SENSOR";
    kind = "warn";
  } else if (activated && last && live) {
    title = last.state;
    kind = live ? (last.state === "VIGIANDO" ? "good" : "normal") : "";
  }
  $("hero").className = "hero " + kind;
  put(
    "heroLabel",
    live
      ? "TELEMETRIA ATUAL"
      : activated && progressCount < 2 && !lost
        ? "AGUARDANDO CONFIRMAÇÃO"
        : activated
          ? "CENTRAL ATIVADA"
          : "CENTRAL DESATIVADA"
  );
  put("heroTitle", title);
  for (const b of document.querySelectorAll("[data-cmd]")) {
    const state = last?.state;
    const permitted =
      b.dataset.cmd === "ARM"
        ? state === "DESARMADO" && last.sensor_ok && !knownAlarm
        : b.dataset.cmd === "DISARM"
          ? !knownAlarm && state === "VIGIANDO"
          : b.dataset.cmd === "ACK"
            ? knownAlarm
            : b.dataset.cmd === "TEST" && state === "DESARMADO" && !knownAlarm;
    b.disabled = !live || !!ackPending || !permitted;
  }
}
/**
 * Processes MQTT messages and advances freshness and alarm state.
 *
 * @param {string} topic   MQTT topic.
 * @param {Uint8Array} payload Message payload.
 * @param {Object} packet MQTT packet metadata.
 */
function receive(topic, payload, packet) {
  if (!topic.startsWith(base + "/")) return;
  const suffix = topic.slice(base.length + 1),
    s = payload.toString();
  if (suffix === "alarm") {
    if (s === "1") {
      knownAlarm = true;
      seenAlarm = true;
    }
    return;
  }
  if (suffix === "status") {
    if (s === "offline") {
      resetFresh();
      status = "offline";
    } else if (s === "online") status = "online";
    return;
  }
  if (suffix === "ack") {
    if (packet?.retain) return;
    if (ackPending && s.endsWith(":" + ackPending)) {
      ackPending = null;
      clearTimeout(ackTimer);
    }
    return;
  }
  if (suffix !== "heartbeat" || packet?.retain) return;
  let d;
  try {
    d = JSON.parse(s);
  } catch {
    return;
  }
  if (!valid(d)) return;
  let progress = false;
  if (!last || last.boot_id !== d.boot_id) {
    progressCount = 0;
    progress = true;
  } else {
    if (!ahead(d.seq, last.seq)) return;
    if (d.uptime_ms !== last.uptime_ms && !ahead(d.uptime_ms, last.uptime_ms)) return;
    progress = ahead(d.uptime_ms, last.uptime_ms);
  }
  // Pacotes com sequência nova e uptime congelado não comprovam atualidade.
  if (!progress) return;
  last = d;
  progressAt = clock();
  progressCount = Math.min(2, progressCount + 1);
  if (d.alarm) {
    knownAlarm = true;
    seenAlarm = true;
  } else if (seenAlarm) {
    knownAlarm = false;
    seenAlarm = false;
  } else knownAlarm = false;
}
/** Clears the pending command and its timeout. */
function clearPending() {
  clearTimeout(ackTimer);
  ackPending = null;
}
/**
 * Closes the connection, clearing local state only on manual disconnection.
 *
 * @param {boolean} [manual=false] Whether the user requested disconnection.
 */
function stop(manual = false) {
  const c = client;
  client = null;
  subscribed = false;
  if (manual) {
    activated = false;
    last = null;
    knownAlarm = false;
    seenAlarm = false;
    lastHb = 0;
    stopSound();
  }
  clearPending();
  resetFresh();
  if (c) c.end(true);
  setPhase("idle");
}
/** Validates the connection form and connects to the MQTT broker. */
function connect() {
  if (client) return;
  const host = $("host").value.trim(),
    port = Number($("port").value),
    user = $("user").value.trim(),
    password = $("password").value,
    prefix = $("prefix").value.trim(),
    path = $("path").value.trim();
  if (
    !host ||
    /[\s/?#@]/.test(host) ||
    !Number.isInteger(port) ||
    port < 1 ||
    port > 65535 ||
    !user ||
    !password ||
    !prefix ||
    /[+#\s\x00]/.test(prefix) ||
    prefix.endsWith("/") ||
    !path.startsWith("/")
  ) {
    put("connectionError", "Preencha os campos de conexão corretamente.");
    return;
  }
  if (location.protocol === "https:" && $("proto").value !== "wss") {
    put("connectionError", "Esta página exige conexão WSS.");
    return;
  }
  if (typeof mqtt === "undefined") {
    put("connectionError", "Não foi possível carregar a biblioteca MQTT.");
    return;
  }
  if (base && base !== prefix) {
    last = null;
    knownAlarm = false;
    seenAlarm = false;
  }
  base = prefix;
  put("connectionError", "");
  activated = true;
  resetFresh();
  setPhase("connecting");
  let c;
  try {
    c = mqtt.connect(endpoint(), {
      username: user,
      password,
      clientId: "central-" + Math.random().toString(16).slice(2, 14),
      clean: true,
      keepalive: 30,
      connectTimeout: 10000,
      reconnectPeriod: 3000,
      queueQoSZero: false,
      resubscribe: false,
    });
  } catch {
    put("connectionError", "Não foi possível iniciar a conexão MQTT.");
    stop();
    return;
  }
  client = c;
  c.on("connect", () => {
    if (client !== c) return;
    put("connectionError", "");
    resetFresh();
    subscribed = false;
    setPhase("connected");
    c.subscribe(base + "/#", { qos: 0 }, (err, granted) => {
      if (client !== c || !c.connected) return;
      if (err || !granted?.length || granted.some((g) => g.qos >= 128)) {
        put("connectionError", "Assinatura MQTT recusada. Verifique as permissões.");
        stop();
        return;
      }
      subscribed = true;
    });
  });
  c.on("message", (t, p, k) => {
    if (client === c) receive(t, p, k);
  });
  c.on("error", (err) => {
    if (client !== c) return;
    const code = Number(err?.code);
    put(
      "connectionError",
      code === 4 || code === 134
        ? "Conexão recusada: usuário ou senha MQTT incorretos."
        : code === 5 || code === 135
          ? "Conexão MQTT não autorizada. Verifique as permissões."
          : "Erro de conexão MQTT. Verifique o broker e a rede."
    );
  });
  c.on("close", () => {
    if (client !== c) return;
    subscribed = false;
    clearPending();
    resetFresh();
    setPhase("connecting");
  });
}
/**
 * Sends a command and waits briefly for its acknowledgement.
 *
 * @param {string} cmd Command to send.
 */
function send(cmd) {
  if (!ready() || !client?.connected || ackPending) return;
  ackPending = cmd;
  client.publish(base + "/cmd", cmd, { qos: 0, retain: false }, (err) => {
    if (err) {
      clearPending();
    }
  });
  ackTimer = setTimeout(() => {
    if (ackPending === cmd) {
      clearPending();
    }
  }, 5000);
  render();
}
/** Sends the station heartbeat when healthy and refreshes sound and display. */
function tick() {
  const now = clock();
  if (hbReady() && client?.connected && now - lastHb >= HB) {
    lastHb = now;
    const c = client;
    c.publish(
      base + "/central/hb",
      JSON.stringify({ t: Date.now(), audio: true }),
      { qos: 0, retain: false },
      (err) => {
        if (!err && client === c && hbReady()) lastHbSent = clock();
      }
    );
  }
  sound();
  render();
}
$("activate").onclick = () => {
  unlock();
  connect();
  keepAwake();
};
$("disconnect").onclick = () => {
  stop(true);
  put("connectionError", "");
};
$("audio").onclick = unlock;
for (const b of document.querySelectorAll("[data-cmd]"))
  b.onclick = () => send(b.dataset.cmd);
$("proto").onchange = () => {
  $("port").value =
    $("proto").value === "wss"
      ? "443"
      : ["localhost", "127.0.0.1"].includes($("host").value)
        ? "9001"
        : "80";
};
document.addEventListener("visibilitychange", () => {
  if (document.visibilityState === "visible") {
    keepAwake();
    render();
  } else {
    lastHbSent = 0;
    if (wakeLock) wakeLock.release().catch(() => {});
  }
});
document.addEventListener("pointerdown", () => {
  if (activated && audioCtx && !audioReady()) unlock();
});
const http = ["http:", "https:"].includes(location.protocol);
$("host").value = "152.67.51.130";
$("proto").value = "ws";
$("port").value = "80";
setInterval(tick, 100);
render();
