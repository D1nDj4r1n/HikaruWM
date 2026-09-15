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
    def exchange(self, fragments):
        errors = []
        requests = []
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
                    except Exception as error:
                        errors.append(error)

                thread = threading.Thread(target=respond)
                thread.start()
                try:
                    result = subprocess.run(
                        [BINARY, "--socket", path, "state"],
                        capture_output=True, timeout=5, check=False,
                    )
                finally:
                    thread.join(timeout=4)
                self.assertFalse(thread.is_alive())
                self.assertEqual(errors, [])
                self.assertEqual(requests, [b"state"])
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


if __name__ == "__main__":
    unittest.main()
