"use strict";
/** Displays buoy telemetry and manages the monitoring MQTT connection. */
(() => {
  const BASE = "sm/g01/boia01",
    STALE = 12000,
    $ = (id) => document.getElementById(id);
  let client = null,
    phase = "idle",
    subscribed = false,
    last = null,
    lastAt = 0,
    lastTelemetry = null,
    lastTelemetryAt = 0,
    status = null,
    stateMsg = null,
    alarmMsg = null,
    thresholdA = null,
    thresholdW = null;
  const validNum = (n) => typeof n === "number" && Number.isFinite(n) && n >= 0;
  const uint = (n) => Number.isInteger(n) && n >= 0 && n <= 0xffffffff;
  const ahead = (a, b) => {
    const delta = (a - b) >>> 0;
    return delta > 0 && delta < 0x80000000;
  };
  const fmt = (n, d) =>
    validNum(n)
      ? n.toLocaleString("pt-BR", {
          minimumFractionDigits: d,
          maximumFractionDigits: d,
        })
      : "—";
  const time = (ms) => new Date(ms).toLocaleTimeString("pt-BR");
  const put = (id, val) => {
    $(id).textContent = val;
  };
  const duration = (ms) => {
    if (!validNum(ms)) return "—";
    const s = Math.floor(ms / 1000),
      h = Math.floor(s / 3600),
      m = Math.floor((s % 3600) / 60);
    return `${h}h ${String(m).padStart(2, "0")}m ${String(s % 60).padStart(2, "0")}s`;
  };
  /**
   * Adds a timestamped entry to the on-screen message list.
   *
   * @param {string} msg Message to display.
   * @param {boolean} [error=false] Whether to style the entry as an error.
   */
  function log(msg, error = false) {
    const line = document.createElement("div"),
      stamp = document.createElement("span");
    stamp.className = "time";
    stamp.textContent = time(Date.now()) + "  ";
    line.append(stamp, document.createTextNode(msg));
    if (error) line.className = "error";
    const el = $("log");
    const bottom = el.scrollHeight - el.scrollTop - el.clientHeight < 35;
    el.append(line);
    while (el.children.length > 100) el.firstChild.remove();
    if (bottom) el.scrollTop = el.scrollHeight;
  }
  /**
   * Updates the broker status badge.
   *
   * @param {string} text Badge text.
   * @param {string} [tone=""] Visual status tone.
   */
  function badge(text, tone = "") {
    put("brokerBadge", text);
    $("brokerBadge").className = "pill " + tone;
  }
  /** Updates connection and threshold controls for the current phase. */
  function controls() {
    const busy = phase !== "idle";
    for (const id of ["proto", "host", "port", "user", "password", "togglePassword"])
      $(id).disabled = busy;
    $("connect").disabled = busy || typeof mqtt === "undefined";
    $("disconnect").disabled = !busy;
    thresholdControls();
  }
  /** Checks whether a current heartbeat confirms the buoy is reachable. */
  function heartbeatFresh() {
    return (
      phase === "connected" &&
      subscribed &&
      status !== "offline" &&
      lastAt > 0 &&
      Date.now() - lastAt < STALE
    );
  }
  /** Enables threshold changes only while the connected buoy is disarmed. */
  function thresholdControls() {
    const state = stateMsg ?? last?.state,
      available = heartbeatFresh() && state === "DESARMADO";
    $("thresholdA").disabled = !available;
    $("thresholdW").disabled = !available;
    $("applyThresholds").disabled = !available;
    if (validNum(thresholdA) && document.activeElement !== $("thresholdA"))
      $("thresholdA").value = thresholdA;
    if (validNum(thresholdW) && document.activeElement !== $("thresholdW"))
      $("thresholdW").value = thresholdW;
    put(
      "thresholdStatus",
      available
        ? "Boia desarmada: os novos limiares podem ser aplicados."
        : state && state !== "DESARMADO"
          ? "A boia precisa estar DESARMADA para alterar os limiares."
          : "Conecte-se e deixe a boia desarmada para alterar os limiares."
    );
  }
  /**
   * Updates a monitoring metric and its visual status.
   *
   * @param {string} key Metric element prefix.
   * @param {string} value Displayed value.
   * @param {string} sub Supporting text.
   * @param {string} [tone="neutral"] Visual status tone.
   */
  function kpi(key, value, sub, tone = "neutral") {
    put(key, value);
    put(key + "Sub", sub);
    $(key + "Card").dataset.tone = tone;
  }
  /** @return {string} MQTT WebSocket URL from the connection form. */
  function endpoint() {
    let h = $("host").value.trim(),
      p = $("port").value;
    if (h.includes(":") && !h.startsWith("[")) h = "[" + h + "]";
    return `${$("proto").value}://${h}:${p}/mqtt`;
  }
  /** Populates the default broker connection fields. */
  function defaults() {
    $("host").value = "152.67.51.130";
    $("proto").value = "ws";
    $("port").value = "80";
  }
  /** Renders current telemetry, freshness and control availability. */
  function render() {
    const now = Date.now(),
      age = lastAt ? now - lastAt : Infinity;
    const live = heartbeatFresh();
    const qualifier = live
      ? "Heartbeat atual"
      : last
        ? "Último valor · não confirmado"
        : "Aguardando dados";
    $("main").classList.toggle("offline-data", !live);
    put(
      "freshness",
      lastAt
        ? `Último heartbeat: ${time(lastAt)} · ${Math.floor(age / 1000)} s atrás${live ? "" : " · dados não atuais"}`
        : "Aguardando heartbeat"
    );
    if (phase !== "connected" || !subscribed)
      kpi("device", "Não confirmado", "Sem assinatura ativa", "neutral");
    else if (status === "offline") kpi("device", "Offline", "Status informado pelo broker", "bad");
    else if (live) kpi("device", "Online", "Heartbeat recente", "good");
    else if (age >= STALE && lastAt)
      kpi("device", "Sem dados", "Heartbeat atrasado ≥ 12 s", "warn");
    else if (status === "online")
      kpi("device", "Aguardando", "Status online; sem heartbeat novo", "warn");
    else kpi("device", "—", "Aguardando status", "neutral");
    const st = stateMsg ?? last?.state ?? null,
      al = alarmMsg ?? last?.alarm ?? null;
    kpi(
      "state",
      st ?? "—",
      qualifier,
      st === "FALHA" || st === "ALARME"
        ? "bad"
        : live && st === "VIGIANDO"
          ? "good"
          : st
            ? "warn"
            : "neutral"
    );
    kpi(
      "alarm",
      al === true ? "ATIVO" : al === false ? "Inativo" : "—",
      al === true && !live ? "Último alarme conhecido" : qualifier,
      al === true ? "bad" : al === false && live ? "good" : "neutral"
    );
    kpi(
      "sensor",
      last?.sensor_ok === true ? "OK" : last?.sensor_ok === false ? "Falha" : "—",
      qualifier,
      last?.sensor_ok === false ? "bad" : live && last?.sensor_ok === true ? "good" : "neutral"
    );
    put("eventCount", fmt(last?.event_count, 0));
    put("gapCount", fmt(last?.gap_count, 0));
    put("uptime", duration(last?.uptime_ms));
    put("seq", fmt(last?.seq, 0));
    put(
      "central",
      last?.central_ok === true ? "Presente" : last?.central_ok === false ? "Ausente" : "—"
    );
    put(
      "centralAge",
      !lastTelemetry
        ? "—"
        : lastTelemetry.central_age_ms === null
          ? "Sem batimento"
          : validNum(lastTelemetry.central_age_ms)
            ? fmt(lastTelemetry.central_age_ms / 1000, 1) + " s"
            : "—"
    );
    put("boot", last?.boot_id ?? "—");
    put("fault", lastTelemetry ? lastTelemetry.fault || "Nenhuma reportada" : "—");
    put(
      "telemetryAge",
      lastTelemetryAt
        ? `Última telemetria de evento: ${time(lastTelemetryAt)} · ${Math.floor((now - lastTelemetryAt) / 1000)} s atrás`
        : "Aguardando telemetria de evento"
    );
    thresholdControls();
  }
  /**
   * Checks the fields required for monitoring telemetry.
   *
   * @param {*} d Parsed telemetry.
   * @return {boolean} Whether the telemetry is valid.
   */
  function validHeartbeat(d) {
    return (
      d &&
      typeof d === "object" &&
      !Array.isArray(d) &&
      typeof d.boot_id === "string" &&
      d.boot_id.length > 0 &&
      uint(d.seq) &&
      uint(d.uptime_ms) &&
      typeof d.state === "string" &&
      typeof d.alarm === "boolean" &&
      typeof d.sensor_ok === "boolean" &&
      typeof d.central_ok === "boolean" &&
      uint(d.event_count) &&
      uint(d.gap_count)
    );
  }
  function validTelemetry(d) {
    return (
      validHeartbeat(d) &&
      typeof d.window_ready === "boolean" &&
      ["a_rms_g", "w_rms_dps"].every((k) => d[k] === null || validNum(d[k])) &&
      validNum(d.threshold_a) &&
      validNum(d.threshold_w) &&
      (d.central_age_ms === null || uint(d.central_age_ms)) &&
      typeof d.fault === "string"
    );
  }
  /**
   * Applies supported MQTT messages to the monitoring state.
   *
   * @param {string} topic MQTT topic.
   * @param {Uint8Array} payload Message payload.
   * @param {Object} packet MQTT packet metadata.
   */
  function receive(topic, payload, packet) {
    if (!topic.startsWith(BASE + "/")) return;
    const suffix = topic.slice(BASE.length + 1),
      txt = payload.toString().trim();
    log("← " + suffix + "  " + txt + (packet?.retain ? "  [retida]" : ""));
    if (suffix === "heartbeat") {
      let d;
      try {
        d = JSON.parse(txt);
      } catch {
        log("Heartbeat JSON inválido.", true);
        return;
      }
      if (!validHeartbeat(d)) {
        log("Heartbeat fora do contrato esperado.", true);
        return;
      }
      if (packet?.retain) {
        log("Heartbeat retido ignorado para não indicar dados antigos como atuais.", true);
        return;
      }
      if (last && last.boot_id === d.boot_id) {
        if (!ahead(d.seq, last.seq) || !ahead(d.uptime_ms, last.uptime_ms)) return;
      } else if (last) {
        log("Novo boot detectado: histórico reiniciado.");
        lastTelemetry = null;
        lastTelemetryAt = 0;
        thresholdA = null;
        thresholdW = null;
        put("raw", "Aguardando telemetria de evento...");
      }
      last = d;
      lastAt = Date.now();
      stateMsg = d.state;
      alarmMsg = d.alarm;
    } else if (suffix === "telemetry") {
      if (packet?.retain) return;
      let d;
      try {
        d = JSON.parse(txt);
      } catch {
        log("Telemetria JSON inválida.", true);
        return;
      }
      if (!validTelemetry(d) || !last || d.boot_id !== last.boot_id) return;
      if (lastTelemetry && !ahead(d.seq, lastTelemetry.seq)) return;
      lastTelemetry = d;
      lastTelemetryAt = Date.now();
      thresholdA = d.threshold_a;
      thresholdW = d.threshold_w;
      put("raw", JSON.stringify(d, null, 2));
    } else if (suffix === "status" && ["online", "offline"].includes(txt)) {
      status = txt;
    } else if (
      suffix === "state" &&
      [
        "CALIBRANDO",
        "DESARMADO",
        "ESTABILIZANDO",
        "VIGIANDO",
        "SUSPEITA",
        "ALARME",
        "FALHA",
      ].includes(txt)
    ) {
      stateMsg = txt;
    } else if (suffix === "alarm" && ["0", "1"].includes(txt)) {
      alarmMsg = txt === "1";
    }
    render();
  }
  /**
   * Closes the client and updates connection status.
   *
   * @param {string} message Badge text.
   * @param {string} [tone=""] Visual status tone.
   */
  function stop(message, tone = "") {
    const old = client;
    client = null;
    phase = "idle";
    subscribed = false;
    status = null;
    lastAt = 0;
    if (old)
      try {
        old.end(true);
      } catch {}
    badge(message, tone);
    controls();
    render();
  }
  $("connectionForm").addEventListener("submit", (e) => {
    e.preventDefault();
    if (phase !== "idle" || typeof mqtt === "undefined") return;
    const host = $("host").value.trim(),
      username = $("user").value.trim(),
      password = $("password").value;
    if (!host || !username || !password) {
      put("connectionError", "Preencha os campos de conexão corretamente.");
      return;
    }
    if (/[\s/?#@]/.test(host)) {
      log("Informe somente o IP ou domínio, sem protocolo ou caminho.", true);
      put("connectionError", "Informe somente o IP ou domínio, sem protocolo ou caminho.");
      badge("IP ou domínio inválido", "bad");
      return;
    }
    if (location.protocol === "https:" && $("proto").value === "ws") {
      log("Uma página HTTPS exige WSS.", true);
      put("connectionError", "Esta página exige conexão WSS.");
      badge("Use WSS", "bad");
      return;
    }
    put("connectionError", "");
    lastAt = 0;
    status = null;
    phase = "connecting";
    badge("Conectando…", "warn");
    controls();
    render();
    const url = endpoint();
    log("Conectando como " + username);
    let c;
    try {
      c = mqtt.connect(url, {
        username,
        password,
        clientId: "painel-" + Math.random().toString(16).slice(2, 14),
        clean: true,
        keepalive: 30,
        connectTimeout: 10000,
        reconnectPeriod: 0,
      });
    } catch (err) {
      log("Falha: " + err.message, true);
      put("connectionError", "Não foi possível iniciar a conexão MQTT.");
      stop("Erro", "bad");
      return;
    }
    client = c;
    c.on("connect", () => {
      if (client !== c) return;
      put("connectionError", "");
      phase = "connected";
      badge("Autenticado; assinando…", "warn");
      log("Autenticado no broker.");
      c.subscribe(BASE + "/#", { qos: 0 }, (err, granted) => {
        if (client !== c) return;
        if (err || !granted?.length || granted.some((g) => g.qos >= 128)) {
          log("Assinatura recusada. Verifique a ACL do usuário informado.", true);
          put("connectionError", "Assinatura MQTT recusada. Verifique as permissões.");
          stop("Assinatura recusada", "bad");
          return;
        }
        subscribed = true;
        badge("Broker conectado", "good");
        log("Assinatura ativa: " + BASE + "/#");
        render();
      });
    });
    c.on("message", (topic, payload, packet) => {
      if (client === c) receive(topic, payload, packet);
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
      log("Erro MQTT: " + err.message, true);
      stop("Erro na conexão", "bad");
    });
    c.on("close", () => {
      if (client !== c) return;
      log("Conexão encerrada. Clique em Conectar para tentar novamente.", true);
      stop("Conexão encerrada", "warn");
    });
  });
  $("thresholdForm").addEventListener("submit", (e) => {
    e.preventDefault();
    const a = Number($("thresholdA").value),
      w = Number($("thresholdW").value),
      state = stateMsg ?? last?.state;
    if (!Number.isFinite(a) || a < 0.03 || a > 1 || !Number.isFinite(w) || w < 5 || w > 300) {
      put("thresholdStatus", "Informe valores dentro dos limites permitidos.");
      return;
    }
    if (!heartbeatFresh() || state !== "DESARMADO" || !client?.connected) {
      put("thresholdStatus", "A boia precisa estar conectada e DESARMADA.");
      return;
    }
    const c = client;
    let pending = 2,
      failed = false;
    put("thresholdStatus", "Enviando novos limiares…");
    for (const [suffix, value] of [
      ["set/threshold_a", a.toFixed(4)],
      ["set/threshold_w", w.toFixed(2)],
    ]) {
      c.publish(BASE + "/" + suffix, value, { qos: 0, retain: false }, (err) => {
        if (client !== c) return;
        if (err) failed = true;
        pending -= 1;
        if (pending === 0)
          put(
            "thresholdStatus",
            failed
              ? "Falha ao enviar os limiares."
              : "Limiares enviados; aguardando confirmação da boia."
          );
      });
    }
  });
  $("togglePassword").addEventListener("click", () => {
    const p = $("password"),
      b = $("togglePassword"),
      show = p.type === "password";
    p.type = show ? "text" : "password";
    b.textContent = show ? "Ocultar" : "Mostrar";
    b.setAttribute("aria-label", show ? "Ocultar senha" : "Mostrar senha");
    b.setAttribute("aria-pressed", String(show));
    b.title = show ? "Ocultar senha" : "Mostrar senha";
  });
  $("disconnect").addEventListener("click", () => {
    log("Desconectado pelo usuário.");
    last = null;
    lastTelemetry = null;
    lastTelemetryAt = 0;
    stateMsg = null;
    alarmMsg = null;
    thresholdA = null;
    thresholdW = null;
    $("thresholdA").value = "";
    $("thresholdW").value = "";
    put("raw", "Aguardando mensagens do ESP32...");
    stop("Desconectado");
    put("connectionError", "");
  });
  $("clearLog").addEventListener("click", () => $("log").replaceChildren());
  $("proto").addEventListener("change", () => {
    $("port").value =
      $("proto").value === "wss"
        ? "443"
        : ["localhost", "127.0.0.1"].includes($("host").value.trim())
          ? "9001"
          : "80";
  });
  defaults();
  controls();
  render();
  setInterval(render, 1000);
  if (typeof mqtt === "undefined") {
    badge("MQTT.js indisponível", "bad");
    put("connectionError", "Não foi possível carregar a biblioteca MQTT.");
    log(
      "Não foi possível carregar mqtt.min.js. Coloque a biblioteca ao lado do HTML ou verifique o acesso ao CDN.",
      true
    );
  } else log("Pronto para conectar. Informe as credenciais MQTT.");
})();
