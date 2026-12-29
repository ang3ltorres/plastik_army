"""Exercise muted Conquest peers against a loopback host."""
import os
from subprocess import Popen
from contextlib import ExitStack
from check_mission import link

os.environ.setdefault("LP_NUM_THREADS", "1")
binary = link("lan")
with ExitStack() as stack:
    def launch(*args):
        process = stack.enter_context(Popen([binary, *args], stdout=-1, text=True))
        stack.callback(process.kill)
        return process

    host = launch()
    port = host.stdout.readline().strip()
    assert port.isdigit(), "Host failed to bind"
    if "PLASTIK_TEST_AI" in os.environ:
        peer = launch(port)
        assert host.stdout.readline().strip() == "invite"
        guest = launch(port, "late")
        for process in (guest, peer, host):
            assert process.wait(timeout=125) == 0
        print(guest.stdout.read().strip())
        result = host.stdout.read().strip()
        assert result.startswith("Conquest ") and peer.stdout.read().strip() == result
        print(result)
    else:
        peers = [launch(port) for _ in range(7 if "PLASTIK_TEST_CREW" in os.environ else 3)]
        for process in [*peers, host]:
            assert process.wait(timeout=65) == 0
            print(process.stdout.read().strip())
