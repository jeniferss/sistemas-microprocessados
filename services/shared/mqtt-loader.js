/**
 * Loads MQTT.js from the CDN when the local copy is unavailable.
 *
 * This parser-inserted script keeps the fallback synchronous so that the
 * following application script runs only after MQTT.js has loaded or failed.
 */
if (typeof mqtt === "undefined") {
  document.write(
    '<script src="https://cdn.jsdelivr.net/npm/mqtt@5.10.1/dist/mqtt.min.js"><\/script>'
  );
}
