"""Exercise the runtime's real IPC launch hook with inherited parent displays."""
import json
import os
from pathlib import Path
import selectors
import subprocess
import sys
import tempfile
import time


def main():
    runtime, ctl = map(os.path.abspath, sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="hikaru-spawn-") as directory:
        root = Path(directory)
        record = root / "environment.json"
        helper = root / "hikaru-env-probe"
        helper.write_text(
            f"#!{sys.executable}\n"
            "import json, os\n"
            "os.environ['OWN_SESSION'] = str(os.getsid(0) == os.getpid())\n"
            "from pathlib import Path\n"
            "target = Path(os.environ['HIKARU_TEST_RECORD'])\n"
            "keys = ['DISPLAY', 'WAYLAND_DISPLAY', 'WAYLAND_SOCKET', "
            "'XDG_CURRENT_DESKTOP', 'XDG_SESSION_TYPE', "
            "'XDG_ACTIVATION_TOKEN', 'DESKTOP_STARTUP_ID', 'HIKARU_LOCKER', 'OWN_SESSION']\n"
            "temporary = target.with_suffix('.tmp')\n"
            "temporary.write_text(json.dumps({k: os.environ.get(k) for k in keys}))\n"
            "temporary.replace(target)\n"
        )
        helper.chmod(0o700)
        config = root / "hikaru.conf"
        config.write_text("terminal hikaru-env-probe\nlocker hikaru-env-probe\n")
        env = os.environ | {
            "XDG_RUNTIME_DIR": directory, "XDG_CONFIG_HOME": directory,
            "HIKARU_CONFIG": str(config), "HIKARU_TEST_RECORD": str(record),
            "WLR_BACKENDS": "headless", "WLR_RENDERER": "pixman",
            "WLR_HEADLESS_OUTPUTS": "1", "DISPLAY": ":424242",
            "WAYLAND_DISPLAY": "parent-display", "WAYLAND_SOCKET": "999999",
            "XDG_ACTIVATION_TOKEN": "stale-parent-token",
            "DESKTOP_STARTUP_ID": "stale-parent-token",
            "PATH": directory + os.pathsep + os.environ.get("PATH", ""),
        }
        with (root / "runtime.log").open("w+") as logs:
            server = subprocess.Popen([runtime], env=env, stdout=subprocess.PIPE,
                                      stderr=logs, text=True)
            try:
                with selectors.DefaultSelector() as selector:
                    selector.register(server.stdout, selectors.EVENT_READ)
                    assert selector.select(timeout=8), "runtime did not become ready"
                ready = server.stdout.readline().strip()
                assert ready.startswith("WAYLAND_DISPLAY="), ready
                child_display = ready.removeprefix("WAYLAND_DISPLAY=")
                client_env = env | {"WAYLAND_DISPLAY": child_display}
                client_env.pop("WAYLAND_SOCKET", None)
                tokens = set()
                # The lock comes last: it holds although this locker is none.
                for command in (["action", "terminal"], ["action", "terminal"], ["lock"]):
                    result = subprocess.run([ctl, *command], env=client_env,
                                            capture_output=True, text=True, timeout=4)
                    assert result.returncode == 0, result.stdout + result.stderr
                    deadline = time.monotonic() + 5
                    while not record.exists():
                        assert server.poll() is None, "runtime stopped during launch"
                        assert time.monotonic() < deadline, "launched child did not report"
                        time.sleep(0.01)
                    actual = json.loads(record.read_text())
                    assert actual["DISPLAY"] != ":424242", actual
                    assert actual["WAYLAND_DISPLAY"] == child_display, actual
                    # Not for the locker either: waylock 1.7 cannot unlock with it (ADR 0029).
                    assert actual["WAYLAND_SOCKET"] is None, actual
                    # The locker is known by a process session of its own.
                    is_locker = command == ["lock"]
                    assert actual["OWN_SESSION"] == str(is_locker), actual
                    assert actual["HIKARU_LOCKER"] == ("1" if is_locker else None), actual
                    assert actual["XDG_CURRENT_DESKTOP"] == "Hikaru", actual
                    assert actual["XDG_SESSION_TYPE"] == "wayland", actual
                    token = actual["XDG_ACTIVATION_TOKEN"]
                    if command[0] == "action":
                        # A launch the user asked for carries a fresh token.
                        assert token and token != "stale-parent-token", actual
                        assert actual["DESKTOP_STARTUP_ID"] == token, actual
                        assert token not in tokens, actual
                        tokens.add(token)
                    else:
                        # A background helper never inherits one.
                        assert token is None, actual
                        assert actual["DESKTOP_STARTUP_ID"] is None, actual
                    record.unlink()
                result = subprocess.run([ctl, "action", "terminal"], env=client_env,
                                        capture_output=True, text=True, timeout=4)
                assert result.returncode != 0 and "action-rejected" in result.stdout + result.stderr
                result = subprocess.run([ctl, "state"], env=client_env,
                                        capture_output=True, text=True, timeout=4)
                assert result.returncode == 0, result.stdout + result.stderr
                assert " lock=locked " in result.stdout, result.stdout
                server.terminate()
                assert server.wait(timeout=5) == 0
            except BaseException:
                logs.flush()
                logs.seek(0)
                sys.stderr.write(logs.read())
                raise
            finally:
                if server.poll() is None:
                    server.kill()
                    server.wait(timeout=5)
                server.stdout.close()


if __name__ == "__main__":
    main()
