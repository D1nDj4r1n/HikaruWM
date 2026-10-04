"""Exercise the installed CLI contract against a local stream peer, without Wayland."""

import pathlib
import socket
import subprocess
import sys
import tempfile
import threading
import time
import unittest


BINARY = str(pathlib.Path(sys.argv.pop(1)).resolve())


class ControlClientTests(unittest.TestCase):
    def exchange(self, fragments, *, hold_open=False, redact=False):
        errors = []
        requests = []
        done = threading.Event()
        with tempfile.TemporaryDirectory(prefix="hikaru-ctl-") as directory:
            path = str(pathlib.Path(directory) / "control.sock")
            with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as server:
                server.bind(path)
                server.listen(1)
                server.settimeout(3)

                def respond():
                    try:
                        connection, _ = server.accept()
                        with connection:
                            connection.settimeout(3)
                            request = bytearray()
                            while data := connection.recv(256):
                                request.extend(data)
                            requests.append(bytes(request))
                            for fragment in fragments:
                                connection.sendall(fragment)
                                # Force small writes separated in time; stream
                                # framing must not depend on their boundaries.
                                if len(fragments) > 1:
                                    time.sleep(0.05)
                            if hold_open:
                                done.wait(5)
                    except Exception as error:
                        errors.append(error)

                thread = threading.Thread(target=respond)
                thread.start()
                try:
                    result = subprocess.run(
                        [BINARY, "--socket", path, *(["--redact"] if redact else []), "state"],
                        capture_output=True, timeout=5, check=False,
                    )
                finally:
                    done.set()
                    thread.join(timeout=4)
                self.assertFalse(thread.is_alive())
                self.assertEqual(errors, [])
                self.assertEqual(requests, [b"redacted state" if redact else b"state"])
                return result

    def test_fragmented_error(self):
        result = self.exchange([b"E", b"R", b"R rejected\n"])
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout, b"ERR rejected\n")

    def test_complete_error(self):
        self.assertEqual(self.exchange([b"ERR rejected\n"]).returncode, 1)

    def test_empty_reply_is_failure(self):
        self.assertEqual(self.exchange([]).returncode, 1)

    def test_truncated_reply_is_failure(self):
        self.assertEqual(self.exchange([b"name=Hikaru\nO"]).returncode, 1)

    def test_fragmented_success(self):
        result = self.exchange([b"name=Hikaru\n", b"O", b"K\n"])
        self.assertEqual(result.returncode, 0)
        self.assertEqual(result.stdout, b"name=Hikaru\nOK\n")

    def test_action_success(self):
        self.assertEqual(self.exchange([b"OK reload-applied\n"]).returncode, 0)

    def test_long_success(self):
        payload = b"view id=1\n" * 1000 + b"OK\n"
        result = self.exchange([payload])
        self.assertEqual(result.returncode, 0)
        self.assertEqual(result.stdout, payload)

    def test_incomplete_or_unsafe_frames_are_not_printed(self):
        for payload in (b"view id=1\n", b"OKAY\n", b"OK\nextra\n", b"OK\nOK\n",
                        b"name=\0secret\nOK\n", b"title=\x1b[2J\nOK\n",
                        b"name=\x9b\nOK\n", b"ERR bad\nextra\n"):
            with self.subTest(payload=payload):
                result = self.exchange([payload])
                self.assertEqual(result.returncode, 1)
                self.assertEqual(result.stdout, b"")

    def test_silent_server_has_absolute_deadline(self):
        started = time.monotonic()
        result = self.exchange([], hold_open=True)
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout, b"")
        self.assertLess(time.monotonic() - started, 4.5)

    def test_eof_is_required_after_ok(self):
        result = self.exchange([b"OK\n"], hold_open=True)
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout, b"")

    def test_redaction_request(self):
        result = self.exchange([b"OK\n"], redact=True)
        self.assertEqual(result.returncode, 0)

    def test_overlong_socket_path_is_reported(self):
        long_path = "/tmp/" + "h" * 200 + "/control.sock"
        result = subprocess.run([BINARY, "--socket", long_path, "state"],
                                capture_output=True, timeout=5, check=False)
        self.assertEqual(result.returncode, 1)
        self.assertIn(b"control socket path is too long", result.stderr)
        result = subprocess.run([BINARY, "state"], capture_output=True, timeout=5, check=False,
                                env={"XDG_RUNTIME_DIR": "/tmp/" + "r" * 300, "WAYLAND_DISPLAY": "wayland-0"})
        self.assertEqual(result.returncode, 1)
        self.assertIn(b"control socket path is too long", result.stderr)


if __name__ == "__main__":
    unittest.main()
