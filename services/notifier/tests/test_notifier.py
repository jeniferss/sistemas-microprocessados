import threading
import unittest

from notifier import Alarm


class AlarmTests(unittest.TestCase):
    def test_transitions(self):
        alarm = Alarm()
        for payload in (b"0", b"true", b""):
            alarm.update(payload)
        self.assertFalse(alarm.active)
        alarm.update(b"1")
        alarm.update(b"1")
        self.assertEqual(alarm.generation, 1)
        alarm.update(b"0")
        alarm.update(b"1")
        self.assertEqual(alarm.generation, 2)

    def test_delivery_and_deduplication(self):
        alarm = Alarm()
        delivered = threading.Event()
        calls = []

        def send():
            calls.append(True)
            delivered.set()

        worker = threading.Thread(target=alarm.deliver, args=(send,))
        worker.start()
        try:
            alarm.update(b"1")
            self.assertTrue(delivered.wait(2))
            alarm.update(b"1")
        finally:
            alarm.stop()
            worker.join(2)
        self.assertFalse(worker.is_alive())
        self.assertEqual(len(calls), 1)


if __name__ == "__main__":
    unittest.main()
