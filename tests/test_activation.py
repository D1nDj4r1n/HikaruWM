"""A user launch hands its token to an already running client, which then
activates a new window with it (the single-instance case: Ghostty, Firefox).
Only that token may move the keyboard; the client checks the negative cases."""
import os
from pathlib import Path
import selectors
import subprocess
import sys
import tempfile
import time


def wait_for_file(path, server, client, seconds):
    deadline = time.monotonic() + seconds
    while not path.exists():
        assert server.poll() is None, "runtime stopped"
        assert client.poll() is None, f"client exited early with {client.returncode}"
        assert time.monotonic() < deadline, f"{path.name} did not appear"
        time.sleep(0.01)


def main():
    runtime, ctl, activation_client = map(os.path.abspath, sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="hikaru-activation-") as directory:
        root = Path(directory)
        ready = root / "ready"
        token = root / "token"
        probe = root / "hikaru-token-probe"
        probe.write_text(
            "#!/bin/sh\n"
            f"printf '%s\\n' \"$XDG_ACTIVATION_TOKEN\" > '{token}.tmp'\n"
            f"mv '{token}.tmp' '{token}'\n"
        )
        probe.chmod(0o700)
        config = root / "hikaru.conf"
        config.write_text("terminal hikaru-token-probe\n")
        env = os.environ | {
            "XDG_RUNTIME_DIR": directory, "XDG_CONFIG_HOME": directory,
            "HIKARU_CONFIG": str(config),
            "WLR_BACKENDS": "headless", "WLR_RENDERER": "pixman",
            "WLR_HEADLESS_OUTPUTS": "1",
            "PATH": directory + os.pathsep + os.environ.get("PATH", ""),
        }
        env.pop("XDG_ACTIVATION_TOKEN", None)
        env.pop("DESKTOP_STARTUP_ID", None)
        env.pop("WAYLAND_SOCKET", None)
        with (root / "runtime.log").open("w+") as logs:
            server = subprocess.Popen([runtime], env=env, stdout=subprocess.PIPE,
                                      stderr=logs, text=True)
            client = None
            try:
                with selectors.DefaultSelector() as selector:
                    selector.register(server.stdout, selectors.EVENT_READ)
                    assert selector.select(timeout=8), "runtime did not become ready"
                line = server.stdout.readline().strip()
                assert line.startswith("WAYLAND_DISPLAY="), line
                client_env = env | {"WAYLAND_DISPLAY": line.removeprefix("WAYLAND_DISPLAY=")}
                client = subprocess.Popen([activation_client, str(ready), str(token)],
                                          env=client_env)
                wait_for_file(ready, server, client, 10)
                result = subprocess.run([ctl, "action", "terminal"], env=client_env,
                                        capture_output=True, text=True, timeout=4)
                assert result.returncode == 0, result.stdout + result.stderr
                assert client.wait(timeout=15) == 0, "the launch token did not move the keyboard"
                server.terminate()
                assert server.wait(timeout=5) == 0
            except BaseException:
                logs.flush()
                logs.seek(0)
                sys.stderr.write(logs.read())
                raise
            finally:
                for process in (client, server):
                    if process is not None and process.poll() is None:
                        process.kill()
                        process.wait(timeout=5)
                server.stdout.close()


if __name__ == "__main__":
    main()
