"""Resume an eight-army battle twice with independent host and guest profiles."""
from contextlib import ExitStack
import os
from pathlib import Path
from subprocess import Popen, run
from tempfile import TemporaryDirectory
from check_mission import link

os.environ.setdefault("LP_NUM_THREADS", "1")
binary = link("resume")
with TemporaryDirectory() as root:
    def profile(name):
        return dict(os.environ, XDG_DATA_HOME=str(Path(root) / name))

    run([binary, "write"], env=profile("host"), check=True, timeout=150)
    for name, seats in (("first", 4), ("again", 8)):
        with ExitStack() as stack:
            def launch(player, *args):
                process = stack.enter_context(Popen([binary, name, str(seats), *args],
                                                   env=profile(player), stdout=-1, text=True))
                stack.callback(process.kill)
                return process
            host = launch("host")
            port = host.stdout.readline().strip()
            assert port.isdigit(), "Host failed to bind"
            clients = [launch(f"guest{i}", port) for i in range(seats - 1)]
            for process in [*clients, host]:
                assert process.wait(timeout=80) == 0
            result = host.stdout.read().strip()
            assert result.startswith("Resumed ") and all(c.stdout.read().strip() == result for c in clients)
            print(result, flush=True)
    run([binary, "solo"], env=profile("host"), check=True, timeout=45)
