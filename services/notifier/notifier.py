"""Forward alarms from a single MQTT-over-WebSocket topic to Telegram.

Read connection settings from environment variables in ``main``. Use ``Alarm``
to deduplicate active alarms in memory and retry delivery in a worker thread.
"""

import json
import logging
import os
import ssl
import threading
from urllib.error import HTTPError, URLError
from urllib.parse import urlsplit
from urllib.request import Request, urlopen

import paho.mqtt.client as mqtt

LOG = logging.getLogger("notifier")


def send_telegram(token, chat_id, text):
    """Send a message and wait for confirmation from the Telegram Bot API.

    Args:
        token (str): Telegram bot authentication token.
        chat_id (str): Destination user or group chat ID.
        text (str): Message text to send.

    Returns:
        None: The API accepted the message, not necessarily read by its recipient.

    Raises:
        HTTPError: The API returns an HTTP error.
        URLError: The request fails to reach the API.
        OSError: A connection or socket timeout occurs.
        ValueError: The response is invalid JSON or the API rejects the message.
    """
    request = Request(
        f"https://api.telegram.org/bot{token}/sendMessage",
        data=json.dumps({"chat_id": chat_id, "text": text}).encode(),
        headers={"Content-Type": "application/json"},
        method="POST",
    )
    with urlopen(request, timeout=15) as response:
        if not json.load(response).get("ok"):
            raise ValueError("Telegram recusou a mensagem")


class Alarm:
    """Track alarm transitions and coordinate delivery across threads.

    State is stored only in memory. Repeated active payloads do not create a
    new alarm; a cleared alarm followed by an active payload does.

    Attributes:
        condition (threading.Condition): Synchronize updates and delivery.
        active (bool): Whether the latest valid payload indicates an alarm.
        generation (int): Number of inactive-to-active transitions observed.
        sent (int): Last successfully delivered generation, initially -1.
        stopped (bool): Whether the delivery worker should exit.
    """

    def __init__(self):
        """Initialize an inactive alarm with no delivery history."""
        self.condition = threading.Condition()
        self.active = False
        self.generation = 0
        self.sent = -1
        self.stopped = False

    def update(self, payload):
        """Update the alarm state and wake the delivery worker.

        Args:
            payload (bytes): MQTT payload; b"1" activates and b"0" clears.
                Other values are logged and ignored.
        """
        if payload not in (b"0", b"1"):
            LOG.warning("Payload de alarme inválido ignorado")
            return
        with self.condition:
            active = payload == b"1"
            if active and not self.active:
                self.generation += 1
            self.active = active
            self.condition.notify_all()

    def stop(self):
        """Request worker shutdown without interrupting an in-flight send."""
        with self.condition:
            self.stopped = True
            self.condition.notify_all()

    def deliver(self, send):
        """Deliver each active generation until stopped or successfully sent.

        Run this blocking method in a worker thread. Retry network and response
        errors after 10 seconds while the same alarm remains active. Release
        the condition lock during sending so MQTT updates can proceed.

        Args:
            send (Callable[[], None]): Send one notification, raising an
                HTTPError, URLError, OSError, TimeoutError, or ValueError
                when delivery fails.
        """
        with self.condition:
            while not self.stopped:
                self.condition.wait_for(
                    lambda: (
                        self.stopped or (self.active and self.sent != self.generation)
                    )
                )
                if self.stopped:
                    return
                generation = self.generation
                self.condition.release()
                try:
                    send()
                except (HTTPError, URLError, TimeoutError, OSError, ValueError):
                    # HTTP exceptions may include the URL containing the token.
                    LOG.warning("Falha no Telegram; nova tentativa em 10 segundos")
                    success = False
                else:
                    LOG.info("Telegram confirmou o envio")
                    success = True
                finally:
                    self.condition.acquire()
                if success:
                    self.sent = generation
                else:
                    self.condition.wait_for(
                        lambda: (
                            self.stopped
                            or self.generation != generation
                            or not self.active
                        ),
                        timeout=10,
                    )


def main():
    """Load environment settings and run MQTT reception and Telegram delivery.

    Require MQTT_WS_URL, TELEGRAM_BOT_TOKEN, and TELEGRAM_CHAT_ID. Optionally
    read MQTT_TOPIC, MQTT_USERNAME, and MQTT_PASSWORD. Stop the worker and
    disconnect the client when interrupted from the keyboard.

    Raises:
        SystemExit: Required settings are missing or configuration is invalid.
    """
    logging.basicConfig(
        level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s"
    )
    try:
        url = urlsplit(os.environ["MQTT_WS_URL"])
        token = os.environ["TELEGRAM_BOT_TOKEN"]
        chat_id = os.environ["TELEGRAM_CHAT_ID"]
        topic = os.environ.get("MQTT_TOPIC", "sm/g01/boia01/alarm")
        if (
            url.scheme not in ("ws", "wss")
            or not url.hostname
            or url.username is not None
            or url.fragment
            or not topic
            or any(char in topic for char in "#+\0")
            or not token
            or not chat_id
        ):
            raise ValueError
        port = url.port or (443 if url.scheme == "wss" else 80)
    except (KeyError, ValueError):
        raise SystemExit("Configuração inválida: confira as variáveis de .env.example.")

    alarm = Alarm()
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, transport="websockets")
    client.ws_set_options(
        path=(url.path or "/mqtt") + (f"?{url.query}" if url.query else "")
    )
    if url.scheme == "wss":
        client.tls_set_context(ssl.create_default_context())
    if os.environ.get("MQTT_USERNAME"):
        client.username_pw_set(
            os.environ["MQTT_USERNAME"], os.environ.get("MQTT_PASSWORD")
        )
    client.reconnect_delay_set(min_delay=1, max_delay=60)

    def on_connect(client, userdata, flags, reason_code, properties):
        """Subscribe to the configured topic after a successful MQTT connection."""
        if reason_code.is_failure:
            LOG.error("Conexão MQTT recusada: %s", reason_code)
            return
        client.subscribe(topic, qos=1)
        LOG.info("Conectado; assinatura solicitada em %s", topic)

    def on_subscribe(client, userdata, mid, reason_codes, properties):
        """Log subscription failures reported by the broker."""
        if any(code.is_failure for code in reason_codes):
            LOG.error("Broker recusou a assinatura; confira as permissões")

    def on_message(client, userdata, message):
        """Update the alarm only for messages on the configured topic."""
        if message.topic == topic:
            alarm.update(message.payload)

    client.on_connect = on_connect
    client.on_subscribe = on_subscribe
    client.on_message = on_message
    worker = threading.Thread(
        target=alarm.deliver,
        args=(
            lambda: send_telegram(
                token,
                chat_id,
                "🚨 Alerta de segurança\n\n"
                "O sistema detectou um possível risco na área monitorada.\n"
                "Por favor, verifique o local imediatamente.",
            ),
        ),
        daemon=True,
    )
    worker.start()
    client.connect_async(url.hostname, port, keepalive=60)
    try:
        client.loop_forever(retry_first_connection=True)
    except KeyboardInterrupt:
        pass
    finally:
        alarm.stop()
        client.disconnect()
        worker.join(timeout=20)


if __name__ == "__main__":
    main()
