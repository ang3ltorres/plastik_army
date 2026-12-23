"""Run a muted eight-process King of the Hill match against the loopback host."""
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
    peers = [launch(port) for _ in range(7)]
    for process in [*peers, host]:
        assert process.wait(timeout=65) == 0
        print(process.stdout.read().strip())
